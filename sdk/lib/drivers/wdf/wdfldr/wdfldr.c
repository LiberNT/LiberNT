/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfloader.h"

DEFINE_GUID(GUID_WDF_LOADER_INTERFACE_DIAGNOSTIC,
            0x55905ba4, 0x1dd2, 0x45d3, 0xab, 0xea, 0xf7, 0xa8, 0x70, 0x11, 0xd6, 0x9f);
DEFINE_GUID(GUID_WDF_LOADER_INTERFACE_CLASS_BIND,
            0xfa4838cb, 0x1d08, 0x41e1, 0x8b, 0xa8, 0x71, 0x9c, 0xf8, 0x44, 0xea, 0x74);

/* The first driver that imports the loader starts it, the last one stops it */
typedef enum _LOADER_PHASE
{
    LoaderNew,
    LoaderRunning,
    LoaderGone
} LOADER_PHASE;

static LOADER_PHASE Phase = LoaderNew;
LOADER_STATE Loader;
ULONG LoaderMessages;

static
VOID
LoaderReadSwitches(VOID)
{
    static const struct
    {
        UNICODE_STRING Name;
        ULONG Messages;
    } Switches[] =
    {
        { RTL_CONSTANT_STRING(L"DbgPrintOn"), LOADER_ERRORS },
        { RTL_CONSTANT_STRING(L"VerboseLogging"), LOADER_DETAILS },
        { RTL_CONSTANT_STRING(L"TraceEntry"), LOADER_CALLS },
    };
    ULONG Number, i;

    for (i = 0; i < RTL_NUMBER_OF(Switches); i++)
    {
        if (NT_SUCCESS(WdfLdrDiagnosticsValueByNameAsULONG((PUNICODE_STRING)&Switches[i].Name, &Number)) && Number)
            LoaderMessages |= Switches[i].Messages;
    }
}

NTSTATUS
NTAPI
DllInitialize(
    _In_ PUNICODE_STRING ServicePath)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ServicePath);

    if (Phase != LoaderNew)
        return STATUS_SUCCESS;

    InitializeListHead(&Loader.LibraryList);
    Status = ExInitializeResourceLite(&Loader.Lock);
    if (!NT_SUCCESS(Status))
        return Status;

    LoaderReadSwitches();

    Status = AuxKlibInitialize();
    if (NT_SUCCESS(Status))
    {
        Phase = LoaderRunning;
    }
    else
    {
        LoaderError("The loader does not start, status 0x%x\n", Status);
        ExDeleteResourceLite(&Loader.Lock);
    }

    return Status;
}

NTSTATUS
NTAPI
DllUnload(VOID)
{
    PLIBRARY_MODULE Library;

    if (Phase == LoaderGone)
        return STATUS_SUCCESS;

    Phase = LoaderGone;

    /* Nobody can bind any more */
    while (!IsListEmpty(&Loader.LibraryList))
    {
        Library = CONTAINING_RECORD(RemoveHeadList(&Loader.LibraryList), LIBRARY_MODULE, Driver.ListEntry);
        InitializeListHead(&Library->Driver.ListEntry);

        ClassUnloadAll(Library);
        LibraryUnload(Library);
    }

    ExDeleteResourceLite(&Loader.Lock);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WdfLdrDiagnosticsValueByNameAsULONG(
    _In_ PUNICODE_STRING ValueName,
    _Out_ PULONG Value)
{
    static const UNICODE_STRING Path =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Wdf\\Kmdf\\Diagnostics");
    HANDLE Key;
    NTSTATUS Status;

    if (!ValueName || !Value)
        return STATUS_INVALID_PARAMETER;

    *Value = 0;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_PARAMETER;

    Status = RegistryOpenKey(NULL, &Path, KEY_QUERY_VALUE, &Key);
    if (NT_SUCCESS(Status))
    {
        Status = RegistryReadNumber(Key, ValueName, Value);
        ZwClose(Key);
    }

    return Status;
}

NTSTATUS
NTAPI
WdfLdrQueryInterface(
    _Inout_ PWDF_INTERFACE_HEADER LoaderInterface)
{
    union
    {
        PWDF_INTERFACE_HEADER Header;
        WDF_LOADER_INTERFACE *Standard;
        WDF_LOADER_INTERFACE_DIAGNOSTIC *Diagnostic;
        WDF_LOADER_INTERFACE_CLASS_BIND *ClassBind;
    } Interface = { LoaderInterface };
    const GUID *Type;
    ULONG Size;

    if (!LoaderInterface || !LoaderInterface->InterfaceType)
        return STATUS_INVALID_PARAMETER;

    Type = LoaderInterface->InterfaceType;
    Size = LoaderInterface->InterfaceSize;

    if (IsEqualGUID(Type, &GUID_WDF_LOADER_INTERFACE_STANDARD))
    {
        if (Size != sizeof(*Interface.Standard))
            return STATUS_INVALID_PARAMETER;

        Interface.Standard->RegisterLibrary = WdfRegisterLibrary;
        Interface.Standard->VersionBind = WdfVersionBind;
        Interface.Standard->VersionUnbind = WdfVersionUnbind;
        Interface.Standard->DiagnosticsValueByNameAsULONG = WdfLdrDiagnosticsValueByNameAsULONG;
    }
    else if (IsEqualGUID(Type, &GUID_WDF_LOADER_INTERFACE_DIAGNOSTIC))
    {
        if (Size != sizeof(*Interface.Diagnostic))
            return STATUS_INVALID_PARAMETER;

        Interface.Diagnostic->ReadNumber = WdfLdrDiagnosticsValueByNameAsULONG;
    }
    else if (IsEqualGUID(Type, &GUID_WDF_LOADER_INTERFACE_CLASS_BIND))
    {
        if (Size != sizeof(*Interface.ClassBind))
            return STATUS_INVALID_PARAMETER;

        Interface.ClassBind->Bind = WdfVersionBindClass;
        Interface.ClassBind->Unbind = WdfVersionUnbindClass;
    }
    else
    {
        /* TODO: the interface that reports a failed DriverEntry */
        return STATUS_NOINTERFACE;
    }

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfRegisterLibrary(
    _In_ PWDF_LIBRARY_INFO Interface,
    _In_ PUNICODE_STRING Service,
    _In_ PCUNICODE_STRING DeviceName)
{
    PAGED_CODE();
    LoaderCall();

    return LibraryRegister(Service, Interface, DeviceName);
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfVersionBind(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING ClientService,
    _Inout_ PWDF_BIND_INFO BindInfo,
    _Out_ PWDF_COMPONENT_GLOBALS *Globals)
{
    CLIENT_INFO ClientInfo = { sizeof(ClientInfo), ClientService };
    PVOID Context = &ClientInfo;
    UNICODE_STRING Service;
    PLIBRARY_MODULE Library;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DriverObject);
    PAGED_CODE();
    LoaderCall();

    if (!BindInfo || !BindInfo->FuncTable || !Globals)
        return STATUS_INVALID_PARAMETER;

    *Globals = NULL;

    Status = ServiceOfLibrary(BindInfo, &Service);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = LibraryGet(&Service, &Library);
    ExFreePoolWithTag(Service.Buffer, LOADER_TAG);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = LibraryAddClient(Library, ClientService, BindInfo);
    BindInfo->Module = NT_SUCCESS(Status) ? Library : NULL;

    /* From here on the client keeps the library */
    DriverRelease(&Library->Driver);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_INVALID_DEVICE_STATE;
    if (Library->Interface)
        Status = Library->Interface->LibraryRegisterClient(BindInfo, Globals, &Context);

    if (!NT_SUCCESS(Status))
    {
        LoaderError("The library does not take the client %wZ, status 0x%x\n", ClientService, Status);
        WdfVersionUnbind(ClientService, BindInfo, *Globals);
    }

    return Status;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfVersionUnbind(
    _In_ PUNICODE_STRING ClientService,
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals)
{
    PLIBRARY_MODULE Library;
    NTSTATUS Status;

    PAGED_CODE();
    LoaderCall();

    if (!BindInfo || !BindInfo->Module)
        return STATUS_INVALID_PARAMETER;

    /* The library may be unloaded with this client, but it is still used here */
    Library = BindInfo->Module;
    DriverReference(&Library->Driver);

    if (Globals && Library->Interface)
    {
        Status = Library->Interface->LibraryUnregisterClient(BindInfo, Globals);
        if (!NT_SUCCESS(Status))
            LoaderError("The library does not let the client %wZ go, status 0x%x\n", ClientService, Status);
    }

    LibraryRemoveClient(Library, BindInfo);
    BindInfo->Module = NULL;

    DriverRelease(&Library->Driver);
    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfRegisterClassLibrary(
    _In_ PWDF_CLASS_LIBRARY_INFO Interface,
    _In_ PUNICODE_STRING Service,
    _In_opt_ PUNICODE_STRING DeviceName)
{
    PAGED_CODE();
    LoaderCall();

    return ClassRegister(Service, Interface, DeviceName);
}

NTSTATUS
NTAPI
WdfVersionBindClass(
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    LoaderCall();

    return ClassAddClient(BindInfo, Globals, ClassBindInfo);
}

VOID
NTAPI
WdfVersionUnbindClass(
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    UNREFERENCED_PARAMETER(BindInfo);
    LoaderCall();

    ClassRemoveClient(Globals, ClassBindInfo);
}
