/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display devices of the machine, which can come and go while it runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "eng/engp.h"
#include <initguid.h>
#include <wdmguid.h>
#include <ntddvdeo.h>
#include <ntstrsafe.h>

#define W32K_TAG_DISPLAY_DEVICE 'yK3W'
#define W32K_MAX_DEVICE_NUMBER 63

typedef struct _W32K_DISPLAY_DEVICE
{
    LIST_ENTRY Link;
    ULONG Number;
    PDEVICE_OBJECT Adapter;
    PVOID Notification;
    WCHAR HardwareId[128];
} W32K_DISPLAY_DEVICE, *PW32K_DISPLAY_DEVICE;

/* One list for all sessions, sorted by number; the notifications come on threads outside of any session */
static LIST_ENTRY W32kDisplayDevices = { &W32kDisplayDevices, &W32kDisplayDevices };
static ERESOURCE W32kDisplayDevicesLock;
static PDRIVER_OBJECT W32kDisplayDriverObject;
static WORK_QUEUE_ITEM W32kDisplayScanItem;
static LONG W32kDisplayArrivals;
static LONG W32kDisplayWatched;

static
VOID
W32kLockDisplayDevices(
    _In_ BOOLEAN Exclusive)
{
    PAGED_CODE();
    KeEnterCriticalRegion();
    if (Exclusive)
        ExAcquireResourceExclusiveLite(&W32kDisplayDevicesLock, TRUE);
    else
        ExAcquireResourceSharedLite(&W32kDisplayDevicesLock, TRUE);
}

static
VOID
W32kUnlockDisplayDevices(VOID)
{
    PAGED_CODE();
    ASSERT(ExIsResourceAcquiredSharedLite(&W32kDisplayDevicesLock) != 0);
    ExReleaseResourceLite(&W32kDisplayDevicesLock);
    KeLeaveCriticalRegion();
}

static
PW32K_DISPLAY_DEVICE
W32kFindDisplayDeviceLocked(
    _In_ ULONG Number)
{
    PW32K_DISPLAY_DEVICE Device;
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredSharedLite(&W32kDisplayDevicesLock) != 0);

    for (Entry = W32kDisplayDevices.Flink; Entry != &W32kDisplayDevices; Entry = Entry->Flink)
    {
        Device = CONTAINING_RECORD(Entry, W32K_DISPLAY_DEVICE, Link);
        if (Device->Number == Number)
            return Device;
    }
    return NULL;
}

/* A refused or cancelled removal leaves the device where it is: nothing here holds it open */
static
NTSTATUS
NTAPI
W32kDisplayDeviceChanged(
    _In_ PVOID Notification,
    _In_ PVOID Context)
{
    PTARGET_DEVICE_REMOVAL_NOTIFICATION Change = Notification;
    PW32K_DISPLAY_DEVICE Device = Context;

    PAGED_CODE();

    if (!IsEqualGUID(&Change->Event, &GUID_TARGET_DEVICE_REMOVE_COMPLETE))
        return STATUS_SUCCESS;
    W32kLockDisplayDevices(TRUE);
    ASSERT(Device->Notification != NULL);
    ASSERT(W32kFindDisplayDeviceLocked(Device->Number) == Device);
    RemoveEntryList(&Device->Link);
    W32kUnlockDisplayDevices();
    IoUnregisterPlugPlayNotification(Device->Notification);
    ObDereferenceObject(Device->Adapter);
    ExFreePoolWithTag(Device, W32K_TAG_DISPLAY_DEVICE);
    return STATUS_SUCCESS;
}

/* The adapter a display device belongs to, referenced */
static
NTSTATUS
W32kReferenceDisplayAdapter(
    _In_ PDEVICE_OBJECT Display,
    _Outptr_ PDEVICE_OBJECT *Adapter)
{
    PDEVICE_RELATIONS Relations;
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();

    *Adapter = NULL;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Display, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
    Stack->Parameters.QueryDeviceRelations.Type = TargetDeviceRelation;
    Status = IoCallDriver(Display, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    Relations = (PDEVICE_RELATIONS)IoStatus.Information;
    if (Relations == NULL)
        return STATUS_NO_SUCH_DEVICE;
    ASSERT(Relations->Count == 1);
    *Adapter = Relations->Objects[0];
    ExFreePool(Relations);
    return STATUS_SUCCESS;
}

static
VOID
W32kInsertDisplayDeviceLocked(
    _Inout_ PW32K_DISPLAY_DEVICE Device)
{
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&W32kDisplayDevicesLock));
    ASSERT(W32kFindDisplayDeviceLocked(Device->Number) == NULL);

    for (Entry = W32kDisplayDevices.Flink; Entry != &W32kDisplayDevices; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, W32K_DISPLAY_DEVICE, Link)->Number > Device->Number)
            break;
    }
    InsertTailList(Entry, &Device->Link);
}

static
VOID
W32kAddDisplayDevice(
    _In_ ULONG Number)
{
    WCHAR NameBuffer[24];
    PW32K_DISPLAY_DEVICE Device;
    PDEVICE_OBJECT Display;
    UNICODE_STRING Name;
    PFILE_OBJECT File;
    ULONG Length = 0;
    NTSTATUS Status;
    BOOLEAN Listed;

    PAGED_CODE();

    W32kLockDisplayDevices(FALSE);
    Listed = W32kFindDisplayDeviceLocked(Number) != NULL;
    W32kUnlockDisplayDevices();
    if (Listed)
        return;

    RtlInitEmptyUnicodeString(&Name, NameBuffer, sizeof(NameBuffer));
    Status = RtlUnicodeStringPrintf(&Name, L"\\Device\\Video%lu", Number);
    ASSERT(NT_SUCCESS(Status));
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(&Name, FILE_READ_DATA | FILE_WRITE_DATA, &File, &Display)))
        return;
    Device = ExAllocatePoolZero(PagedPool, sizeof(*Device), W32K_TAG_DISPLAY_DEVICE);
    if (Device == NULL)
    {
        ObDereferenceObject(File);
        return;
    }
    Device->Number = Number;
    Status = W32kReferenceDisplayAdapter(Display, &Device->Adapter);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: %wZ has no adapter: 0x%08lx\n", &Name, Status);
        ObDereferenceObject(File);
        ExFreePoolWithTag(Device, W32K_TAG_DISPLAY_DEVICE);
        return;
    }
    if (!NT_SUCCESS(IoGetDeviceProperty(Device->Adapter, DevicePropertyHardwareID,
                                        sizeof(Device->HardwareId) - sizeof(WCHAR), Device->HardwareId, &Length)))
    {
        Device->HardwareId[0] = UNICODE_NULL;
    }

    /* The lock keeps a removal that is told right after the registration waiting until the device is in the list */
    W32kLockDisplayDevices(TRUE);
    Status = IoRegisterPlugPlayNotification(EventCategoryTargetDeviceChange, 0, File, W32kDisplayDriverObject,
                                            W32kDisplayDeviceChanged, Device, &Device->Notification);
    /* A device that is listed can be removed, so its last handle here goes first */
    ObDereferenceObject(File);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Device->Notification != NULL);
        W32kInsertDisplayDeviceLocked(Device);
    }
    W32kUnlockDisplayDevices();
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("win32kbase: the removal of %wZ cannot be watched: 0x%08lx\n", &Name, Status);
        ObDereferenceObject(Device->Adapter);
        ExFreePoolWithTag(Device, W32K_TAG_DISPLAY_DEVICE);
    }
}

static
VOID
NTAPI
W32kScanDisplayDevices(
    _In_ PVOID Context)
{
    LONG Arrivals;
    LONG Left;
    ULONG Last;
    ULONG Number;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Context);

    /* Only the arrival that finds none pending queues a scan, so an arrival during this one is left for it to see */
    do
    {
        Arrivals = ReadAcquire(&W32kDisplayArrivals);
        ASSERT(Arrivals > 0);
        Last = min(W32kLastDisplayNumber(), W32K_MAX_DEVICE_NUMBER);
        for (Number = 0; Number <= Last; Number++)
            W32kAddDisplayDevice(Number);
        Left = InterlockedExchangeAdd(&W32kDisplayArrivals, -Arrivals) - Arrivals;
        ASSERT(Left >= 0);
    } while (Left != 0);
}

static
NTSTATUS
NTAPI
W32kDisplayAdapterChanged(
    _In_ PVOID Notification,
    _In_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Change = Notification;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Context);

    /* The adapter can still be starting here, with the locks of its start held: a worker opens it */
    if (IsEqualGUID(&Change->Event, &GUID_DEVICE_INTERFACE_ARRIVAL) &&
        InterlockedIncrement(&W32kDisplayArrivals) == 1)
    {
        ExQueueWorkItem(&W32kDisplayScanItem, DelayedWorkQueue);
    }
    return STATUS_SUCCESS;
}

/* Every session comes here with the session lock held; the first one prepares the list for all of them */
NTSTATUS
W32kInitializeDisplayDevices(
    _In_ PDRIVER_OBJECT DriverObject)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DriverObject != NULL);

    if (W32kDisplayDriverObject != NULL)
        return STATUS_SUCCESS;
    Status = ExInitializeResourceLite(&W32kDisplayDevicesLock);
    if (!NT_SUCCESS(Status))
        return Status;
    ExInitializeWorkItem(&W32kDisplayScanItem, W32kScanDisplayDevices, NULL);
    W32kDisplayDriverObject = DriverObject;
    return STATUS_SUCCESS;
}

/* The first session with a display starts it, for all of them */
VOID
W32kWatchDisplayDevices(VOID)
{
    PVOID Entry;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kDisplayDriverObject != NULL);

    if (InterlockedExchange(&W32kDisplayWatched, TRUE))
        return;
    Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                            PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES,
                                            (PVOID)&GUID_DISPLAY_DEVICE_ARRIVAL, W32kDisplayDriverObject,
                                            W32kDisplayAdapterChanged, NULL, &Entry);
    if (!NT_SUCCESS(Status))
        DPRINT1("win32kbase: display adapters that arrive are not noticed: 0x%08lx\n", Status);
}

/* The display devices that are not among the given ones, by index */
BOOLEAN
W32kQueryOtherDisplayDevice(
    _In_reads_(Count) const ULONG *Known,
    _In_ ULONG Count,
    _In_ ULONG Index,
    _Out_ PULONG Number)
{
    PW32K_DISPLAY_DEVICE Device;
    BOOLEAN Found = FALSE;
    PLIST_ENTRY Entry;
    ULONG Scan;

    PAGED_CODE();

    *Number = 0;
    W32kLockDisplayDevices(FALSE);
    for (Entry = W32kDisplayDevices.Flink; Entry != &W32kDisplayDevices; Entry = Entry->Flink)
    {
        Device = CONTAINING_RECORD(Entry, W32K_DISPLAY_DEVICE, Link);
        for (Scan = 0; Scan < Count && Known[Scan] != Device->Number; Scan++)
            NOTHING;
        if (Scan < Count || Index-- != 0)
            continue;
        *Number = Device->Number;
        Found = TRUE;
        break;
    }
    W32kUnlockDisplayDevices();
    return Found;
}

/* The first hardware ID of the adapter a display device belongs to, empty when it is not known */
VOID
W32kQueryDisplayHardwareId(
    _In_ ULONG Number,
    _Out_writes_(Count) PWCHAR HardwareId,
    _In_ ULONG Count)
{
    PW32K_DISPLAY_DEVICE Device;

    PAGED_CODE();
    ASSERT(Count != 0);

    HardwareId[0] = UNICODE_NULL;
    W32kLockDisplayDevices(FALSE);
    Device = W32kFindDisplayDeviceLocked(Number);
    if (Device != NULL)
        RtlStringCchCopyW(HardwareId, Count, Device->HardwareId);
    W32kUnlockDisplayDevices();
}
