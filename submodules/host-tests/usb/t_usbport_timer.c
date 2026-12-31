/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The timer of a USB controller: what it does in every power state, which transfers it ends, and its stop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define PERIOD 500
#define TIME_LIMIT 5000
#define NOW 0x100000000ULL

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_ENDPOINT Endpoint;
static USBPORT_ROOT_HUB_CALLBACK_DATA CallbackData;
static IRP BadRequest;
static ULONG BadRequests, Completions, LockedCompletions;

static VOID NTAPI HubCallback(PVOID Context)
{
}

static VOID NTAPI CountCheck(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("CheckController");
    Record("check ");
}

static VOID NTAPI CountPoll(PVOID MiniPortExtension)
{
    CHECK_EXTENSION();
    CHECK_LOCKED("PollController");
    Record("poll ");
}

static VOID SignalEvent(PRKEVENT Event)
{
    __atomic_store_n(&Event->Header.SignalState, 1, __ATOMIC_SEQ_CST);
}

static PIRP TakeBadRequest(PIO_CSQ Csq)
{
    if (Csq != &Extension->BadRequestIoCsq || !BadRequests)
        return NULL;
    BadRequests--;
    return &BadRequest;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    HOST_CHECK(Irp == &BadRequest && Irp->IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    Completions++;
    LockedCompletions += HeldCount != 0;
}

static VOID Start(VOID)
{
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    Interface.Packet.CheckController = CountCheck;
    Interface.Packet.PollController = CountPoll;
    Extension->IdleLockCounter = -1;
    Extension->CommonExtension.SelfDevice = &Fdo;
    EventHook = SignalEvent;
    HostSetInterruptTime(NOW);
    USBPORT_StartTimer(&Fdo, PERIOD);
}

static VOID Expire(VOID)
{
    HostExpireTimer(&Extension->TimerObject);
    HostRunDpc(&Extension->TimerDpc);
}

static VOID TestStart(VOID)
{
    LONGLONG DueTime;

    Start();
    DueTime = -(LONGLONG)Extension->TimerObject.DueTime.QuadPart;
    HOST_CHECK(HostTimerSet(&Extension->TimerObject) && Extension->TimerObject.Dpc == &Extension->TimerDpc);
    HOST_CHECK_MSG(DueTime >= PERIOD * 10000 && DueTime <= (PERIOD + 20) * 10000, "the timer is set to %lld ms", (long long)DueTime / 10000);
    HOST_CHECK(!Extension->TimerObject.Period);
    Expire();
    CHECK_CALLS("check ", "a running controller");
    HOST_CHECK_MSG(HostTimerSet(&Extension->TimerObject), "the timer runs once only");
    HOST_CHECK(DueTime == -(LONGLONG)Extension->TimerObject.DueTime.QuadPart);

    USBPORT_StopControllerTimer(Extension);
    HOST_CHECK(!HostTimerSet(&Extension->TimerObject) && !(Extension->TimerFlags & USBPORT_TMFLAG_TIMER_QUEUED));
    USBPORT_StopControllerTimer(Extension);

    /* The timer expired, but the DPC did not get to run */
    USBPORT_StartTimer(&Fdo, PERIOD);
    HostExpireTimer(&Extension->TimerObject);
    USBPORT_StopControllerTimer(Extension);
    if (Extension->TimerDpc.DpcData)
        HostRunDpc(&Extension->TimerDpc);
    CHECK_CALLS("", "a stopped timer");
    HOST_CHECK(!HostTimerSet(&Extension->TimerObject));

    /* A start that failed early never set it */
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    USBPORT_StopControllerTimer(Extension);
}

static VOID Discard(VOID)
{
    if (Endpoint)
        USBPORT_FreeCommonBuffer(&Fdo, Endpoint->HeaderBuffer);
    Endpoint = NULL;
}

/* The endpoint waits for a frame that is over, and one request to it has run out of time */
static PUSBPORT_TRANSFER Prepare(VOID)
{
    PUSBPORT_TRANSFER Transfer;

    Discard();
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_CONTROL, 0, 64, 0);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    Transfer = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Transfer) + sizeof(USBPORT_MINIPORT_TRANSFER_HEADER) + MINIPORT_TRANSFER_SIZE,
                                           USB_PORT_TAG, __FILE__, __LINE__);
    memset(Transfer, 0, sizeof(*Transfer));
    Transfer->PortTransferLength = sizeof(*Transfer);
    USBPORT_InitializeMiniportTransfer(Transfer);
    Transfer->Endpoint = Endpoint;
    Transfer->FdoDevice = &Fdo;
    Transfer->ParentTransfer = Transfer;
    InitializeListHead(&Transfer->SplitTransfersList);
    Transfer->TimeOut = TIME_LIMIT;
    Transfer->Time.QuadPart = NOW;
    return Transfer;
}

/* Every power state: what is asked of the miniport and what else is done */
static VOID TestPowerStates(VOID)
{
    static const ULONG TimerBits[] = { USBPORT_TMFLAG_HC_SUSPENDED, USBPORT_TMFLAG_HC_RESUME, USBPORT_TMFLAG_RH_SUSPENDED, USBPORT_TMFLAG_WAKE };
    static const ULONG Bits[] = { USBPORT_FLAG_RH_STOPPED, USBPORT_FLAG_HC_SUSPEND, USBPORT_FLAG_HC_WAKE_SUPPORT, USBPORT_FLAG_HC_POLLING };
    char Expected[64], Name[64];
    PUSBPORT_TRANSFER Transfer;
    ULONG State, i;

    for (State = 0; State < 0x100; State++)
    {
        BOOLEAN IsStopped, IsSuspended;
        ULONG Flags = USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_RH_INIT_CALLBACK, TimerFlags = USBPORT_TMFLAG_TIMER_QUEUED;

        Start();
        Transfer = Prepare();
        InsertTailList(&Endpoint->TransferList, &Transfer->TransferLink);
        InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_SUBMITED);
        SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
        Frame += 2;
        Extension->RootHubCallbackData = &CallbackData;
        CallbackData.Callback = HubCallback;
        BadRequests = 2;
        Completions = LockedCompletions = 0;
        CsqHook = TakeBadRequest;
        for (i = 0; i < 4; i++)
        {
            Flags |= State & (1 << i) ? Bits[i] : 0;
            TimerFlags |= State & (0x10 << i) ? TimerBits[i] : 0;
        }
        Flags &= ~USBPORT_FLAG_RH_INIT_CALLBACK;
        Extension->Flags = Flags;
        Extension->TimerFlags = TimerFlags;
        IsStopped = (Flags & USBPORT_FLAG_RH_STOPPED) != 0;
        IsSuspended = (TimerFlags & USBPORT_TMFLAG_HC_SUSPENDED) != 0;
        Calls[0] = 0;
        Signals = 0;

        Expected[0] = 0;
        if (!IsStopped)
        {
            if ((Flags & USBPORT_FLAG_HC_SUSPEND) && (Flags & USBPORT_FLAG_HC_WAKE_SUPPORT) && !(TimerFlags & USBPORT_TMFLAG_HC_RESUME))
                strcat(Expected, "poll ");
            if (!IsSuspended && !(Flags & USBPORT_FLAG_HC_SUSPEND))
                strcat(Expected, "check ");
            if (!IsSuspended && (Flags & USBPORT_FLAG_HC_POLLING))
                strcat(Expected, "poll ");
        }
        snprintf(Name, sizeof(Name), "flags %x, timer flags %x", (unsigned)Flags, (unsigned)TimerFlags);

        Expire();

        CHECK_CALLS(Expected, Name);
        HOST_CHECK_MSG(HostTimerSet(&Extension->TimerObject), "%s: the timer does not go on", Name);
        HOST_CHECK_MSG(Completions == (IsStopped ? 0 : 2), "%s: %u refused requests were completed", Name, (unsigned)Completions);
        HOST_CHECK_MSG(!LockedCompletions, "%s: a request is completed with a spin lock held", Name);
        HOST_CHECK_MSG(((Extension->Flags & USBPORT_FLAG_RH_INIT_CALLBACK) != 0) != IsStopped, "%s: the start of the root hub", Name);
        HOST_CHECK_MSG((Endpoint->StateLast == USBPORT_ENDPOINT_PAUSED) == (!IsStopped && !IsSuspended), "%s: the state change of the endpoint", Name);
        HOST_CHECK_MSG(!(Transfer->Flags & TRANSFER_FLAG_TIMED_OUT) == (IsStopped || IsSuspended), "%s: the transfer without time", Name);
        HOST_CHECK(!Endpoint->TimeoutPin && Endpoint->LockCounter == -1);
        USBPORT_StopControllerTimer(Extension);
    }
}

typedef enum _OUTCOME
{
    LeftAlone, Ended, MarkedForVisit
} OUTCOME;

static KEVENT Done;
static ULONG DoneEvents;

static VOID CountDone(PRKEVENT Event)
{
    if (Event == &Done)
        DoneEvents++;
    SignalEvent(Event);
}

static VOID TestTransfer(ULONG Flags, BOOLEAN HasIrp, BOOLEAN IsPending, ULONG TimeOut, LONGLONG Deadline)
{
    static IRP Irp;
    static URB Urb;
    PUSBPORT_TRANSFER Transfer = Prepare();
    PLIST_ENTRY List = IsPending ? &Endpoint->PendingTransferList : &Endpoint->TransferList;
    OUTCOME Expected = LeftAlone;
    char Name[100];

    memset(&Urb, 0, sizeof(Urb));
    Transfer->Flags = Flags;
    Transfer->Irp = HasIrp ? &Irp : NULL;
    Transfer->Urb = &Urb;
    Transfer->Event = &Done;
    Urb.UrbControlTransfer.hca.Reserved8[0] = Transfer;
    Transfer->TimeOut = TimeOut;
    Transfer->Time.QuadPart = Deadline;
    InsertTailList(List, &Transfer->TransferLink);
    DoneEvents = 0;
    Signals = 0;
    EventHook = CountDone;
    snprintf(Name, sizeof(Name), "a transfer with the flags %x, %s IRP, on the %s list, limit %u ms, %lld from now", (unsigned)Flags,
             HasIrp ? "an" : "no", IsPending ? "pending" : "active", (unsigned)TimeOut, (long long)(Deadline - (LONGLONG)NOW));

    if (TimeOut && Deadline && Deadline <= (LONGLONG)NOW && !(Flags & (TRANSFER_FLAG_COMPLETED | TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_CANCELED)))
        Expected = HasIrp || (Flags & (TRANSFER_FLAG_SUBMITED | TRANSFER_FLAG_PARENT)) ? MarkedForVisit : Ended;

    Expire();

    HOST_CHECK(!Endpoint->TimeoutPin && !HeldCount);
    if (Expected == Ended)
    {
        HOST_CHECK_MSG(DoneEvents == 1 && Urb.UrbHeader.Status == USBD_STATUS_TIMEOUT, "%s: ended %u times, status %x", Name,
                       (unsigned)DoneEvents, (unsigned)Urb.UrbHeader.Status);
        HOST_CHECK_MSG(IsListEmpty(List) && IsListEmpty(&Endpoint->CancelList), "%s: is still listed", Name);
    }
    else
    {
        ULONG Added = Expected == MarkedForVisit ? TRANSFER_FLAG_TIMED_OUT | TRANSFER_FLAG_ABORTED : 0;

        HOST_CHECK_MSG(!DoneEvents && List->Flink == &Transfer->TransferLink && List->Blink == &Transfer->TransferLink, "%s: is gone", Name);
        HOST_CHECK_MSG(Transfer->Flags == (Flags | Added), "%s: has the flags %x", Name, (unsigned)Transfer->Flags);
        HOST_CHECK_MSG(!Endpoint->WorkerLink.Flink == !Added && Signals == !!Added, "%s: is visited", Name);
        RemoveEntryList(&Transfer->TransferLink);
        USBPORT_FreePoolWithTagDbg(Transfer, USB_PORT_TAG, __FILE__, __LINE__);
    }
}

static VOID TestTimeouts(VOID)
{
    static const ULONG Bits[] = { TRANSFER_FLAG_SUBMITED, TRANSFER_FLAG_PARENT, TRANSFER_FLAG_COMPLETED, TRANSFER_FLAG_ABORTED, TRANSFER_FLAG_CANCELED };
    static const LONGLONG Deadlines[] = { 0, NOW - 1, NOW, NOW + 1 };
    ULONG Set, Flags, i, j;

    for (Set = 0; Set < 0x80; Set++)
    {
        for (i = Flags = 0; i < 5; i++)
            Flags |= Set & (1 << i) ? Bits[i] : 0;
        for (j = 0; j < 8; j++)
        {
            Start();
            TestTransfer(Flags, (Set & 0x20) != 0, (Set & 0x40) != 0, j & 4 ? TIME_LIMIT : 0, Deadlines[j & 3]);
            USBPORT_StopControllerTimer(Extension);
        }
    }
}

/* The DPC stops at one of its steps until the other processor has come as far as it is told, or waits for the DPC */
static ULONG StopPlace, StepsToWait;
static volatile ULONG DpcSteps, StopSteps;
static volatile BOOLEAN IsDpcRunning, IsStopCalled;
static _Thread_local BOOLEAN IsDpc;

static VOID Step(PKSPIN_LOCK Lock)
{
    ULONG Spins = 0;

    if (!IsDpc)
    {
        if (IsStopCalled)
            __atomic_add_fetch(&StopSteps, 1, __ATOMIC_SEQ_CST);
        return;
    }
    if (DpcSteps++ != StopPlace)
        return;
    __atomic_store_n(&IsStopCalled, TRUE, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&StopSteps, __ATOMIC_SEQ_CST) < StepsToWait && ++Spins < 3000)
        sched_yield();
}

static void *RunDpc(void *Unused)
{
    IsDpc = TRUE;
    HostRunDpc(&Extension->TimerDpc);
    __atomic_store_n(&IsDpcRunning, FALSE, __ATOMIC_SEQ_CST);
    __atomic_store_n(&IsStopCalled, TRUE, __ATOMIC_SEQ_CST);
    return NULL;
}

VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    Step(NULL);
    while (__atomic_load_n(&IsDpcRunning, __ATOMIC_SEQ_CST))
        sched_yield();
    HOST_CHECK_MSG((Extension->TimerFlags & USBPORT_TMFLAG_TIMER_QUEUED) || !HostTimerSet(&Extension->TimerObject),
                   "the timer can expire once more after the last DPC was waited for");
}

BOOLEAN NTAPI KeCancelTimer(PKTIMER Timer)
{
    BOOLEAN IsSet = Timer->Header.Inserted != 0;

    HOST_CHECK_MSG(Timer->Header.Type, "a timer that was never initialized is cancelled");
    Timer->Header.Inserted = 0;
    return IsSet;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    Step(NULL);
    while (!__atomic_load_n(&((PRKEVENT)Object)->Header.SignalState, __ATOMIC_SEQ_CST))
        sched_yield();
    return STATUS_SUCCESS;
}

/* The DPC of a new timer is at its step StopPlace when this returns */
static PUSBPORT_TRANSFER StartDpc(pthread_t *Thread)
{
    PUSBPORT_TRANSFER Transfer;

    Start();
    Transfer = Prepare();
    Transfer->Flags = TRANSFER_FLAG_SUBMITED;
    InsertTailList(&Endpoint->TransferList, &Transfer->TransferLink);
    Extension->Flags |= USBPORT_FLAG_HC_POLLING;
    Calls[0] = 0;
    AcquireHook = ReleaseHook = Step;
    DpcSteps = StopSteps = 0;
    IsStopCalled = FALSE;
    IsDpcRunning = TRUE;
    HostExpireTimer(&Extension->TimerObject);
    if (pthread_create(Thread, NULL, RunDpc, NULL))
        HostFail("no thread");
    while (!__atomic_load_n(&IsStopCalled, __ATOMIC_SEQ_CST))
        sched_yield();
    return Transfer;
}

static VOID TestStopRace(VOID)
{
    PUSBPORT_TRANSFER Transfer;
    ULONG Rounds = 0;
    pthread_t Thread;

    for (StopPlace = 0, DpcSteps = 1; StopPlace < DpcSteps; StopPlace++)
    {
        for (StepsToWait = 0; StepsToWait < 5; StepsToWait++, Rounds++)
        {
            Transfer = StartDpc(&Thread);

            USBPORT_StopControllerTimer(Extension);

            HOST_CHECK_MSG(!IsDpcRunning, "stop at step %u: the DPC is not through", (unsigned)StopPlace);
            HOST_CHECK_MSG(!HostTimerSet(&Extension->TimerObject), "stop at step %u.%u: the timer is set again", (unsigned)StopPlace, (unsigned)StepsToWait);
            pthread_join(Thread, NULL);
            HOST_CHECK(!HostTimerSet(&Extension->TimerObject) && !Extension->TimerDpc.DpcData && !Endpoint->TimeoutPin);
            HOST_CHECK(Transfer->Flags & TRANSFER_FLAG_TIMED_OUT || StopPlace == 0);
            AcquireHook = ReleaseHook = NULL;
        }
    }
    HOST_CHECK_MSG(Rounds >= 50, "only %u rounds", (unsigned)Rounds);
}

/* The caller switches the controller off next */
static VOID TestSuspendRace(VOID)
{
    char Before[64];
    pthread_t Thread;

    for (StopPlace = 0, DpcSteps = 1; StopPlace < DpcSteps; StopPlace++)
    {
        for (StepsToWait = 0; StepsToWait < 5; StepsToWait++)
        {
            StartDpc(&Thread);

            USBPORT_SuspendTimer(Extension, USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_HC_RESUME);

            strcpy(Before, Calls);
            pthread_join(Thread, NULL);
            CHECK_CALLS(Before, "a controller that is being switched off");
            HOST_CHECK(HostTimerSet(&Extension->TimerObject));
            Expire();
            CHECK_CALLS("", "a controller that is switched off");
            AcquireHook = ReleaseHook = NULL;
            USBPORT_StopControllerTimer(Extension);
        }
    }
}

int main(void)
{
    TestStart();
    TestPowerStates();
    TestTimeouts();
    TestStopRace();
    TestSuspendRace();
    Discard();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
