/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display adapters that arrive while the display devices are scanned are listed once, and removed ones leave
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/dispdev.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

#define MAX_NUMBER 8

typedef struct _HOST_DISPLAY
{
    BOOLEAN Present;
    LONG FileReferences;
    LONG AdapterReferences;
    PVOID Context;
    PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Callback;
} HOST_DISPLAY;

static HOST_DISPLAY Displays[MAX_NUMBER];
static PDRIVER_NOTIFICATION_CALLBACK_ROUTINE ArrivalCallback;
static LONG LockDepth, ScanLockDepth, Regions, QueuedScans, Scans, LiveDevices;
static BOOLEAN LockExclusive;
static ULONG LastNumber;
static ULONG ArriveAt = MAXULONG, Arriving;
static BOOLEAN AdapterFails, WatchFails, PoolFails, IdFails;
static int Driver;
static BOOLEAN Console = TRUE;
static BOOLEAN RemoteAdapter;

BOOLEAN NTAPI W32kSessionOwnsConsole(VOID) { return Console; }
static W32K_DISPLAY_SIGNALS Signals[2];
static ULONG Signalled[2];

VOID W32kSignalDisplayScan(PW32K_DISPLAY_SIGNALS Session)
{
    HOST_CHECK(Session == &Signals[0] || Session == &Signals[1]);
    Signalled[Session - Signals]++;
}

static VOID Arrive(ULONG Number)
{
    DEVICE_INTERFACE_CHANGE_NOTIFICATION Change = { .Event = GUID_DEVICE_INTERFACE_ARRIVAL };

    Displays[Number].Present = TRUE;
    LastNumber = max(LastNumber, Number);
    HOST_CHECK(NT_SUCCESS(ArrivalCallback(&Change, NULL)));
}

static VOID Tell(ULONG Number, const GUID *Event)
{
    TARGET_DEVICE_REMOVAL_NOTIFICATION Change = { .Event = *Event };

    HOST_CHECK_MSG(Displays[Number].Callback != NULL, "a listed device is not watched");
    HOST_CHECK(NT_SUCCESS(Displays[Number].Callback(&Change, Displays[Number].Context)));
}

static VOID RunScans(VOID)
{
    while (QueuedScans > 0)
    {
        QueuedScans--;
        Scans++;
        W32kScanDisplayDevices(NULL);
    }
}

VOID NTAPI KeEnterCriticalRegion(VOID) { Regions++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { HOST_CHECK(Regions > 0); Regions--; }
NTSTATUS NTAPI ExInitializeResourceLite(PERESOURCE Resource) { (VOID)Resource; return STATUS_SUCCESS; }

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Wait && Regions > 0 && LockDepth == 0);
    if (Resource == &W32kDisplayScanLock)
    {
        HOST_CHECK(ScanLockDepth == 0);
        ScanLockDepth++;
        return TRUE;
    }
    HOST_CHECK(Resource == &W32kDisplayDevicesLock);
    LockDepth++;
    LockExclusive = TRUE;
    return TRUE;
}

BOOLEAN NTAPI ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Resource == &W32kDisplayDevicesLock && Wait && Regions > 0 && LockDepth == 0);
    LockDepth++;
    return TRUE;
}

VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource)
{
    if (Resource == &W32kDisplayScanLock)
    {
        HOST_CHECK_MSG(ScanLockDepth == 1 && LockDepth == 0, "the locks are released out of order");
        ScanLockDepth--;
        return;
    }
    HOST_CHECK(Resource == &W32kDisplayDevicesLock);
    HOST_CHECK_MSG(LockDepth == 1, "the list lock is released while not held");
    LockDepth--;
    LockExclusive = FALSE;
}

BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource)
{
    return Resource == &W32kDisplayScanLock ? ScanLockDepth > 0 : LockDepth > 0 && LockExclusive;
}
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { (VOID)Resource; return LockDepth; }

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Queue)
{
    HOST_CHECK(Item == &W32kDisplayScanItem && Queue == DelayedWorkQueue);
    HOST_CHECK_MSG(QueuedScans == 0, "the scan is queued while it waits in the queue already");
    QueuedScans++;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    (VOID)Type;
    HOST_CHECK(Tag == W32K_TAG_DISPLAY_DEVICE);
    if (PoolFails)
        return NULL;
    LiveDevices++;
    return calloc(1, Size);
}

VOID NTAPI ExFreePoolWithTag(PVOID Pool, ULONG Tag)
{
    if (Tag == W32K_TAG_DISPLAY_DEVICE)
    {
        HOST_CHECK(LiveDevices > 0);
        LiveDevices--;
    }
    free(Pool);
}

VOID NTAPI ExFreePool(PVOID Pool) { free(Pool); }

ULONG W32kLastDisplayNumber(VOID)
{
    ULONG Last = LastNumber;

    /* The arrival comes after the scan read how far it has to go */
    if (ArriveAt == MAX_NUMBER)
    {
        ArriveAt = MAXULONG;
        Arrive(Arriving);
    }
    return Last;
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    ULONG Number = Name->Buffer[Name->Length / sizeof(WCHAR) - 1] - L'0';

    (VOID)Access;
    HOST_CHECK(Number < MAX_NUMBER);
    HOST_CHECK_MSG(LockDepth == 0, "a display device is opened with the list locked");
    if (ArriveAt == Number)
    {
        ArriveAt = MAXULONG;
        Arrive(Arriving);
    }
    if (!Displays[Number].Present)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Displays[Number].FileReferences++;
    *File = (PFILE_OBJECT)&Displays[Number].FileReferences;
    *Device = (PDEVICE_OBJECT)&Displays[Number];
    return STATUS_SUCCESS;
}

VOID NTAPI KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN State) { (VOID)Event; (VOID)Type; (VOID)State; }

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PLIST_ENTRY Entry;

    (VOID)Reason; (VOID)Mode; (VOID)Alertable;
    HOST_CHECK_MSG(LockDepth == 0, "a removal waits with the list locked");
    for (Entry = W32kDisplayDevices.Flink; Entry != &W32kDisplayDevices; Entry = Entry->Flink)
    {
        PW32K_DISPLAY_DEVICE Device = CONTAINING_RECORD(Entry, W32K_DISPLAY_DEVICE, Link);

        if (Object == &Device->Unused)
        {
            HOST_CHECK_MSG(Timeout != NULL, "a removal waits without a limit");
            HOST_CHECK(Device->Leaving);
            return Device->Uses == 0 ? STATUS_SUCCESS : STATUS_TIMEOUT;
        }
    }
    HOST_CHECK_MSG(FALSE, "a request that completed at once is waited for");
    return STATUS_SUCCESS;
}

static union { IRP Irp; UCHAR Space[sizeof(IRP) + 2 * sizeof(IO_STACK_LOCATION)]; } HostIrp;
static PIO_STATUS_BLOCK HostStatus;

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK Status)
{
    (VOID)Device; (VOID)Buffer; (VOID)Length; (VOID)Offset; (VOID)Event;
    HOST_CHECK(Major == IRP_MJ_PNP);
    memset(&HostIrp, 0, sizeof(HostIrp));
    HostIrp.Irp.CurrentLocation = 2;
    HostIrp.Irp.Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(&HostIrp.Irp + 1) + 1;
    HostStatus = Status;
    return &HostIrp.Irp;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_DISPLAY *Display = (HOST_DISPLAY *)Device;
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    PDEVICE_RELATIONS Relations;

    HOST_CHECK(Stack->MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS);
    HOST_CHECK(Stack->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
    if (AdapterFails)
        return HostStatus->Status = STATUS_NOT_SUPPORTED;
    Relations = calloc(1, sizeof(*Relations));
    Relations->Count = 1;
    Relations->Objects[0] = (PDEVICE_OBJECT)&Display->AdapterReferences;
    Display->AdapterReferences++;
    HostStatus->Information = (ULONG_PTR)Relations;
    return HostStatus->Status = STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Length, PVOID Buffer, PULONG Result)
{
    static const WCHAR Ids[] = L"TEST\\Display\0TEST\\Other\0";

    static const WCHAR Remote[] = L"RdpVdd_RemoteDisplay\0";

    (VOID)Device;
    if (RemoteAdapter)
    {
        HOST_CHECK(Length >= sizeof(Remote));
        *Result = sizeof(Remote);
        memcpy(Buffer, Remote, sizeof(Remote));
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Property == DevicePropertyHardwareID && Length >= sizeof(Ids));
    *Result = sizeof(Ids);
    if (IdFails)
        return STATUS_BUFFER_TOO_SMALL;
    memcpy(Buffer, Ids, sizeof(Ids));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterPlugPlayNotification(IO_NOTIFICATION_EVENT_CATEGORY Category, ULONG Flags, PVOID Data, PDRIVER_OBJECT DriverObject,
                                              PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Callback, PVOID Context, PVOID *Entry)
{
    HOST_DISPLAY *Display;

    HOST_CHECK(DriverObject == (PDRIVER_OBJECT)&Driver);
    if (Category == EventCategoryDeviceInterfaceChange)
    {
        HOST_CHECK(Flags == PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES && ArrivalCallback == NULL);
        ArrivalCallback = Callback;
        *Entry = &ArrivalCallback;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Category == EventCategoryTargetDeviceChange);
    HOST_CHECK_MSG(LockDepth == 1 && LockExclusive, "a removal can be told before the device is in the list");
    if (WatchFails)
        return STATUS_INSUFFICIENT_RESOURCES;
    Display = CONTAINING_RECORD(Data, HOST_DISPLAY, FileReferences);
    HOST_CHECK_MSG(Display->Callback == NULL, "a device is watched twice");
    Display->Callback = Callback;
    Display->Context = Context;
    *Entry = Display;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoUnregisterPlugPlayNotification(PVOID Entry)
{
    HOST_DISPLAY *Display = Entry;

    HOST_CHECK_MSG(LockDepth == 0, "a watch ends with the list locked");
    HOST_CHECK(Display->Callback != NULL);
    Display->Callback = NULL;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    LONG *References = Object;

    HOST_CHECK_MSG(*References > 0, "an object is released twice");
    return --*References;
}

static ULONG ListedCount(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    LONG Previous = -1;

    for (Entry = W32kDisplayDevices.Flink; Entry != &W32kDisplayDevices; Entry = Entry->Flink)
    {
        PW32K_DISPLAY_DEVICE Device = CONTAINING_RECORD(Entry, W32K_DISPLAY_DEVICE, Link);

        HOST_CHECK_MSG((LONG)Device->Number > Previous, "number %lu is out of order or listed twice", (unsigned long)Device->Number);
        HOST_CHECK(Displays[Device->Number].Callback != NULL && Displays[Device->Number].AdapterReferences == 1);
        Previous = (LONG)Device->Number;
        Count++;
    }
    return Count;
}

static VOID CheckIdle(ULONG Expected)
{
    ULONG Number, Listed = ListedCount();

    HOST_CHECK_MSG(Listed == Expected, "%lu devices are listed, not %lu", (unsigned long)Listed, (unsigned long)Expected);
    HOST_CHECK_MSG(LiveDevices == (LONG)Expected, "%ld entries for %lu devices", (long)LiveDevices, (unsigned long)Expected);
    HOST_CHECK(W32kDisplayArrivals == 0 && QueuedScans == 0 && LockDepth == 0 && Regions == 0);
    for (Number = 0; Number < MAX_NUMBER; Number++)
        HOST_CHECK_MSG(Displays[Number].FileReferences == 0, "display %lu stays open", (unsigned long)Number);
}

static VOID RemoveAll(VOID)
{
    ULONG Number;

    for (Number = 0; Number < MAX_NUMBER; Number++)
    {
        Displays[Number].Present = FALSE;
        if (Displays[Number].Callback != NULL)
            Tell(Number, &GUID_TARGET_DEVICE_REMOVE_COMPLETE);
        HOST_CHECK(Displays[Number].AdapterReferences == 0);
    }
    LastNumber = 0;
    CheckIdle(0);
}

static VOID TestArrivals(VOID)
{
    DEVICE_INTERFACE_CHANGE_NOTIFICATION Left = { .Event = GUID_DEVICE_INTERFACE_REMOVAL };
    WCHAR Id[128];
    ULONG Number;

    Arrive(2);
    Arrive(0);
    Arrive(1);
    HOST_CHECK_MSG(QueuedScans == 1, "three arrivals queue %ld scans", (long)QueuedScans);
    RunScans();
    CheckIdle(3);
    HOST_CHECK(NT_SUCCESS(ArrivalCallback(&Left, NULL)));
    CheckIdle(3);

    W32kQueryDisplayHardwareId(1, Id, RTL_NUMBER_OF(Id));
    HOST_CHECK(Id[0] == L'T' && Id[5] == L'D' && Id[12] == UNICODE_NULL);
    W32kQueryDisplayHardwareId(5, Id, RTL_NUMBER_OF(Id));
    HOST_CHECK(Id[0] == UNICODE_NULL);

    Number = 0;
    HOST_CHECK(W32kQueryOtherDisplayDevice(&Number, 1, 0, &Number) && Number == 1);
    Number = 0;
    HOST_CHECK(W32kQueryOtherDisplayDevice(&Number, 1, 1, &Number) && Number == 2);
    Number = 0;
    HOST_CHECK(!W32kQueryOtherDisplayDevice(&Number, 1, 2, &Number));
    HOST_CHECK(W32kQueryOtherDisplayDevice(NULL, 0, 0, &Number) && Number == 0);
    RemoveAll();
}

/* An adapter arrives at each point of a scan: before, at and behind the place the scan has reached */
static VOID TestArrivalDuringScan(VOID)
{
    ULONG Point;

    for (Point = 0; Point <= MAX_NUMBER; Point++)
    {
        for (Arriving = 0; Arriving < 5; Arriving++)
        {
            if (Arriving == 1 || Arriving == 3)
                continue;
            if (Point > 3 && Point != MAX_NUMBER)
                continue;
            ArriveAt = MAXULONG;
            Arrive(1);
            Arrive(3);
            Scans = 0;
            ArriveAt = Point;
            RunScans();
            HOST_CHECK_MSG(ArriveAt == MAXULONG, "the arrival at %lu did not come", (unsigned long)Point);
            HOST_CHECK_MSG(Scans == 1, "%ld workers scan for an arrival at %lu", (long)Scans, (unsigned long)Point);
            CheckIdle(3);
            HOST_CHECK_MSG(Displays[Arriving].Callback != NULL, "display %lu that arrived at %lu is missing",
                           (unsigned long)Arriving, (unsigned long)Point);
            RemoveAll();
        }
    }
}

static VOID TestRemoval(VOID)
{
    Arrive(0);
    Arrive(1);
    RunScans();
    Tell(1, &GUID_TARGET_DEVICE_QUERY_REMOVE);
    CheckIdle(2);
    Tell(1, &GUID_TARGET_DEVICE_REMOVE_CANCELLED);
    CheckIdle(2);
    Displays[1].Present = FALSE;
    Tell(1, &GUID_TARGET_DEVICE_REMOVE_COMPLETE);
    CheckIdle(1);
    Arrive(1);
    RunScans();
    CheckIdle(2);
    RemoveAll();
}

static VOID TestRemoteDisplay(VOID)
{
    BOOLEAN Watched;
    ULONG Number = 0;

    Arrive(0);
    RunScans();
    RemoteAdapter = TRUE;
    Arrive(1);
    RunScans();
    RemoteAdapter = FALSE;
    CheckIdle(2);
    HOST_CHECK(W32kUseDisplayDevice(0, &Watched) && Watched);
    HOST_CHECK(!W32kUseDisplayDevice(1, &Watched) && !Watched);
    HOST_CHECK(!W32kQueryOtherDisplayDevice(&Number, 1, 0, &Number));

    Console = FALSE;
    HOST_CHECK(!W32kUseDisplayDevice(0, &Watched) && !Watched);
    HOST_CHECK(W32kUseDisplayDevice(1, &Watched) && Watched);
    HOST_CHECK(!W32kUseDisplayDevice(1, &Watched) && !Watched);
    W32kReleaseDisplayDevice(1);
    HOST_CHECK(W32kUseDisplayDevice(1, &Watched) && Watched);
    W32kReleaseDisplayDevice(1);
    Console = TRUE;
    W32kReleaseDisplayDevice(0);
    RemoveAll();
}

static VOID TestFailures(VOID)
{
    BOOLEAN *const Fails[] = { &AdapterFails, &WatchFails, &PoolFails };
    WCHAR Id[8];
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Fails); Index++)
    {
        *Fails[Index] = TRUE;
        Arrive(1);
        RunScans();
        CheckIdle(0);
        HOST_CHECK(Displays[1].AdapterReferences == 0);
        *Fails[Index] = FALSE;
        Arrive(1);
        RunScans();
        CheckIdle(1);
        RemoveAll();
    }
    IdFails = TRUE;
    Arrive(1);
    RunScans();
    CheckIdle(1);
    W32kQueryDisplayHardwareId(1, Id, RTL_NUMBER_OF(Id));
    HOST_CHECK(Id[0] == UNICODE_NULL);
    IdFails = FALSE;
    RemoveAll();
}

int main(void)
{
    HOST_CHECK(NT_SUCCESS(W32kInitializeDisplayDevices((PDRIVER_OBJECT)&Driver)));
    HOST_CHECK(NT_SUCCESS(W32kInitializeDisplayDevices((PDRIVER_OBJECT)&Driver)));
    W32kWatchDisplayDevices(&Signals[0]);
    W32kWatchDisplayDevices(&Signals[1]);
    HOST_CHECK(ArrivalCallback != NULL);

    TestArrivals();
    TestArrivalDuringScan();
    TestRemoval();
    TestRemoteDisplay();
    TestFailures();
    return HOST_CHECK_DONE();
}
