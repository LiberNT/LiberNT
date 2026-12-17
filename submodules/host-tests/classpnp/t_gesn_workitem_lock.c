/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The GESN-disable work item holds the class remove lock until its registry write is done
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define DEBUG_USE_KDPRINT
#define DEBUG_MAIN_SOURCE 1
#include "drivers/storage/class/classpnp/autorun.c"
#include <hostrt.h>
#include <string.h>

typedef struct _TEST_DEVICE {
    DEVICE_OBJECT Device;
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
    EventRegistry,
    EventFreeWorkItem
} EVENT_KIND;

typedef struct _EVENT_RECORD {
    EVENT_KIND Kind;
    ULONG_PTR Tag;
    LONG Balance;
} EVENT_RECORD, *PEVENT_RECORD;

static LONG RemoveLockBalance;
static ULONG EventCount;
static EVENT_RECORD Events[16];
static PFAKE_WORK_ITEM AllocatedWorkItem;
static PFAKE_WORK_ITEM QueuedWorkItem;
static ULONG AllocateWorkItemCalls;
static ULONG QueueWorkItemCalls;
static BOOLEAN WorkItemRemovePending;
static BOOLEAN FailNextAllocation;
static NTSTATUS RegistryStatus = STATUS_SUCCESS;

static VOID RecordEvent(EVENT_KIND Kind, PVOID Tag)
{
    if (EventCount < sizeof(Events) / sizeof(Events[0]))
    {
        Events[EventCount].Kind = Kind;
        Events[EventCount].Tag = (ULONG_PTR)Tag;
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

NTSTATUS
NTAPI
ClassSetDeviceParameter(
    _In_ PFUNCTIONAL_DEVICE_EXTENSION FdoExtension,
    _In_opt_ PWSTR SubkeyName,
    _In_ PWSTR ParameterName,
    _In_ ULONG ParameterValue
    )
{
    (void)FdoExtension;
    (void)SubkeyName;
    (void)ParameterName;
    (void)ParameterValue;
    RecordEvent(EventRegistry, NULL);
    return RegistryStatus;
}

PIO_WORKITEM
NTAPI
IoAllocateWorkItem(
    PDEVICE_OBJECT DeviceObject
    )
{
    PFAKE_WORK_ITEM Item;

    AllocateWorkItemCalls++;
    if (FailNextAllocation)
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

static BOOLEAN IsEvent(ULONG Index, EVENT_KIND Kind, PVOID Tag, LONG Balance)
{
    return EventCount > Index &&
           Events[Index].Kind == Kind &&
           Events[Index].Tag == (ULONG_PTR)Tag &&
           Events[Index].Balance == Balance;
}


static INT EventKindAt(ULONG Index)
{
    return EventCount > Index ? Events[Index].Kind : 0;
}

static ULONG_PTR EventTagAt(ULONG Index)
{
    return EventCount > Index ? Events[Index].Tag : 0;
}

static long EventBalanceAt(ULONG Index)
{
    return EventCount > Index ? Events[Index].Balance : -1;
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
    FailNextAllocation = FALSE;
}

static NTSTATUS RunCompletion(TEST_DEVICE *Test, PIRP *ResultIrp)
{
    struct {
        NOTIFICATION_EVENT_STATUS_HEADER Header;
        UCHAR Data[4];
    } GesnData;
    SCSI_REQUEST_BLOCK Srb;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    RtlZeroMemory(Test, sizeof(*Test));
    RtlZeroMemory(&GesnData, sizeof(GesnData));
    RtlZeroMemory(&Srb, sizeof(Srb));

    Test->Device.DeviceExtension = &Test->FdoExtension;
    Test->FdoExtension.CommonExtension.DeviceObject = &Test->Device;
    Test->FdoExtension.CommonExtension.IsFdo = TRUE;
    Test->FdoExtension.PrivateFdoData = &Test->PrivateData;
    Test->FdoExtension.MediaChangeDetectionInfo = &Test->Info;

    Irp = HostAllocateIrp(2);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = &Test->Device;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 8;

    Test->Info.MediaChangeIrp = Irp;
    Test->Info.MediaChangeIrpInUse = 1;
    Test->Info.MediaChangeRetryCount = MAXIMUM_IMMEDIATE_MCN_RETRIES;
    Test->Info.Gesn.Supported = TRUE;
    Test->Info.Gesn.HackEventMask = TRUE;
    Test->Info.Gesn.EventMask = (1U << NOTIFICATION_OPERATIONAL_CHANGE_CLASS_EVENTS) |
                                (1U << NOTIFICATION_POWER_MANAGEMENT_CLASS_EVENTS);
    Test->Info.Gesn.Buffer = (PUCHAR)&GesnData;
    Test->Info.Gesn.BufferSize = sizeof(GesnData);
    GesnData.Header.NotificationClass = NOTIFICATION_OPERATIONAL_CHANGE_CLASS_EVENTS;
    GesnData.Data[0] = 0;

    Srb.SrbStatus = SRB_STATUS_SUCCESS;

    /* The MCN IRP acquisition is already outstanding when its completion routine runs. */
    RemoveLockBalance = 1;

    *ResultIrp = Irp;
    return ClasspMediaChangeDetectionCompletion(NULL, Irp, &Srb);
}

static VOID CheckQueuedSuccessPath(VOID)
{
    TEST_DEVICE Test;
    NTSTATUS Status;
    PIRP Irp;

    ResetFake();
    Status = RunCompletion(&Test, &Irp);

    HOST_CHECK_MSG(Status == STATUS_MORE_PROCESSING_REQUIRED, "completion status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(AllocateWorkItemCalls == 1, "%lu work items allocated", (unsigned long)AllocateWorkItemCalls);
    HOST_CHECK_MSG(QueueWorkItemCalls == 1, "%lu work items queued", (unsigned long)QueueWorkItemCalls);
    HOST_CHECK_MSG(QueuedWorkItem == AllocatedWorkItem, "queued item %p allocated item %p", QueuedWorkItem, AllocatedWorkItem);
    HOST_CHECK_MSG(QueuedWorkItem && QueuedWorkItem->Routine == ClasspDisableGesn, "worker routine %p", QueuedWorkItem ? (PVOID)QueuedWorkItem->Routine : NULL);
    HOST_CHECK_MSG(QueuedWorkItem && QueuedWorkItem->Context == (PVOID)QueuedWorkItem, "worker context %p item %p", QueuedWorkItem ? QueuedWorkItem->Context : NULL, QueuedWorkItem);
    HOST_CHECK_MSG(Test.Info.Gesn.Supported == FALSE, "GESN supported is %u", Test.Info.Gesn.Supported);
    HOST_CHECK_MSG(Test.Info.MediaChangeRetryCount == 0, "retry count is %ld", (long)Test.Info.MediaChangeRetryCount);

    HOST_CHECK_MSG(IsEvent(0, EventAcquire, (PVOID)AllocatedWorkItem, 2),
                   "event0 kind %d tag 0x%llx balance %ld item %p",
                   EventKindAt(0),
                   (unsigned long long)EventTagAt(0),
                   EventBalanceAt(0),
                   AllocatedWorkItem);
    HOST_CHECK_MSG(IsEvent(2, EventRelease, (PVOID)Irp, 2),
                   "event2 kind %d tag 0x%llx balance %ld irp %p",
                   EventKindAt(2),
                   (unsigned long long)EventTagAt(2),
                   EventBalanceAt(2),
                   Irp);
    HOST_CHECK_MSG(RemoveLockBalance == 1, "balance before worker is %ld", (long)RemoveLockBalance);

    if (QueuedWorkItem && QueuedWorkItem->Routine)
        QueuedWorkItem->Routine(&Test.Device, QueuedWorkItem->Context);

    HOST_CHECK_MSG(IsEvent(4, EventRegistry, NULL, 1),
                   "event4 kind %d tag 0x%llx balance %ld",
                   EventKindAt(4),
                   (unsigned long long)EventTagAt(4),
                   EventBalanceAt(4));
    HOST_CHECK_MSG(IsEvent(5, EventRelease, (PVOID)AllocatedWorkItem, 0),
                   "event5 kind %d tag 0x%llx balance %ld item %p",
                   EventKindAt(5),
                   (unsigned long long)EventTagAt(5),
                   EventBalanceAt(5),
                   AllocatedWorkItem);
    HOST_CHECK_MSG(IsEvent(6, EventFreeWorkItem, (PVOID)AllocatedWorkItem, 0),
                   "event6 kind %d tag 0x%llx balance %ld item %p",
                   EventKindAt(6),
                   (unsigned long long)EventTagAt(6),
                   EventBalanceAt(6),
                   AllocatedWorkItem);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "final balance is %ld", (long)RemoveLockBalance);

    free(Irp);
}

static VOID CheckRemovePendingPath(VOID)
{
    TEST_DEVICE Test;
    NTSTATUS Status;
    PIRP Irp;
    PVOID WorkItemValue;

    ResetFake();
    WorkItemRemovePending = TRUE;
    Status = RunCompletion(&Test, &Irp);
    WorkItemValue = AllocatedWorkItem;

    HOST_CHECK_MSG(Status == STATUS_MORE_PROCESSING_REQUIRED, "remove-pending completion status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(AllocateWorkItemCalls == 1, "remove-pending allocations %lu", (unsigned long)AllocateWorkItemCalls);
    HOST_CHECK_MSG(QueueWorkItemCalls == 0, "remove-pending queues %lu", (unsigned long)QueueWorkItemCalls);
    HOST_CHECK_MSG(IsEvent(0, EventAcquire, WorkItemValue, 2),
                   "remove event0 kind %d tag 0x%llx balance %ld item %p",
                   EventKindAt(0),
                   (unsigned long long)EventTagAt(0),
                   EventBalanceAt(0),
                   WorkItemValue);
    HOST_CHECK_MSG(IsEvent(1, EventRelease, WorkItemValue, 1),
                   "remove event1 kind %d tag 0x%llx balance %ld item %p",
                   EventKindAt(1),
                   (unsigned long long)EventTagAt(1),
                   EventBalanceAt(1),
                   WorkItemValue);
    HOST_CHECK_MSG(IsEvent(2, EventFreeWorkItem, WorkItemValue, 1),
                   "remove event2 kind %d tag 0x%llx balance %ld item %p",
                   EventKindAt(2),
                   (unsigned long long)EventTagAt(2),
                   EventBalanceAt(2),
                   WorkItemValue);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "remove-pending final balance is %ld", (long)RemoveLockBalance);

    if (QueuedWorkItem)
        IoFreeWorkItem((PIO_WORKITEM)QueuedWorkItem);
    free(Irp);
}


static VOID CheckAllocationFailurePath(VOID)
{
    TEST_DEVICE Test;
    NTSTATUS Status;
    PIRP Irp;

    ResetFake();
    FailNextAllocation = TRUE;
    Status = RunCompletion(&Test, &Irp);

    HOST_CHECK_MSG(Status == STATUS_MORE_PROCESSING_REQUIRED, "allocation-failure completion status 0x%lx", (unsigned long)Status);
    HOST_CHECK_MSG(AllocateWorkItemCalls == 1, "allocation-failure allocator calls %lu", (unsigned long)AllocateWorkItemCalls);
    HOST_CHECK_MSG(QueueWorkItemCalls == 0, "allocation-failure queues %lu", (unsigned long)QueueWorkItemCalls);
    HOST_CHECK_MSG(RemoveLockBalance == 0, "allocation-failure final balance is %ld", (long)RemoveLockBalance);

    free(Irp);
}

int main(void)
{
    CheckQueuedSuccessPath();
    CheckRemovePendingPath();
    CheckAllocationFailurePath();
    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: the GESN-disable work item holds the class remove lock through its registry write");
        return CheckResult;
    }
}
