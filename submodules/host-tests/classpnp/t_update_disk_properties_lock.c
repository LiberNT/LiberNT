/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disk-properties work items hold the class remove lock through their callback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DEBUG_USE_KDPRINT
#include "drivers/storage/class/classpnp/classp.h"
#include <hostrt.h>
#include <string.h>

VOID ClasspInternalSetMediaChangeState(
    IN PFUNCTIONAL_DEVICE_EXTENSION FdoExtension,
    IN MEDIA_CHANGE_DETECTION_STATE NewState,
    IN BOOLEAN KnownStateChange
    );

typedef struct _TEST_DEVICE {
    DEVICE_OBJECT Device;
    DEVICE_OBJECT TopDevice;
    FUNCTIONAL_DEVICE_EXTENSION FdoExtension;
    CLASS_PRIVATE_FDO_DATA PrivateData;
    MEDIA_CHANGE_DETECTION_INFO Info;
} TEST_DEVICE;

typedef struct _FAKE_WORK_ITEM {
    PDEVICE_OBJECT DeviceObject;
    PIO_WORKITEM_ROUTINE Routine;
    PVOID Context;
    BOOLEAN Queued;
} FAKE_WORK_ITEM, *PFAKE_WORK_ITEM;

typedef enum _EVENT_KIND {
    EventAcquire,
    EventRelease,
    EventFreeWorkItem,
    EventUpdateIrp
} EVENT_KIND;

typedef struct _EVENT_RECORD {
    EVENT_KIND Kind;
    PVOID Tag;
    LONG Balance;
} EVENT_RECORD, *PEVENT_RECORD;

static LONG RemoveLockBalance;
static ULONG EventCount;
static EVENT_RECORD Events[32];
static PFAKE_WORK_ITEM AllocatedWorkItem;
static PFAKE_WORK_ITEM QueuedWorkItem;
static ULONG AllocateWorkItemCalls;
static ULONG QueueWorkItemCalls;
static BOOLEAN WorkItemRemovePending;
static BOOLEAN FailWorkItemAllocation;
static BOOLEAN FailUpdateIrpAllocation;
static ULONG BuildUpdateIrpCalls;
static ULONG UpdateIrpCalls;
static ULONG LastUpdateIoctl;
static PDEVICE_OBJECT LastUpdateDevice;
static PKEVENT LastUpdateEvent;
static PIO_STATUS_BLOCK LastUpdateStatusBlock;
static PVOID CapacityBuffer;
static ULONG CapacityBufferLen;
static PKEVENT CapacityEvent;
static PIRP CapacityIrp;
static BOOLEAN CapacityUse16ByteCdb;
static ULONG BuildInputMdlCalls;
static ULONG FreeInputMdlCalls;
static ULONG SubmitCapacityCalls;
static MDL FakeMdl;
static PVOID FakeTransferPacket;

static VOID RecordEvent(EVENT_KIND Kind, PVOID Tag)
{
    if (EventCount < sizeof(Events) / sizeof(Events[0]))
    {
        Events[EventCount].Kind = Kind;
        Events[EventCount].Tag = Tag;
        Events[EventCount].Balance = RemoveLockBalance;
    }
    EventCount++;
}

ULONG
NTAPI
ClassAcquireRemoveLockEx(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Tag,
    _In_ PCSTR File,
    _In_ ULONG Line
    )
{
    (void)DeviceObject;
    (void)File;
    (void)Line;
    RemoveLockBalance++;
    RecordEvent(EventAcquire, Tag);
    if (WorkItemRemovePending && Tag == (PVOID)AllocatedWorkItem)
        return REMOVE_PENDING;
    return NO_REMOVE;
}

VOID
NTAPI
ClassReleaseRemoveLock(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PIRP Tag
    )
{
    (void)DeviceObject;
    RemoveLockBalance--;
    RecordEvent(EventRelease, Tag);
}

PIO_WORKITEM
NTAPI
IoAllocateWorkItem(
    PDEVICE_OBJECT DeviceObject
    )
{
    PFAKE_WORK_ITEM Item;

    AllocateWorkItemCalls++;
    if (FailWorkItemAllocation)
        return NULL;

    Item = calloc(1, sizeof(*Item));
    if (!Item)
        HostFail("no memory for a fake work item");
    Item->DeviceObject = DeviceObject;
    AllocatedWorkItem = Item;
    return (PIO_WORKITEM)Item;
}

VOID
NTAPI
IoQueueWorkItem(
    PIO_WORKITEM IoWorkItem,
    PIO_WORKITEM_ROUTINE WorkerRoutine,
    WORK_QUEUE_TYPE QueueType,
    PVOID Context
    )
{
    PFAKE_WORK_ITEM Item = (PFAKE_WORK_ITEM)IoWorkItem;

    (void)QueueType;
    QueueWorkItemCalls++;
    Item->Routine = WorkerRoutine;
    Item->Context = Context;
    Item->Queued = TRUE;
    QueuedWorkItem = Item;
}

VOID
NTAPI
IoFreeWorkItem(
    PIO_WORKITEM IoWorkItem
    )
{
    PFAKE_WORK_ITEM Item = (PFAKE_WORK_ITEM)IoWorkItem;

    RecordEvent(EventFreeWorkItem, IoWorkItem);
    Item->Queued = FALSE;
    free(Item);
}

PIRP
NTAPI
IoBuildDeviceIoControlRequest(
    _In_ ULONG IoControlCode,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ BOOLEAN InternalDeviceIoControl,
    _In_opt_ PKEVENT Event,
    _Out_ PIO_STATUS_BLOCK IoStatusBlock
    )
{
    (void)InputBuffer;
    (void)InputBufferLength;
    (void)OutputBuffer;
    (void)OutputBufferLength;
    (void)InternalDeviceIoControl;
    BuildUpdateIrpCalls++;
    LastUpdateIoctl = IoControlCode;
    LastUpdateDevice = DeviceObject;
    LastUpdateEvent = Event;
    LastUpdateStatusBlock = IoStatusBlock;
    if (FailUpdateIrpAllocation)
        return NULL;
    return HostAllocateIrp(1);
}

NTSTATUS
NTAPI
IofCallDriver(
    PDEVICE_OBJECT DeviceObject,
    PIRP Irp
    )
{
    UpdateIrpCalls++;
    RecordEvent(EventUpdateIrp, DeviceObject);
    if (LastUpdateStatusBlock)
    {
        LastUpdateStatusBlock->Status = STATUS_SUCCESS;
        LastUpdateStatusBlock->Information = 0;
    }
    if (LastUpdateEvent)
        KeSetEvent(LastUpdateEvent, IO_NO_INCREMENT, FALSE);
    IoFreeIrp(Irp);
    return STATUS_SUCCESS;
}

PMDL
NTAPI
BuildDeviceInputMdl(PVOID Buffer, ULONG BufferLen)
{
    (void)Buffer;
    (void)BufferLen;
    BuildInputMdlCalls++;
    return &FakeMdl;
}

VOID
NTAPI
FreeDeviceInputMdl(PMDL Mdl)
{
    (void)Mdl;
    FreeInputMdlCalls++;
}

PTRANSFER_PACKET
NTAPI
DequeueFreeTransferPacket(PDEVICE_OBJECT Fdo, BOOLEAN AllocIfNeeded)
{
    (void)Fdo;
    (void)AllocIfNeeded;
    return (PTRANSFER_PACKET)&FakeTransferPacket;
}

VOID
NTAPI
SetupDriveCapacityTransferPacket(
    TRANSFER_PACKET *Pkt,
    PVOID ReadCapacityBuffer,
    ULONG ReadCapacityBufferLen,
    PKEVENT SyncEventPtr,
    PIRP OriginalIrp,
    BOOLEAN Use16ByteCdb
    )
{
    (void)Pkt;
    CapacityBuffer = ReadCapacityBuffer;
    CapacityBufferLen = ReadCapacityBufferLen;
    CapacityEvent = SyncEventPtr;
    CapacityIrp = OriginalIrp;
    CapacityUse16ByteCdb = Use16ByteCdb;
}

NTSTATUS
NTAPI
SubmitTransferPacket(PTRANSFER_PACKET Pkt)
{
    PUCHAR Bytes = CapacityBuffer;

    (void)Pkt;
    SubmitCapacityCalls++;
    RtlZeroMemory(CapacityBuffer, CapacityBufferLen);
    if (CapacityUse16ByteCdb)
    {
        Bytes[6] = 0x20;
        Bytes[10] = 0x02;
    }
    else
    {
        Bytes[2] = 0x20;
        Bytes[6] = 0x02;
    }
    CapacityIrp->IoStatus.Status = STATUS_SUCCESS;
    CapacityIrp->IoStatus.Information = CapacityBufferLen;
    KeSetEvent(CapacityEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

ULONG
NTAPI
ClasspCalculateLogicalSectorSize(
    _In_ PDEVICE_OBJECT Fdo,
    _In_ ULONG BytesPerBlockInBigEndian
    )
{
    ULONG LogicalSectorSize;

    (void)Fdo;
    REVERSE_BYTES(&LogicalSectorSize, &BytesPerBlockInBigEndian);
    if (LogicalSectorSize == 0)
        LogicalSectorSize = 512;
    else
    {
        while (LogicalSectorSize & (LogicalSectorSize - 1))
            LogicalSectorSize &= LogicalSectorSize - 1;
    }
    return LogicalSectorSize;
}

static BOOLEAN IsEvent(ULONG Index, EVENT_KIND Kind, PVOID Tag, LONG Balance)
{
    return EventCount > Index &&
           Events[Index].Kind == Kind &&
           Events[Index].Tag == Tag &&
           Events[Index].Balance == Balance;
}

static VOID ResetFake(VOID)
{
    RemoveLockBalance = 0;
    EventCount = 0;
    RtlZeroMemory(Events, sizeof(Events));
    AllocatedWorkItem = NULL;
    QueuedWorkItem = NULL;
    AllocateWorkItemCalls = 0;
    QueueWorkItemCalls = 0;
    WorkItemRemovePending = FALSE;
    FailWorkItemAllocation = FALSE;
    FailUpdateIrpAllocation = FALSE;
    BuildUpdateIrpCalls = 0;
    UpdateIrpCalls = 0;
    LastUpdateIoctl = 0;
    LastUpdateDevice = NULL;
    LastUpdateEvent = NULL;
    LastUpdateStatusBlock = NULL;
    CapacityBuffer = NULL;
    CapacityBufferLen = 0;
    CapacityEvent = NULL;
    CapacityIrp = NULL;
    CapacityUse16ByteCdb = FALSE;
    BuildInputMdlCalls = 0;
    FreeInputMdlCalls = 0;
    SubmitCapacityCalls = 0;
}

static VOID SetupDevice(TEST_DEVICE *Test)
{
    RtlZeroMemory(Test, sizeof(*Test));
    Test->Device.DeviceExtension = &Test->FdoExtension;
    Test->Device.AttachedDevice = &Test->TopDevice;
    Test->FdoExtension.CommonExtension.DeviceObject = &Test->Device;
    Test->FdoExtension.CommonExtension.IsFdo = TRUE;
    Test->FdoExtension.CommonExtension.CurrentState = IRP_MN_START_DEVICE;
    Test->FdoExtension.PrivateFdoData = &Test->PrivateData;
    Test->FdoExtension.MediaChangeDetectionInfo = &Test->Info;
    Test->FdoExtension.DeviceFlags = DEV_USE_16BYTE_CDB;
    Test->PrivateData.HwMaxXferLen = 0x100000;
    Test->PrivateData.IsCachedDriveCapDataValid = TRUE;
    Test->Info.MediaChangeDetectionState = MediaNotPresent;
    Test->Info.MediaChangeDetectionDisableCount = 1;
}

static VOID RunQueuedWorker(TEST_DEVICE *Test)
{
    if (QueuedWorkItem && QueuedWorkItem->Routine)
        QueuedWorkItem->Routine(&Test->Device, QueuedWorkItem->Context);
}

static VOID CheckSuccessfulWorker(ULONG IndexBase, TEST_DEVICE *Test, PCSTR Name)
{
    PVOID Item = AllocatedWorkItem;

    HOST_CHECK_MSG(AllocateWorkItemCalls == 1, "%s allocations %lu", Name, (unsigned long)AllocateWorkItemCalls);
    HOST_CHECK_MSG(QueueWorkItemCalls == 1, "%s queues %lu", Name, (unsigned long)QueueWorkItemCalls);
    HOST_CHECK_MSG(QueuedWorkItem == AllocatedWorkItem, "%s queued item %p allocated item %p", Name, QueuedWorkItem, AllocatedWorkItem);
    HOST_CHECK_MSG(QueuedWorkItem && QueuedWorkItem->Routine == ClasspUpdateDiskProperties, "%s worker routine %p", Name, QueuedWorkItem ? (PVOID)QueuedWorkItem->Routine : NULL);
    HOST_CHECK_MSG(QueuedWorkItem && QueuedWorkItem->Context == (PVOID)QueuedWorkItem, "%s context %p item %p", Name, QueuedWorkItem ? QueuedWorkItem->Context : NULL, QueuedWorkItem);
    HOST_CHECK_MSG(Test->PrivateData.UpdateDiskPropertiesWorkItemActive == 1, "%s active flag before worker %lu", Name, (unsigned long)Test->PrivateData.UpdateDiskPropertiesWorkItemActive);
    HOST_CHECK_MSG(IsEvent(0, EventAcquire, Item, 1),
                   "%s event0 kind %d tag %p balance %ld item %p",
                   Name,
                   EventCount > 0 ? Events[0].Kind : 0,
                   EventCount > 0 ? Events[0].Tag : NULL,
                   EventCount > 0 ? (long)Events[0].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(RemoveLockBalance == 1, "%s balance before worker %ld", Name, (long)RemoveLockBalance);

    RunQueuedWorker(Test);

    HOST_CHECK_MSG(BuildUpdateIrpCalls == 1, "%s update IRP builds %lu", Name, (unsigned long)BuildUpdateIrpCalls);
    HOST_CHECK_MSG(UpdateIrpCalls == 1, "%s update IRP calls %lu", Name, (unsigned long)UpdateIrpCalls);
    HOST_CHECK_MSG(LastUpdateIoctl == IOCTL_DISK_UPDATE_PROPERTIES, "%s update ioctl 0x%lx", Name, (unsigned long)LastUpdateIoctl);
    HOST_CHECK_MSG(LastUpdateDevice == &Test->TopDevice, "%s update target %p top %p", Name, LastUpdateDevice, &Test->TopDevice);
    HOST_CHECK_MSG(IsEvent(IndexBase + 1, EventUpdateIrp, &Test->TopDevice, 1),
                   "%s update event kind %d tag %p balance %ld top %p",
                   Name,
                   EventCount > IndexBase + 1 ? Events[IndexBase + 1].Kind : 0,
                   EventCount > IndexBase + 1 ? Events[IndexBase + 1].Tag : NULL,
                   EventCount > IndexBase + 1 ? (long)Events[IndexBase + 1].Balance : -1L,
                   &Test->TopDevice);
    HOST_CHECK_MSG(IsEvent(IndexBase + 2, EventRelease, Item, 0),
                   "%s release event kind %d tag %p balance %ld item %p",
                   Name,
                   EventCount > IndexBase + 2 ? Events[IndexBase + 2].Kind : 0,
                   EventCount > IndexBase + 2 ? Events[IndexBase + 2].Tag : NULL,
                   EventCount > IndexBase + 2 ? (long)Events[IndexBase + 2].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(IsEvent(IndexBase + 3, EventFreeWorkItem, Item, 0),
                   "%s free event kind %d tag %p balance %ld item %p",
                   Name,
                   EventCount > IndexBase + 3 ? Events[IndexBase + 3].Kind : 0,
                   EventCount > IndexBase + 3 ? Events[IndexBase + 3].Tag : NULL,
                   EventCount > IndexBase + 3 ? (long)Events[IndexBase + 3].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(Test->PrivateData.UpdateDiskPropertiesWorkItemActive == 0, "%s active flag after worker %lu", Name, (unsigned long)Test->PrivateData.UpdateDiskPropertiesWorkItemActive);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "%s final balance %ld", Name, (long)RemoveLockBalance);
}

static VOID CheckMediaSuccess(VOID)
{
    TEST_DEVICE Test;

    ResetFake();
    SetupDevice(&Test);
    ClasspInternalSetMediaChangeState(&Test.FdoExtension, MediaPresent, TRUE);
    CheckSuccessfulWorker(0, &Test, "media");
}

static VOID CheckCapacitySuccess(VOID)
{
    TEST_DEVICE Test;
    NTSTATUS Status;

    ResetFake();
    SetupDevice(&Test);
    Status = ClassReadDriveCapacity(&Test.Device);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "capacity status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(SubmitCapacityCalls == 1, "capacity submits %lu", (unsigned long)SubmitCapacityCalls);
    CheckSuccessfulWorker(0, &Test, "capacity");
}

static VOID CheckRemovePending(BOOLEAN UseCapacity, PCSTR Name)
{
    TEST_DEVICE Test;
    NTSTATUS Status = STATUS_SUCCESS;
    PVOID Item;

    ResetFake();
    SetupDevice(&Test);
    WorkItemRemovePending = TRUE;
    if (UseCapacity)
        Status = ClassReadDriveCapacity(&Test.Device);
    else
        ClasspInternalSetMediaChangeState(&Test.FdoExtension, MediaPresent, TRUE);
    Item = AllocatedWorkItem;

    if (UseCapacity)
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s status 0x%lx", Name, (unsigned long)Status);
    HOST_CHECK_MSG(AllocateWorkItemCalls == 1, "%s allocations %lu", Name, (unsigned long)AllocateWorkItemCalls);
    HOST_CHECK_MSG(QueueWorkItemCalls == 0, "%s remove-pending queues %lu", Name, (unsigned long)QueueWorkItemCalls);
    HOST_CHECK_MSG(Test.PrivateData.UpdateDiskPropertiesWorkItemActive == 0, "%s remove-pending active flag %lu", Name, (unsigned long)Test.PrivateData.UpdateDiskPropertiesWorkItemActive);
    HOST_CHECK_MSG(IsEvent(0, EventAcquire, Item, 1),
                   "%s remove event0 kind %d tag %p balance %ld item %p",
                   Name,
                   EventCount > 0 ? Events[0].Kind : 0,
                   EventCount > 0 ? Events[0].Tag : NULL,
                   EventCount > 0 ? (long)Events[0].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(IsEvent(1, EventRelease, Item, 0),
                   "%s remove event1 kind %d tag %p balance %ld item %p",
                   Name,
                   EventCount > 1 ? Events[1].Kind : 0,
                   EventCount > 1 ? Events[1].Tag : NULL,
                   EventCount > 1 ? (long)Events[1].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(IsEvent(2, EventFreeWorkItem, Item, 0),
                   "%s remove event2 kind %d tag %p balance %ld item %p",
                   Name,
                   EventCount > 2 ? Events[2].Kind : 0,
                   EventCount > 2 ? Events[2].Tag : NULL,
                   EventCount > 2 ? (long)Events[2].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "%s remove-pending final balance %ld", Name, (long)RemoveLockBalance);

    if (QueuedWorkItem)
        IoFreeWorkItem((PIO_WORKITEM)QueuedWorkItem);
}

static VOID CheckAllocationFailure(BOOLEAN UseCapacity, PCSTR Name)
{
    TEST_DEVICE Test;
    NTSTATUS Status = STATUS_SUCCESS;

    ResetFake();
    SetupDevice(&Test);
    FailWorkItemAllocation = TRUE;
    if (UseCapacity)
        Status = ClassReadDriveCapacity(&Test.Device);
    else
        ClasspInternalSetMediaChangeState(&Test.FdoExtension, MediaPresent, TRUE);

    if (UseCapacity)
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s status 0x%lx", Name, (unsigned long)Status);
    HOST_CHECK_MSG(AllocateWorkItemCalls == 1, "%s allocation calls %lu", Name, (unsigned long)AllocateWorkItemCalls);
    HOST_CHECK_MSG(QueueWorkItemCalls == 0, "%s allocation-failure queues %lu", Name, (unsigned long)QueueWorkItemCalls);
    HOST_CHECK_MSG(Test.PrivateData.UpdateDiskPropertiesWorkItemActive == 0, "%s allocation-failure active flag %lu", Name, (unsigned long)Test.PrivateData.UpdateDiskPropertiesWorkItemActive);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "%s allocation-failure balance %ld", Name, (long)RemoveLockBalance);
}

static VOID CheckWorkerIrpFailure(VOID)
{
    TEST_DEVICE Test;
    PVOID Item;

    ResetFake();
    SetupDevice(&Test);
    ClasspInternalSetMediaChangeState(&Test.FdoExtension, MediaPresent, TRUE);
    Item = AllocatedWorkItem;
    FailUpdateIrpAllocation = TRUE;
    RunQueuedWorker(&Test);

    HOST_CHECK_MSG(BuildUpdateIrpCalls == 1, "irp-failure builds %lu", (unsigned long)BuildUpdateIrpCalls);
    HOST_CHECK_MSG(UpdateIrpCalls == 0, "irp-failure calls %lu", (unsigned long)UpdateIrpCalls);
    HOST_CHECK_MSG(Test.PrivateData.UpdateDiskPropertiesWorkItemActive == 0, "irp-failure active flag %lu", (unsigned long)Test.PrivateData.UpdateDiskPropertiesWorkItemActive);
    HOST_CHECK_MSG(IsEvent(1, EventRelease, Item, 0),
                   "irp-failure release event kind %d tag %p balance %ld item %p",
                   EventCount > 1 ? Events[1].Kind : 0,
                   EventCount > 1 ? Events[1].Tag : NULL,
                   EventCount > 1 ? (long)Events[1].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(IsEvent(2, EventFreeWorkItem, Item, 0),
                   "irp-failure free event kind %d tag %p balance %ld item %p",
                   EventCount > 2 ? Events[2].Kind : 0,
                   EventCount > 2 ? Events[2].Tag : NULL,
                   EventCount > 2 ? (long)Events[2].Balance : -1L,
                   Item);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "irp-failure final balance %ld", (long)RemoveLockBalance);
}

int main(void)
{
    CheckMediaSuccess();
    CheckCapacitySuccess();
    CheckRemovePending(FALSE, "media-remove");
    CheckRemovePending(TRUE, "capacity-remove");
    CheckAllocationFailure(FALSE, "media-allocate");
    CheckAllocationFailure(TRUE, "capacity-allocate");
    CheckWorkerIrpFailure();
    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: disk-properties work items hold the class remove lock through their callback");
        return CheckResult;
    }
}
