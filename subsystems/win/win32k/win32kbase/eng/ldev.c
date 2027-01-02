/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Loading of the GDI display drivers a session uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "engp.h"
#include "../../include/w32kcdd.h"

#define W32K_TAG_DRIVER 'dK3W'

typedef struct _W32K_DRIVER_SESSION
{
    LIST_ENTRY W32kDrivers;
    ERESOURCE W32kDriverLock;
} W32K_DRIVER_SESSION;

W32K_DEFINE_SESSION_PART(W32kDriverSession, W32K_DRIVER_SESSION, NULL);

#define W32kDriverSessionOf() W32K_BASE_SESSION(W32kDriverSession, W32K_DRIVER_SESSION)
#define W32kDrivers (W32kDriverSessionOf()->W32kDrivers)
#define W32kDriverLock (W32kDriverSessionOf()->W32kDriverLock)

NTSTATUS
W32kInitializeDisplayDrivers(VOID)
{
    PAGED_CODE();
    InitializeListHead(&W32kDrivers);
    return ExInitializeResourceLite(&W32kDriverLock);
}

static
VOID
W32kAcquireDriverLock(VOID)
{
    BOOLEAN Acquired;

    PAGED_CODE();
    KeEnterCriticalRegion();
    Acquired = ExAcquireResourceExclusiveLite(&W32kDriverLock, TRUE);
    ASSERT(Acquired);
}

static
VOID
W32kReleaseDriverLock(VOID)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&W32kDriverLock));
    ExReleaseResourceLite(&W32kDriverLock);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
W32kQueryDisplayDriverEntry(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PFN_DrvEnableDriver *EnableDriver)
{
    IO_STATUS_BLOCK IoStatus;
    PFN_DrvEnableDriver Entry = NULL;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();
    ASSERT(DeviceObject != NULL);
    *EnableDriver = NULL;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_GDI_DISPLAY_DRIVER_ENTRY, DeviceObject, NULL, 0, &Entry, sizeof(Entry),
                                        TRUE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    if (IoStatus.Information != sizeof(Entry) || Entry == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    *EnableDriver = Entry;
    return STATUS_SUCCESS;
}

/* The display driver is a demand-start driver: loaded once for every session, never unloaded */
static
NTSTATUS
W32kStartDisplayDriver(
    _In_ PCUNICODE_STRING Name,
    _Inout_ PW32K_DRIVER Driver,
    _Out_ PFN_DrvEnableDriver *EnableDriver)
{
    UNICODE_STRING StubName = RTL_CONSTANT_STRING(W32K_STUB_DISPLAY_DRIVER);
    WCHAR PathBuffer[MAX_PATH];
    UNICODE_STRING Path;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Driver->FileObject == NULL && Driver->DeviceObject == NULL);

    if (RtlEqualUnicodeString(Name, &StubName, TRUE))
    {
        *EnableDriver = W32kStubEnableDriver;
        return STATUS_SUCCESS;
    }
    RtlInitEmptyUnicodeString(&Path, PathBuffer, sizeof(PathBuffer));
    Status = RtlUnicodeStringPrintf(&Path, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\%wZ", Name);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwLoadDriver(&Path);
    if (!NT_SUCCESS(Status) && Status != STATUS_IMAGE_ALREADY_LOADED)
    {
        DPRINT1("win32kbase: the display driver %wZ did not load: 0x%08lx\n", &Path, Status);
        return Status;
    }

    RtlInitEmptyUnicodeString(&Path, PathBuffer, sizeof(PathBuffer));
    Status = RtlUnicodeStringPrintf(&Path, L"\\Device\\%wZ", Name);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = IoGetDeviceObjectPointer(&Path, FILE_READ_DATA, &Driver->FileObject, &Driver->DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: the display driver device %wZ did not open: 0x%08lx\n", &Path, Status);
        Driver->FileObject = NULL;
        Driver->DeviceObject = NULL;
        return Status;
    }

    Status = W32kQueryDisplayDriverEntry(Driver->DeviceObject, EnableDriver);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: the display driver %wZ gave no entry: 0x%08lx\n", Name, Status);
        ObDereferenceObject(Driver->FileObject);
        Driver->FileObject = NULL;
        Driver->DeviceObject = NULL;
    }
    return Status;
}

static
VOID
W32kStopDisplayDriver(
    _Inout_ PW32K_DRIVER Driver)
{
    PAGED_CODE();
    ASSERT((Driver->FileObject == NULL) == (Driver->DeviceObject == NULL));

    if (Driver->FileObject != NULL)
        ObDereferenceObject(Driver->FileObject);
    Driver->FileObject = NULL;
    Driver->DeviceObject = NULL;
}

PW32K_DRIVER
W32kLoadDisplayDriver(
    _In_ PCUNICODE_STRING Name)
{
    PFN_DrvEnableDriver EnableDriver;
    DRVENABLEDATA Enable;
    PW32K_DRIVER Driver;
    PLIST_ENTRY Link;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Name != NULL && Name->Length != 0);

    W32kAcquireDriverLock();
    for (Link = W32kDrivers.Flink; Link != &W32kDrivers; Link = Link->Flink)
    {
        Driver = CONTAINING_RECORD(Link, W32K_DRIVER, Link);
        if (RtlEqualUnicodeString(&Driver->Name, Name, TRUE))
        {
            Driver->References++;
            W32kReleaseDriverLock();
            return Driver;
        }
    }

    Driver = ExAllocatePoolZero(PagedPool, sizeof(W32K_DRIVER) + Name->Length, W32K_TAG_DRIVER);
    if (Driver == NULL)
    {
        W32kReleaseDriverLock();
        return NULL;
    }
    Driver->Name.Buffer = (PWCH)(Driver + 1);
    Driver->Name.MaximumLength = Name->Length;
    RtlCopyUnicodeString(&Driver->Name, Name);
    Driver->References = 1;

    Status = W32kStartDisplayDriver(Name, Driver, &EnableDriver);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
        W32kReleaseDriverLock();
        return NULL;
    }
    ASSERT(EnableDriver != NULL);

    RtlZeroMemory(&Enable, sizeof(Enable));
    if (!EnableDriver(DDI_DRIVER_VERSION_NT5_01_SP1, sizeof(Enable), &Enable) ||
        Enable.iDriverVersion < DDI_DRIVER_VERSION_NT5 || Enable.pdrvfn == NULL)
    {
        DPRINT1("win32kbase: the display driver %wZ refused to start\n", Name);
        W32kStopDisplayDriver(Driver);
        ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
        W32kReleaseDriverLock();
        return NULL;
    }

    Driver->Version = Enable.iDriverVersion;
    for (Index = 0; Index < Enable.c; Index++)
    {
        if (Enable.pdrvfn[Index].iFunc < INDEX_LAST)
            Driver->Functions[Enable.pdrvfn[Index].iFunc] = Enable.pdrvfn[Index].pfn;
    }

    if (Driver->Functions[INDEX_DrvEnablePDEV] == NULL || Driver->Functions[INDEX_DrvCompletePDEV] == NULL ||
        Driver->Functions[INDEX_DrvDisablePDEV] == NULL || Driver->Functions[INDEX_DrvEnableSurface] == NULL ||
        Driver->Functions[INDEX_DrvDisableSurface] == NULL)
    {
        DPRINT1("win32kbase: the display driver %wZ lacks a required function\n", Name);
        W32kStopDisplayDriver(Driver);
        ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
        W32kReleaseDriverLock();
        return NULL;
    }

    InsertTailList(&W32kDrivers, &Driver->Link);
    W32kReleaseDriverLock();
    return Driver;
}

VOID
W32kReleaseDisplayDriver(
    _In_ PW32K_DRIVER Driver)
{
    PFN_DrvDisableDriver DisableDriver;
    BOOLEAN Last = FALSE;

    PAGED_CODE();
    ASSERT(Driver != NULL);

    W32kAcquireDriverLock();
    ASSERT(Driver->References != 0);
    if (--Driver->References == 0)
    {
        RemoveEntryList(&Driver->Link);
        Last = TRUE;
    }
    W32kReleaseDriverLock();
    if (!Last)
        return;

    DisableDriver = (PFN_DrvDisableDriver)Driver->Functions[INDEX_DrvDisableDriver];
    if (DisableDriver != NULL)
        DisableDriver();
    W32kStopDisplayDriver(Driver);
    ExFreePoolWithTag(Driver, W32K_TAG_DRIVER);
}
