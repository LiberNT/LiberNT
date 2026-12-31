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

DEFINE_GUID(GUID_WDF_LOADER_INTERFACE_DIAGNOSTIC, 0x55905BA4, 0x1DD2, 0x45D3, 0xAB, 0xEA, 0xF7, 0xA8, 0x70, 0x11, 0xD6, 0x9F);
DEFINE_GUID(GUID_WDF_LOADER_INTERFACE_CLASS_BIND, 0xFA4838CB, 0x1D08, 0x41E1, 0x8B, 0xA8, 0x71, 0x9C, 0xF8, 0x44, 0xEA, 0x74);

BOOLEAN gAlreadyInitialized = FALSE;
BOOLEAN gAlreadyUnloaded = FALSE;
WDFLDR_DIAGS WdfLdrDiags = { 0 };
WDF_LDR_GLOBALS WdfLdrGlobals;

NTSTATUS
NTAPI
WdfLdrDiagnosticsValueByNameAsULONG(
    _In_ PUNICODE_STRING ValueName,
    _Out_ PULONG Value)
{
    UNICODE_STRING path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Wdf\\Kmdf\\Diagnostics");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key;
    NTSTATUS status;

    if (ValueName == NULL || Value == NULL)
        return STATUS_INVALID_PARAMETER;

    *Value = 0;

    if (KeGetCurrentIrql() > PASSIVE_LEVEL)
        return STATUS_INVALID_PARAMETER;

    InitializeObjectAttributes(&attributes, &path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);

    status = ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes);
    if (!NT_SUCCESS(status))
        return status;

    status = FxLdrQueryUlong(key, ValueName, Value);
    ZwClose(key);

    return status;
}

static
VOID
ReadDiagnosticFlag(
    _In_ PCWSTR Name,
    _In_ ULONG Flags)
{
    UNICODE_STRING valueName;
    ULONG value;

    RtlInitUnicodeString(&valueName, Name);
    if (NT_SUCCESS(WdfLdrDiagnosticsValueByNameAsULONG(&valueName, &value)) && value != 0)
        WdfLdrDiags.DiagFlags |= Flags;
}

NTSTATUS
NTAPI
DllInitialize(
    _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS status;

    UNREFERENCED_PARAMETER(RegistryPath);

    if (gAlreadyInitialized)
        return STATUS_SUCCESS;

    RtlZeroMemory(&WdfLdrGlobals, sizeof(WdfLdrGlobals));
    RtlZeroMemory(&WdfLdrDiags, sizeof(WdfLdrDiags));
    InitializeListHead(&WdfLdrGlobals.LoadedModulesList);

    status = ExInitializeResourceLite(&WdfLdrGlobals.LoadedModulesListLock);
    if (!NT_SUCCESS(status))
        return status;

    ReadDiagnosticFlag(L"DbgPrintOn", DIAGFLAG_ENABLED);
    ReadDiagnosticFlag(L"VerboseLogging", DIAGFLAG_VERBOSE_LOGGING);
    ReadDiagnosticFlag(L"TraceEntry", DIAGFLAG_TRACE_FUNCTION_ENTRY | DIAGFLAG_TRACE_FUNCTION_EXIT);

    status = AuxKlibInitialize();
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: AuxKlibInitialize failed with status 0x%x\n", status));
        ExDeleteResourceLite(&WdfLdrGlobals.LoadedModulesListLock);
        return status;
    }

    WdfLdrGlobals.OsVersion.dwOSVersionInfoSize = sizeof(WdfLdrGlobals.OsVersion);
    RtlGetVersion((POSVERSIONINFOW)&WdfLdrGlobals.OsVersion);

    gAlreadyInitialized = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DllUnload(VOID)
{
    if (gAlreadyUnloaded)
        return STATUS_SUCCESS;

    gAlreadyUnloaded = TRUE;

    while (!IsListEmpty(&WdfLdrGlobals.LoadedModulesList))
    {
        PLIST_ENTRY entry = RemoveHeadList(&WdfLdrGlobals.LoadedModulesList);
        PLIBRARY_MODULE libModule = CONTAINING_RECORD(entry, LIBRARY_MODULE, LibraryListEntry);

        InitializeListHead(entry);
        LibraryUnloadClasses(libModule);
        LibraryUnload(libModule);
    }

    ExDeleteResourceLite(&WdfLdrGlobals.LoadedModulesListLock);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
WdfLdrQueryInterface(
    _In_ PWDF_INTERFACE_HEADER LoaderInterface)
{
    if (LoaderInterface == NULL || LoaderInterface->InterfaceType == NULL)
        return STATUS_INVALID_PARAMETER;

    if (IsEqualGUID(LoaderInterface->InterfaceType, &GUID_WDF_LOADER_INTERFACE_STANDARD))
    {
        PWDF_LOADER_INTERFACE standard = (PWDF_LOADER_INTERFACE)LoaderInterface;

        if (LoaderInterface->InterfaceSize != sizeof(*standard))
            return STATUS_INVALID_PARAMETER;

        standard->RegisterLibrary = WdfRegisterLibrary;
        standard->VersionBind = WdfVersionBind;
        standard->VersionUnbind = WdfVersionUnbind;
        standard->DiagnosticsValueByNameAsULONG = WdfLdrDiagnosticsValueByNameAsULONG;
        return STATUS_SUCCESS;
    }

    if (IsEqualGUID(LoaderInterface->InterfaceType, &GUID_WDF_LOADER_INTERFACE_DIAGNOSTIC))
    {
        PWDF_LOADER_INTERFACE_DIAGNOSTIC diagnostic = (PWDF_LOADER_INTERFACE_DIAGNOSTIC)LoaderInterface;

        if (LoaderInterface->InterfaceSize != sizeof(*diagnostic))
            return STATUS_INVALID_PARAMETER;

        diagnostic->DiagnosticsValueByNameAsULONG = WdfLdrDiagnosticsValueByNameAsULONG;
        return STATUS_SUCCESS;
    }

    if (IsEqualGUID(LoaderInterface->InterfaceType, &GUID_WDF_LOADER_INTERFACE_CLASS_BIND))
    {
        PWDF_LOADER_INTERFACE_CLASS_BIND classBind = (PWDF_LOADER_INTERFACE_CLASS_BIND)LoaderInterface;

        if (LoaderInterface->InterfaceSize != sizeof(*classBind))
            return STATUS_INVALID_PARAMETER;

        classBind->ClassBind = WdfVersionBindClass;
        classBind->ClassUnbind = WdfVersionUnbindClass;
        return STATUS_SUCCESS;
    }

    /* TODO: the interface that reports a failed DriverEntry */
    return STATUS_NOINTERFACE;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfRegisterLibrary(
    _In_ PWDF_LIBRARY_INFO LibraryInfo,
    _In_ PUNICODE_STRING ServicePath,
    _In_ PCUNICODE_STRING LibraryDeviceName)
{
    PLIBRARY_MODULE libModule;
    BOOLEAN created = FALSE;
    NTSTATUS status = STATUS_SUCCESS;

    PAGED_CODE();

    FxLdrAcquireLoadedModuleLock();

    libModule = FindLibraryByServicePathLocked(ServicePath);
    if (libModule != NULL)
    {
        libModule->LibraryInfo = LibraryInfo;
        libModule->Version = LibraryInfo->Version;
        status = GetImageInfo(&libModule->ImageName, &libModule->ImageAddress, &libModule->ImageSize);
    }
    else
    {
        created = NT_SUCCESS(LibraryCreate(LibraryInfo, ServicePath, &libModule));
    }

    if (libModule != NULL)
        InterlockedIncrement(&libModule->LibraryRefCount);

    FxLdrReleaseLoadedModuleLock();

    if (libModule == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (NT_SUCCESS(status))
        status = LibraryOpen(libModule, LibraryDeviceName);

    if (NT_SUCCESS(status))
        status = LibraryInfo->LibraryCommission();

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: The library %wZ cannot start, status 0x%x\n", ServicePath, status));

        libModule->LibraryInfo = NULL;
        LibraryClose(libModule);
        if (created)
            LibraryDereference(libModule);
    }

    LibraryDereference(libModule);
    return status;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfVersionBind(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING ServicePath,
    _Inout_ PWDF_BIND_INFO BindInfo,
    _Out_ PWDF_COMPONENT_GLOBALS *ComponentGlobals)
{
    CLIENT_INFO clientInfo = { sizeof(clientInfo), ServicePath };
    PVOID context = &clientInfo;
    UNICODE_STRING libraryPath;
    PLIBRARY_MODULE libModule;
    PCLIENT_MODULE clientModule;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(DriverObject);
    PAGED_CODE();

    if (ComponentGlobals == NULL || BindInfo == NULL || BindInfo->FuncTable == NULL)
        return STATUS_INVALID_PARAMETER;

    *ComponentGlobals = NULL;

    status = GetVersionServicePath(BindInfo, &libraryPath);
    if (!NT_SUCCESS(status))
        return status;

    status = LibraryFindOrLoad(&libraryPath, &libModule);
    ExFreePoolWithTag(libraryPath.Buffer, WDFLDR_TAG);
    if (!NT_SUCCESS(status))
        return status;

    BindInfo->Module = libModule;

    status = LibraryLinkInClient(libModule, ServicePath, BindInfo, NULL, &clientModule);
    LibraryDereference(libModule);
    if (!NT_SUCCESS(status))
        return status;

    if (libModule->LibraryInfo != NULL)
        status = libModule->LibraryInfo->LibraryRegisterClient(BindInfo, ComponentGlobals, &context);
    else
        status = STATUS_INVALID_DEVICE_STATE;

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: The client %wZ was not registered, status 0x%x\n", ServicePath, status));
        WdfVersionUnbind(ServicePath, BindInfo, *ComponentGlobals);
        return status;
    }

    clientModule->Globals = *ComponentGlobals;
    clientModule->Context = context;
    return status;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfVersionUnbind(
    _In_ PUNICODE_STRING RegistryPath,
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS ComponentGlobals)
{
    PLIBRARY_MODULE libModule;
    NTSTATUS status;

    PAGED_CODE();

    if (BindInfo == NULL || BindInfo->Module == NULL)
        return STATUS_INVALID_PARAMETER;

    libModule = BindInfo->Module;
    LibraryReference(libModule);

    if (ComponentGlobals != NULL && libModule->LibraryInfo != NULL)
    {
        status = libModule->LibraryInfo->LibraryUnregisterClient(BindInfo, ComponentGlobals);
        if (!NT_SUCCESS(status))
        {
            __DBGPRINT(("ERROR: The client %wZ was not unregistered, status 0x%x\n", RegistryPath, status));
        }
    }

    LibraryUnlinkClient(libModule, BindInfo);
    LibraryDereference(libModule);
    BindInfo->Module = NULL;

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
NTAPI
WdfRegisterClassLibrary(
    _In_ PWDF_CLASS_LIBRARY_INFO ClassLibInfo,
    _In_ PUNICODE_STRING SourceString,
    _In_ PUNICODE_STRING ObjectName)
{
    PLIBRARY_MODULE libModule;
    PCLASS_MODULE classModule;
    BOOLEAN created = FALSE;
    NTSTATUS status = STATUS_SUCCESS;

    PAGED_CODE();

    FxLdrAcquireLoadedModuleLock();

    classModule = FindClassByServicePathLocked(SourceString);
    if (classModule != NULL)
    {
        ClassSetLibraryInfo(classModule, ClassLibInfo);
        GetImageInfo(&classModule->ImageName, &classModule->ImageAddress, &classModule->ImageSize);
    }
    else
    {
        status = FindModuleByClientService(SourceString, &libModule);
        if (!NT_SUCCESS(status) && !IsListEmpty(&WdfLdrGlobals.LoadedModulesList))
        {
            /* FIXME: takes the first library, because FindModuleByClientService does not look at the clients */
            libModule = CONTAINING_RECORD(WdfLdrGlobals.LoadedModulesList.Flink, LIBRARY_MODULE, LibraryListEntry);
            status = STATUS_SUCCESS;
        }

        if (NT_SUCCESS(status))
        {
            status = ClassCreate(ClassLibInfo, libModule, SourceString, &classModule);
            created = NT_SUCCESS(status);
        }
    }

    if (classModule != NULL)
        InterlockedIncrement(&classModule->ClassRefCount);

    FxLdrReleaseLoadedModuleLock();

    if (classModule == NULL)
        return status;

    status = ClassOpen(classModule, ObjectName);
    if (NT_SUCCESS(status) && ClassLibInfo->ClassLibraryInitialize != NULL)
        status = ClassLibInfo->ClassLibraryInitialize();

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: The class library %wZ cannot start, status 0x%x\n", SourceString, status));

        classModule->ClassLibraryInfo = NULL;
        ClassClose(classModule);
        if (created)
            ClassDereference(classModule);
    }

    if (created)
        ClassReleaseLoaderLock(classModule);

    ClassDereference(classModule);
    return status;
}

NTSTATUS
NTAPI
WdfVersionBindClass(
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS ClientGlobals,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    PCLASS_CLIENT_MODULE classClient;
    PCLASS_MODULE classModule;
    NTSTATUS status;

    classClient = ClassClientCreate();
    if (classClient == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    status = ReferenceClassVersion(ClassBindInfo, BindInfo, &classModule);
    if (!NT_SUCCESS(status))
    {
        ExFreePoolWithTag(classClient, WDFLDR_TAG);
        return status;
    }

    status = ClassLinkInClient(classModule, ClassBindInfo, BindInfo, classClient);
    if (!NT_SUCCESS(status))
        ExFreePoolWithTag(classClient, WDFLDR_TAG);
    else if (classModule->ClassLibraryInfo == NULL)
        status = STATUS_DRIVER_INTERNAL_ERROR;
    else
        status = classModule->ClassLibraryInfo->ClassLibraryBindClient(ClassBindInfo, ClientGlobals);

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: The class library %S was not bound, status 0x%x\n", ClassBindInfo->ClassName, status));
        DereferenceClassVersion(ClassBindInfo, ClientGlobals);
    }

    return status;
}

VOID
NTAPI
WdfVersionUnbindClass(
    _In_ PWDF_BIND_INFO BindInfo,
    _In_ PWDF_COMPONENT_GLOBALS Globals,
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo)
{
    UNREFERENCED_PARAMETER(BindInfo);

    DereferenceClassVersion(ClassBindInfo, Globals);
}
