/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The idle request of the hub driver for a root hub: when its callback runs, and how the request ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define USE_REAL_CSQ
#include "usbport_fixture.h"

#define MILLISECOND 10000ULL
#define NOW 0x100000000ULL

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static ULONGLONG SystemTime;

typedef struct _REQUEST
{
    IRP Irp;
    IO_STACK_LOCATION Stack[1];
    USB_IDLE_CALLBACK_INFO Info;
    ULONG Callbacks, Completions;
    NTSTATUS Status;
} REQUEST, *PREQUEST;

static REQUEST First, Second;
static VOID (*CallbackHook)(VOID);

static PWORK_QUEUE_ITEM BareWorkItem;

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    HOST_CHECK_MSG(FALSE, "nothing keeps the controller from being removed before the work is done");
    HOST_CHECK(!BareWorkItem);
    BareWorkItem = WorkItem;
}

PIO_WORKITEM NTAPI IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    PIO_WORKITEM WorkItem = USBPORT_AllocPoolWithTagDbg(NonPagedPool, IoSizeofWorkItem(), USB_PORT_TAG, __FILE__, __LINE__);

    HOST_CHECK(DeviceObject == &Fdo);
    if (WorkItem)
        IoInitializeWorkItem(DeviceObject, WorkItem);
    return WorkItem;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM IoWorkItem)
{
    USBPORT_FreePoolWithTagDbg(IoWorkItem, USB_PORT_TAG, __FILE__, __LINE__);
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    PREQUEST Request = CONTAINING_RECORD(Irp, REQUEST, Irp);

    HOST_CHECK_MSG(!HeldCount, "a request is completed with a spin lock held");
    HOST_CHECK(!Irp->IoStatus.Information);
    Request->Completions++;
    Request->Status = Irp->IoStatus.Status;
}

static VOID NTAPI IdleCallback(PVOID Context)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    ((PREQUEST)Context)->Callbacks++;
    if (CallbackHook)
        CallbackHook();
}

static VOID SignalEvent(PRKEVENT Event)
{
    Event->Header.SignalState = 1;
}

static VOID Wait(ULONG Milliseconds)
{
    SystemTime += Milliseconds * MILLISECOND;
    HostSetSystemTime(SystemTime);
    HostSetInterruptTime(KeQueryInterruptTime() + Milliseconds * MILLISECOND);
}

static VOID Start(VOID)
{
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    RootHub.FdoDevice = &Fdo;
    RootHub.CommonExtension.DevicePowerState = PowerDeviceD0;
    Extension->CommonExtension.DevicePowerState = PowerDeviceD0;
    Extension->IdleLockCounter = -1;
    InitializeListHead(&Extension->IdleIrpList);
    InitializeListHead(&Extension->BadRequestList);
    IoCsqInitialize(&Extension->IdleIoCsq, USBPORT_InsertIdleIrp, USBPORT_RemoveIdleIrp, USBPORT_PeekNextIdleIrp,
                    USBPORT_AcquireIdleLock, USBPORT_ReleaseIdleLock, USBPORT_CompleteCanceledIdleIrp);
    IoCsqInitialize(&Extension->BadRequestIoCsq, USBPORT_InsertBadRequest, USBPORT_RemoveBadRequest, USBPORT_PeekNextBadRequest,
                    USBPORT_AcquireBadRequestLock, USBPORT_ReleaseBadRequestLock, USBPORT_CompleteCanceledBadRequest);
    EventHook = SignalEvent;
    CallbackHook = NULL;
    SystemTime = 0x1D0000000000000ULL;
    HostSetSystemTime(SystemTime);
    HostSetInterruptTime(NOW);
    USBPORT_StartTimer(&Fdo, 500);
}

static NTSTATUS Ask(PREQUEST Request)
{
    memset(Request, 0, sizeof(*Request));
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 1;
    Request->Irp.Tail.Overlay.CurrentStackLocation = Request->Stack;
    Request->Stack[0].DeviceObject = &RootHubPdo;
    Request->Stack[0].Parameters.DeviceIoControl.Type3InputBuffer = &Request->Info;
    Request->Info.IdleCallback = IdleCallback;
    Request->Info.IdleContext = Request;
    return USBPORT_IdleNotification(&RootHubPdo, &Request->Irp);
}

static ULONG RunWork(VOID)
{
    PWORK_QUEUE_ITEM WorkItem = BareWorkItem;
    ULONG Count;

    BareWorkItem = NULL;
    if (WorkItem)
        WorkItem->WorkerRoutine(WorkItem->Parameter);
    Count = HostRunWorkItems() + (WorkItem != NULL);
    HOST_CHECK_MSG(!PoolBlocks, "%u blocks are left", (unsigned)PoolBlocks);
    return Count;
}

static ULONG RunTimer(VOID)
{
    HostExpireTimer(&Extension->TimerObject);
    HostRunDpc(&Extension->TimerDpc);
    return RunWork();
}

static VOID CheckPending(const char *Name)
{
    HOST_CHECK_MSG(!First.Completions && Extension->IdleLockCounter == 0 && Extension->IdleIrpList.Flink == &First.Irp.Tail.Overlay.ListEntry &&
                   (First.Stack[0].Control & SL_PENDING_RETURNED), "%s: the request does not wait", Name);
}

static VOID CheckEnded(const char *Name)
{
    HOST_CHECK_MSG(First.Completions == 1 && First.Status == STATUS_CANCELLED, "%s: completed %u times with %08x", Name, (unsigned)First.Completions,
                   (unsigned)First.Status);
    HOST_CHECK_MSG(Extension->IdleLockCounter == -1 && IsListEmpty(&Extension->IdleIrpList), "%s: the request is still known", Name);
    First.Callbacks = 0;
    Wait(1000);
    RunTimer();
    HOST_CHECK_MSG(!First.Callbacks, "%s: the callback runs after the end", Name);
    HOST_CHECK_MSG(Ask(&First) == STATUS_PENDING, "%s: the next request is refused", Name);
    CheckPending(Name);
    USBPORT_StopControllerTimer(Extension);
}

static VOID TestTime(VOID)
{
    Start();
    HOST_CHECK(RunTimer() == 0);
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    CheckPending("a request");
    HOST_CHECK(Ask(&Second) == STATUS_DEVICE_BUSY && Second.Completions == 1 && Second.Status == STATUS_DEVICE_BUSY);
    CheckPending("a second request");

    Wait(499);
    RunTimer();
    HOST_CHECK_MSG(!First.Callbacks, "the root hub was in use 499 ms ago");
    Wait(1);
    RunTimer();
    HOST_CHECK_MSG(First.Callbacks == 1, "%u callbacks after 500 ms", (unsigned)First.Callbacks);
    CheckPending("after the callback");
    RunTimer();
    HOST_CHECK_MSG(First.Callbacks == 2, "%u callbacks while the root hub stays on", (unsigned)First.Callbacks);
    HOST_CHECK(!Second.Callbacks);
    USBPORT_EndIdleNotification(&Fdo);
    CheckEnded("the root hub is used again");
    USBPORT_EndIdleNotification(&Fdo);
    USBPORT_EndIdleNotification(&Fdo);
}

/* Somebody sets the clock while the root hub is idle */
static VOID TestClock(VOID)
{
    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    SystemTime -= 3600 * 1000 * MILLISECOND;
    Wait(600);
    RunTimer();
    HOST_CHECK_MSG(First.Callbacks == 1, "the clock was set back: %u callbacks after 600 ms", (unsigned)First.Callbacks);

    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    SystemTime += 3600 * 1000 * MILLISECOND;
    Wait(100);
    RunTimer();
    HOST_CHECK_MSG(!First.Callbacks, "the clock was set forward: %u callbacks after 100 ms", (unsigned)First.Callbacks);
    USBPORT_StopControllerTimer(Extension);
}

static VOID TestPower(VOID)
{
    static const DEVICE_POWER_STATE States[] = { PowerDeviceD0, PowerDeviceD2, PowerDeviceD3 };
    ULONG i, j;

    for (i = 0; i < 3; i++)
    {
        for (j = 0; j < 3; j++)
        {
            Start();
            HOST_CHECK(Ask(&First) == STATUS_PENDING);
            Extension->CommonExtension.DevicePowerState = States[i];
            RootHub.CommonExtension.DevicePowerState = States[j];
            Wait(1000);
            RunTimer();
            HOST_CHECK_MSG(First.Callbacks == (!i && !j), "controller in D%u, root hub in D%u: %u callbacks", States[i] - PowerDeviceD0,
                           States[j] - PowerDeviceD0, (unsigned)First.Callbacks);
            CheckPending("a power state");
            USBPORT_StopControllerTimer(Extension);
        }
    }

    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    Wait(1000);
    Extension->TimerFlags |= USBPORT_TMFLAG_HC_SUSPENDED;
    HOST_CHECK(RunTimer() == 0 && !First.Callbacks);
    Extension->TimerFlags &= ~USBPORT_TMFLAG_HC_SUSPENDED;
    USBPORT_StopControllerTimer(Extension);
}

static VOID TestNoCallback(VOID)
{
    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    First.Info.IdleCallback = NULL;
    Wait(1000);
    RunTimer();
    CheckPending("no callback");
    First.Stack[0].Parameters.DeviceIoControl.Type3InputBuffer = NULL;
    RunTimer();
    CheckPending("no callback information");
    HOST_CHECK(!First.Callbacks);
    USBPORT_StopControllerTimer(Extension);
}

static VOID CancelFirst(VOID)
{
    IoCancelIrp(&First.Irp);
    HOST_CHECK_MSG(!First.Completions, "the client frees its callback information while the callback runs");
}

static VOID AskAgain(VOID)
{
    HOST_CHECK(Ask(&Second) == STATUS_DEVICE_BUSY && Second.Completions == 1);
}

static VOID TestCancel(VOID)
{
    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    HOST_CHECK(IoCancelIrp(&First.Irp));
    CheckEnded("cancelled while it waits");

    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    CallbackHook = CancelFirst;
    Wait(1000);
    RunTimer();
    HOST_CHECK(First.Callbacks == 1);
    CallbackHook = NULL;
    CheckEnded("cancelled during the callback");

    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    CallbackHook = AskAgain;
    Wait(1000);
    RunTimer();
    CheckPending("a second request during the callback");
    USBPORT_StopControllerTimer(Extension);
}

/* The work is queued once until it has run */
static VOID TestWork(VOID)
{
    ULONG i;

    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    Wait(1000);
    for (i = 0; i < 3; i++)
    {
        HostExpireTimer(&Extension->TimerObject);
        HostRunDpc(&Extension->TimerDpc);
        HOST_CHECK(HostQueuedWorkItems() <= 1);
    }
    RunWork();
    HOST_CHECK(First.Callbacks >= 1 && !(Extension->TimerFlags & USBPORT_TMFLAG_IDLE_QUEUEITEM_ON));

    /* The request ends between the timer and the work */
    First.Callbacks = 0;
    HostExpireTimer(&Extension->TimerObject);
    HostRunDpc(&Extension->TimerDpc);
    USBPORT_EndIdleNotification(&Fdo);
    RunWork();
    CheckEnded("ended before the work");

    Start();
    HOST_CHECK(Ask(&First) == STATUS_PENDING);
    Wait(1000);
    HostPoolFailAfter = 0;
    HOST_CHECK(RunTimer() == 0 && !First.Callbacks && !(Extension->TimerFlags & USBPORT_TMFLAG_IDLE_QUEUEITEM_ON));
    HostPoolFailAfter = -1;
    RunTimer();
    HOST_CHECK(First.Callbacks == 1);
    CheckPending("the work after one without memory");
    USBPORT_StopControllerTimer(Extension);
}

int main(void)
{
    TestTime();
    TestClock();
    TestPower();
    TestNoCallback();
    TestCancel();
    TestWork();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
