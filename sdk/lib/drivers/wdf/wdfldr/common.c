/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - common functions
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfloader.h"

/* What is behind the last backslash. Windows takes a single character there for no name */
static
UNICODE_STRING
PathGetName(
    _In_ PCUNICODE_STRING Path)
{
    PWCHAR End = Path->Buffer + Path->Length / sizeof(WCHAR);
    PWCHAR Start = Path->Buffer;
    PWCHAR Position;
    UNICODE_STRING Name = { 0 };

    for (Position = Start; Position < End; Position++)
    {
        if (*Position == L'\\')
            Start = Position + 1;
    }

    if (Start == Path->Buffer || End - Start > 1)
    {
        Name.Buffer = Start;
        Name.Length = Name.MaximumLength = (USHORT)((End - Start) * sizeof(WCHAR));
    }

    return Name;
}

/* The copy is terminated */
static
NTSTATUS
StringCopy(
    _In_ PCUNICODE_STRING Source,
    _Out_ PUNICODE_STRING Copy)
{
    USHORT Size;
    NTSTATUS Status;

    RtlZeroMemory(Copy, sizeof(*Copy));

    Status = RtlUShortAdd(Source->Length, sizeof(UNICODE_NULL), &Size);
    if (!NT_SUCCESS(Status))
        return Status;

    Copy->Buffer = ExAllocatePoolZero(PagedPool, Size, LOADER_TAG);
    if (!Copy->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    Copy->MaximumLength = Size;
    RtlCopyUnicodeString(Copy, Source);
    return STATUS_SUCCESS;
}

NTSTATUS
ServiceReadImageName(
    _In_ PCUNICODE_STRING Service,
    _Out_ PUNICODE_STRING Image)
{
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"ImagePath");
    PKEY_VALUE_PARTIAL_INFORMATION Value = NULL;
    UNICODE_STRING Path;
    HANDLE Key;
    NTSTATUS Status;

    RtlZeroMemory(Image, sizeof(*Image));

    Status = RegistryOpenKey(NULL, Service, KEY_READ, &Key);
    if (NT_SUCCESS(Status))
    {
        Status = RegistryReadValue(Key, &ValueName, &Value);
        ZwClose(Key);
    }

    if (NT_SUCCESS(Status))
        Status = RegistryGetText(Value, &Path);

    if (NT_SUCCESS(Status))
    {
        Path = PathGetName(&Path);
        Status = Path.Length ? StringCopy(&Path, Image) : STATUS_INVALID_PARAMETER;
    }

    if (Value)
        ExFreePoolWithTag(Value, LOADER_TAG);

    if (NT_SUCCESS(Status))
        LoaderDetail("The image of %wZ is %wZ\n", Service, Image);
    else
        LoaderError("The image of %wZ is not known, status 0x%x\n", Service, Status);

    return Status;
}

/* More images may be loaded between the two calls */
static
NTSTATUS
ImageQueryLoaded(
    _Outptr_ PAUX_MODULE_EXTENDED_INFO *Modules,
    _Out_ PULONG Count)
{
    NTSTATUS Status = STATUS_BUFFER_TOO_SMALL;
    ULONG Size = 0;

    while (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = AuxKlibQueryModuleInformation(&Size, sizeof(**Modules), NULL);
        if (!NT_SUCCESS(Status))
            break;

        *Modules = ExAllocatePoolZero(PagedPool, Size, LOADER_TAG);
        if (!*Modules)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = AuxKlibQueryModuleInformation(&Size, sizeof(**Modules), *Modules);
        if (!NT_SUCCESS(Status))
            ExFreePoolWithTag(*Modules, LOADER_TAG);
    }

    *Count = Size / sizeof(**Modules);
    return Status;
}

static
BOOLEAN
ImageIsNamed(
    _In_ const AUX_MODULE_EXTENDED_INFO *Module,
    _In_ PCANSI_STRING Name)
{
    return Module->FileNameOffset < sizeof(Module->FullPathName) &&
           _strnicmp((PCSTR)Module->FullPathName + Module->FileNameOffset, Name->Buffer, Name->Length) == 0;
}

/* An image that is not loaded is no error: the library may be loaded later. Base and size stay then */
NTSTATUS
ImageFind(
    _In_ PCUNICODE_STRING Image,
    _Inout_ PVOID *Base,
    _Inout_ PULONG Size)
{
    PAUX_MODULE_EXTENDED_INFO Modules;
    ANSI_STRING Name;
    ULONG Count, i;
    NTSTATUS Status;

    Status = RtlUnicodeStringToAnsiString(&Name, Image, TRUE);
    if (NT_SUCCESS(Status))
    {
        Status = ImageQueryLoaded(&Modules, &Count);
        if (NT_SUCCESS(Status))
        {
            for (i = 0; i < Count && !ImageIsNamed(&Modules[i], &Name); i++)
                ;

            if (i < Count)
            {
                *Base = Modules[i].BasicInfo.ImageBase;
                *Size = Modules[i].ImageSize;
            }

            ExFreePoolWithTag(Modules, LOADER_TAG);
        }

        RtlFreeAnsiString(&Name);
    }

    if (!NT_SUCCESS(Status))
        LoaderError("The loaded images cannot be searched for %wZ, status 0x%x\n", Image, Status);

    return Status;
}

static
VOID
DriverFree(
    _In_ PLOADER_DRIVER Driver)
{
    ASSERT(IsListEmpty(&Driver->ClientList));

    DriverCloseDevice(Driver);

    if (Driver->Image.Buffer)
        ExFreePoolWithTag(Driver->Image.Buffer, LOADER_TAG);
    if (Driver->Service.Buffer)
        ExFreePoolWithTag(Driver->Service.Buffer, LOADER_TAG);

    ExDeleteResourceLite(&Driver->ClientLock);
    ExFreePoolWithTag(Driver, LOADER_TAG);
}

/* The first reference is the one of the list that the caller puts the driver into */
NTSTATUS
DriverCreate(
    _In_ SIZE_T Size,
    _In_ PCUNICODE_STRING Service,
    _Outptr_ PVOID *Module)
{
    PLOADER_DRIVER Driver;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&Loader.Lock));

    *Module = NULL;

    Driver = ExAllocatePoolZero(NonPagedPool, Size, LOADER_TAG);
    if (!Driver)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = ExInitializeResourceLite(&Driver->ClientLock);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Driver, LOADER_TAG);
        return Status;
    }

    Driver->References = 1;
    Driver->IsBootStart = ServiceIsBootStart(Service);
    InitializeListHead(&Driver->ListEntry);
    InitializeListHead(&Driver->ClientList);

    Status = StringCopy(Service, &Driver->Service);
    if (NT_SUCCESS(Status))
        Status = ServiceReadImageName(Service, &Driver->Image);
    if (NT_SUCCESS(Status))
        Status = ImageFind(&Driver->Image, &Driver->ImageBase, &Driver->ImageSize);

    if (!NT_SUCCESS(Status))
    {
        LoaderError("No library is made for %wZ, status 0x%x\n", Service, Status);
        DriverFree(Driver);
        return Status;
    }

    *Module = Driver;
    return STATUS_SUCCESS;
}

BOOLEAN
DriverLeaveList(
    _Inout_ PLOADER_DRIVER Driver)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&Loader.Lock));

    if (IsListEmpty(&Driver->ListEntry))
        return FALSE;

    RemoveEntryList(&Driver->ListEntry);
    InitializeListHead(&Driver->ListEntry);
    return TRUE;
}

VOID
DriverReference(
    _Inout_ PLOADER_DRIVER Driver)
{
    LoaderLock(&Loader.Lock);
    ASSERT(Driver->References > 0);
    Driver->References++;
    LoaderUnlock(&Loader.Lock);
}

VOID
DriverRelease(
    _In_ PLOADER_DRIVER Driver)
{
    BOOLEAN IsLast;

    LoaderLock(&Loader.Lock);
    ASSERT(Driver->References > 0);
    IsLast = --Driver->References == 0;
    if (IsLast)
        DriverLeaveList(Driver);
    LoaderUnlock(&Loader.Lock);

    if (IsLast)
        DriverFree(Driver);
}

/* The path of a service key can be written in different ways, so only the name counts */
PVOID
DriverFind(
    _In_ PLIST_ENTRY List,
    _In_ PCUNICODE_STRING Service)
{
    UNICODE_STRING Wanted = PathGetName(Service);
    PLOADER_DRIVER Driver;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&Loader.Lock));

    FOR_EACH_ENTRY(Driver, List, LOADER_DRIVER, ListEntry)
    {
        UNICODE_STRING Name = PathGetName(&Driver->Service);

        if (RtlEqualUnicodeString(&Name, &Wanted, TRUE))
            return Driver;
    }

    return NULL;
}

/* The open device keeps the driver loaded while the loader has pointers into it */
NTSTATUS
DriverOpenDevice(
    _Inout_ PLOADER_DRIVER Driver,
    _In_opt_ PCUNICODE_STRING DeviceName)
{
    PDEVICE_OBJECT DeviceObject;

    if (!DeviceName)
        return STATUS_SUCCESS;

    return IoGetDeviceObjectPointer((PUNICODE_STRING)DeviceName, FILE_READ_DATA, &Driver->Device, &DeviceObject);
}

VOID
DriverCloseDevice(
    _Inout_ PLOADER_DRIVER Driver)
{
    PFILE_OBJECT Device = Driver->Device;

    Driver->Device = NULL;
    if (Device)
        ObDereferenceObject(Device);
}

VOID
DriverUnload(
    _Inout_ PLOADER_DRIVER Driver)
{
    NTSTATUS Status;

    DriverCloseDevice(Driver);

    LoaderDetail("%wZ is not needed any more\n", &Driver->Service);

    /* Somebody else may have stopped the service already */
    Status = ZwUnloadDriver(&Driver->Service);
    if (!NT_SUCCESS(Status))
        LoaderError("%wZ is not unloaded, status 0x%x\n", &Driver->Service, Status);
}
