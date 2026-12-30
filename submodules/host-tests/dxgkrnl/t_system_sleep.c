/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A graphics adapter powers down before the system sleeps and up again after it wakes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "adapter_power.h"

static NTSTATUS RequestStatus;
static ULONG Requests, FailedRequests;
static DEVICE_POWER_STATE RequestedState;
static PREQUEST_POWER_COMPLETE RequestDone;
static PVOID RequestContext;
static PIRP HeldIrp;
static BOOLEAN BusHolds, Accepted;

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    HOST_CHECK((DeviceObject == Fdo || DeviceObject == &Pdo) && MinorFunction == IRP_MN_SET_POWER && Irp == NULL);
    HOST_CHECK_MSG(LowerCalls == 1, "the adapter changes power before the bus driver has seen the system state");
    Requests++;
    RequestedState = PowerState.DeviceState;
    RequestDone = CompletionFunction;
    RequestContext = Context;
    Accepted = FailedRequests == 0 && NT_SUCCESS(RequestStatus);
    if (FailedRequests != 0)
    {
        FailedRequests--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    return RequestStatus;
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Interval->QuadPart < 0);
    CommitDelays++;
    return STATUS_SUCCESS;
}

/* One thread runs the test, so it may take a mutex again that it already owns */
NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    HOST_CHECK_MSG(Header->Type == MutantObject || Header->SignalState > 0, "a wait that nothing ends");
    if (Header->Type == MutantObject || Header->Type == EventSynchronizationObject)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

VOID VidSchKickEngines(PDXGKRNL_ADAPTER Target) { }

static NTSTATUS NTAPI HoldingBusDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (!BusHolds || IoGetCurrentIrpStackLocation(Irp)->MajorFunction != IRP_MJ_POWER)
        return BusDispatch(DeviceObject, Irp);
    LowerCalls++;
    HeldIrp = Irp;
    IoMarkIrpPending(Irp);
    return STATUS_PENDING;
}

static PIRP SendSystemPower(SYSTEM_POWER_STATE State)
{
    PIRP Irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    LowerCalls = KmdCalls = Invalidations = Completions = Requests = 0;
    RequestDone = NULL;
    HeldIrp = NULL;
    DxgkpMiniportPowerDispatch(Fdo, Irp);
    HOST_CHECK(LowerCalls == 1);
    return Irp;
}

/* Carries out the device power request that the adapter made, as the power manager does */
static VOID AnswerRequest(const char *Name, NTSTATUS Expected)
{
    IO_STATUS_BLOCK IoStatus = {0};
    POWER_STATE State;
    ULONG WasCompleted = Completions;

    HOST_CHECK_MSG(Requests == 1, "%s: %u device power requests", Name, (unsigned)Requests);
    if (Requests != 1)
        return;
    HOST_CHECK_MSG(WasCompleted == 0, "%s: the system request finished before the adapter changed power", Name);
    IoStatus.Status = SetPower(RequestedState);
    HOST_CHECK_MSG(IoStatus.Status == Expected, "%s: device request 0x%08x", Name, (unsigned)IoStatus.Status);
    Completions = 0;
    State.DeviceState = RequestedState;
    if (RequestDone != NULL)
        RequestDone(Fdo, IRP_MN_SET_POWER, State, RequestContext, &IoStatus);
}

static VOID CheckFinished(const char *Name, PIRP Irp, NTSTATUS Expected)
{
    HOST_CHECK_MSG(Completions == 1, "%s: the system request finished %u times", Name, (unsigned)Completions);
    HOST_CHECK_MSG(Irp->IoStatus.Status == Expected, "%s: finished with 0x%08x", Name, (unsigned)Irp->IoStatus.Status);
    HOST_CHECK_MSG(Adapter->RemoveRundownRef.Count == 0, "%s: the adapter cannot be removed any more", Name);
    free(Irp);
}

static VOID Restart(VOID)
{
    Start();
    BusDriver.MajorFunction[IRP_MJ_POWER] = HoldingBusDispatch;
    RequestStatus = STATUS_PENDING;
    BusHolds = FALSE;
    FailedRequests = FailedCommits = 0;
}

/* Runs the later tries, whose pauses double, and answers their requests; returns how many there were */
static ULONG RunRecovery(const char *Name, NTSTATUS Answer)
{
    IO_STATUS_BLOCK IoStatus = {0};
    POWER_STATE State;
    ULONG Tries = 0;

    while (HostTimerSet(&Adapter->RecoveryTimer))
    {
        Tries++;
        HOST_CHECK_MSG(Adapter->RecoveryTries >= 1 && Adapter->RecoveryTries <= 10 && Tries <= 20, "%s: try %u", Name, (unsigned)Tries);
        if (Tries > 20)
            break;
        KeCancelTimer(&Adapter->RecoveryTimer);
        Requests = 0;
        LowerCalls = 1;
        RequestDone = NULL;
        Adapter->RecoveryDpc.DeferredRoutine(&Adapter->RecoveryDpc, Adapter->RecoveryDpc.DeferredContext, NULL, NULL);
        HostRunWorkItems();
        HOST_CHECK(Requests <= 1 && !Adapter->Level3TransitionOwnerThread);
        if (Requests == 0 || !Accepted)
            continue;
        HOST_CHECK(RequestedState == PowerDeviceD0 && RequestDone != NULL && Adapter->RemoveRundownRef.Count != 0);
        LowerStatus = Answer;
        IoStatus.Status = SetPower(PowerDeviceD0);
        LowerStatus = STATUS_SUCCESS;
        State.DeviceState = PowerDeviceD0;
        RequestDone(Fdo, IRP_MN_SET_POWER, State, RequestContext, &IoStatus);
    }
    HOST_CHECK_MSG(!Adapter->RecoveryActive && Adapter->RemoveRundownRef.Count == 0, "%s: the recovery did not end", Name);
    return Tries;
}

static VOID SystemSleep(const char *Name)
{
    PIRP Irp = SendSystemPower(PowerSystemSleeping3);

    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(Closed() && Adapter->DevicePowerState == PowerDeviceD3, "%s: the adapter does not sleep", Name);
}

static VOID SystemWake(const char *Name)
{
    PIRP Irp = SendSystemPower(PowerSystemWorking);

    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
}

static VOID CheckAwake(const char *Name)
{
    HOST_CHECK_MSG(Open() && Adapter->DevicePowerState == PowerDeviceD0 && !Adapter->DisplayCommitFailed && !Adapter->DisplayRestorePending &&
                   !Adapter->KmtRequestsHeld && !HostTimerSet(&Adapter->RecoveryTimer), "%s: the adapter is not back", Name);
}

/* No memory for the device request of a wake: the system goes on, and the adapter follows later */
static VOID TestWakeRequest(ULONG Failures, NTSTATUS Answer)
{
    const char *Name = Answer == STATUS_SUCCESS ? "no memory for the wake" : "the bus driver cannot wake";
    ULONG Tries;
    PIRP Irp;

    Restart();
    SystemSleep(Name);
    FailedRequests = Failures;
    Irp = SendSystemPower(PowerSystemWorking);
    HOST_CHECK(Requests == 1);
    if (Failures == 0)
    {
        LowerStatus = Answer;
        AnswerRequest(Name, Answer);
        LowerStatus = STATUS_SUCCESS;
    }
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(!Adapter->KmtRequestsHeld, "%s: programs wait for ever", Name);
    Tries = RunRecovery(Name, Answer);
    if (Answer == STATUS_SUCCESS && Failures <= 10)
    {
        HOST_CHECK_MSG(Tries == Failures, "%s: %u tries for %u failures", Name, (unsigned)Tries, (unsigned)Failures);
        CheckAwake(Name);
        return;
    }
    HOST_CHECK_MSG(Tries == 10 && Adapter->DevicePowerState == PowerDeviceD3 && Closed() && !PnpFailed(), "%s: ended after %u tries", Name, (unsigned)Tries);
    FailedRequests = 0;
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    SystemWake(Name);
    CheckAwake(Name);
}

static NTSTATUS APIENTRY ResetMiniport(const HANDLE Context) { return STATUS_SUCCESS; }

/* The adapter could not be prepared for the sleep and lost its power all the same */
static VOID TestUnpreparedSleep(SYSTEM_POWER_STATE State, ULONG WakeFailures, BOOLEAN CanReset)
{
    static const char Name[] = "no memory for the sleep";
    ULONG Tries;
    PIRP Irp;

    Restart();
    FailedRequests = 1;
    Irp = SendSystemPower(State);
    HOST_CHECK_MSG(Requests == 1, "%s: %u requests", Name, (unsigned)Requests);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK(Adapter->SystemPowerState == State && !Adapter->KmtRequestsHeld && !HostTimerSet(&Adapter->RecoveryTimer));
    HOST_CHECK(!Adapter->TdrResetRequested);
    /* The reset stays requested instead of running on the miniport of this test */
    Miniport.InitData.s.DxgkDdiResetFromTimeout = Miniport.InitData.s.DxgkDdiRestartFromTimeout = CanReset ? ResetMiniport : NULL;
    InterlockedExchange(&Adapter->TdrTimerActive, CanReset);
    InterlockedExchange(&Adapter->TdrWorkQueued, 1);
    memset(Steps, 0, sizeof(Steps));
    FailedRequests = WakeFailures;
    Irp = SendSystemPower(PowerSystemWorking);
    if (WakeFailures == 0)
        AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    Tries = RunRecovery(Name, STATUS_SUCCESS);
    if (!CanReset)
    {
        /* Its driver has no reset, so at least the mode is set and drawn again */
        HOST_CHECK_MSG(Tries == min(WakeFailures, 10) + (WakeFailures <= 10), "%s: %u tries after %u failures", Name, (unsigned)Tries, (unsigned)WakeFailures);
        HOST_CHECK_MSG(!strcmp(Steps, WakeFailures <= 10 ? "crw" : ""), "%s: %s after %u failures", Name, Steps, (unsigned)WakeFailures);
    }
    else
    {
        HOST_CHECK(Tries == min(WakeFailures, 10));
    }
    HOST_CHECK_MSG(Adapter->TdrResetRequested == (CanReset && WakeFailures <= 10), "%s: reset %d after %u failures", Name, (int)Adapter->TdrResetRequested,
                   (unsigned)WakeFailures);
    FailedRequests = 0;
    Adapter->TdrResetRequested = Adapter->TdrWorkQueued = 0;

    /* A wake after a proper sleep needs no reset */
    SystemSleep(Name);
    SystemWake(Name);
    CheckAwake(Name);
    HOST_CHECK_MSG(!Adapter->TdrResetRequested, "%s: a second reset", Name);
}

/* The mode still cannot be set after the first tries of the wake */
static VOID TestDarkDisplay(NTSTATUS Failure, ULONG Failures)
{
    static const char Name[] = "a dark display";
    ULONG First = Failure == STATUS_NO_MEMORY ? 11 : 1, Tries;

    Restart();
    SystemSleep(Name);
    CommitStatus = Failure;
    FailedCommits = Failures;
    SystemWake(Name);
    HOST_CHECK(Open() && !Adapter->KmtRequestsHeld);
    memset(Steps, 0, sizeof(Steps));
    Tries = RunRecovery(Name, STATUS_SUCCESS);
    if (Failures < First + 10)
    {
        HOST_CHECK_MSG(Tries == (Failures < First ? 0 : Failures - First + 1), "%s: %u tries for %u failures", Name, (unsigned)Tries, (unsigned)Failures);
        HOST_CHECK_MSG(Tries == 0 || !strcmp(Steps + Tries, "rw"), "%s: %s", Name, Steps);
        CheckAwake(Name);
        return;
    }
    HOST_CHECK_MSG(Tries == 10 && Adapter->DisplayRestorePending && !strcmp(Steps, "cccccccccc"), "%s: ended after %u tries, %s", Name, (unsigned)Tries, Steps);
    FailedCommits = 0;
    SystemSleep(Name);
    SystemWake(Name);
    CheckAwake(Name);
}

/* The driver refuses to power the adapter down, and the system sleeps all the same */
static VOID TestRefusedSleep(NTSTATUS Refusal, BOOLEAN CanReset)
{
    static const char Name[] = "the driver refuses to power down";
    PIRP Irp;

    Restart();
    KmdStatus = Refusal;
    Irp = SendSystemPower(PowerSystemSleeping3);
    ExpectedLowerCalls = 0;
    AnswerRequest(Name, Refusal);
    ExpectedLowerCalls = 1;
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(Open() && !PnpFailed() && Adapter->DevicePowerState == PowerDeviceD0, "%s: the adapter is given up", Name);
    HOST_CHECK_MSG(!strcmp(Steps, "qhbhe3aptmlmgcrw") && !RenderingHeld, "%s: %s", Name, Steps);
    KmdStatus = STATUS_SUCCESS;
    if (PnpFailed())
        return;

    Miniport.InitData.s.DxgkDdiResetFromTimeout = Miniport.InitData.s.DxgkDdiRestartFromTimeout = CanReset ? ResetMiniport : NULL;
    InterlockedExchange(&Adapter->TdrTimerActive, CanReset);
    InterlockedExchange(&Adapter->TdrWorkQueued, 1);
    SystemWake(Name);
    RunRecovery(Name, STATUS_SUCCESS);
    HOST_CHECK_MSG(Adapter->TdrResetRequested == CanReset, "%s: reset %d after the wake", Name, (int)Adapter->TdrResetRequested);
    HOST_CHECK_MSG(Open() && !PnpFailed() && !Adapter->KmtRequestsHeld && !RenderingHeld, "%s: the adapter is not back", Name);
    Adapter->TdrResetRequested = Adapter->TdrWorkQueued = 0;
}

/* The hardware does not finish in time, so nothing is copied that it may still change */
static VOID TestBusyHardware(VOID)
{
    static const char Name[] = "busy hardware";

    Restart();
    HoldStatus = STATUS_IO_TIMEOUT;
    SystemSleep(Name);
    HOST_CHECK_MSG(strchr(Steps, 'b') == NULL && RenderingHeld, "%s: powered down as %s", Name, Steps);
    HoldStatus = STATUS_SUCCESS;
    SystemWake(Name);
    CheckAwake(Name);
    HOST_CHECK_MSG(!RenderingHeld, "%s: rendering is held for ever", Name);
}

/* The next sleep, a stop and another mode end the later tries */
static VOID TestRecoveryEnds(VOID)
{
    Restart();
    SystemSleep("the next sleep");
    CommitStatus = STATUS_NO_MEMORY;
    FailedCommits = ~0u;
    SystemWake("the next sleep");
    HOST_CHECK(HostTimerSet(&Adapter->RecoveryTimer));
    SystemSleep("the next sleep");
    HOST_CHECK_MSG(!HostTimerSet(&Adapter->RecoveryTimer) && !Adapter->RecoveryActive && !Adapter->RecoveryStops, "the tries go on in the sleep");
    SystemWake("the next sleep");
    HOST_CHECK_MSG(HostTimerSet(&Adapter->RecoveryTimer) && Adapter->RecoveryTries == 1, "a new wake does not start over");
    if (!Adapter->RecoveryActive)
        return;

    /* The sleep comes while the worker is about to run */
    KeCancelTimer(&Adapter->RecoveryTimer);
    Adapter->SystemPowerState = PowerSystemSleeping3;
    memset(Steps, 0, sizeof(Steps));
    Adapter->RecoveryDpc.DeferredRoutine(&Adapter->RecoveryDpc, Adapter, NULL, NULL);
    HostRunWorkItems();
    HOST_CHECK_MSG(!Steps[0] && !Adapter->RecoveryActive && !HostTimerSet(&Adapter->RecoveryTimer), "a try in the sleep: %s", Steps);
    Adapter->SystemPowerState = PowerSystemWorking;

    DxgkpScheduleRecovery(Adapter, TRUE);
    HOST_CHECK(HostTimerSet(&Adapter->RecoveryTimer));
    InterlockedExchange(&Adapter->RundownStarted, 1);
    DxgkpStopTdrWatchdog(Adapter);
    HOST_CHECK(!HostTimerSet(&Adapter->RecoveryTimer) && !Adapter->RecoveryActive);
    DxgkpScheduleRecovery(Adapter, TRUE);
    HOST_CHECK_MSG(!HostTimerSet(&Adapter->RecoveryTimer), "a stopped adapter tries again");
    InterlockedExchange(&Adapter->RundownStarted, 0);

    /* Another mode was set meanwhile, so only the picture is missing */
    DxgkpScheduleRecovery(Adapter, TRUE);
    Adapter->DisplayCommitFailed = FALSE;
    memset(Steps, 0, sizeof(Steps));
    HOST_CHECK(RunRecovery("another mode", STATUS_SUCCESS) == 1);
    HOST_CHECK_MSG(!strcmp(Steps, "rw"), "another mode: %s", Steps);
    FailedCommits = 0;
}

static VOID TestSleep(const char *Name, SYSTEM_POWER_STATE State, BOOLEAN Late)
{
    PIRP Irp;

    Restart();
    BusHolds = Late;
    Irp = SendSystemPower(State);
    if (Late)
    {
        HOST_CHECK_MSG(Requests == 0 && Completions == 0, "%s: the bus driver was not waited for", Name);
        BusHolds = FALSE;
        HeldIrp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(HeldIrp, IO_NO_INCREMENT);
    }
    HOST_CHECK_MSG(Requests == 1 && RequestedState == PowerDeviceD3, "%s: asked %u times, for D%d", Name, (unsigned)Requests,
                   RequestedState - PowerDeviceD0);
    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(Closed() && Adapter->DevicePowerState == PowerDeviceD3 && KmdCalls == 1, "%s: the adapter sleeps in D%d after %u miniport calls",
                   Name, Adapter->DevicePowerState - PowerDeviceD0, (unsigned)KmdCalls);
    HOST_CHECK(Adapter->SystemPowerState == State);
    HOST_CHECK_MSG(!strcmp(Steps, "qhbhe3"), "%s: powered down as %s", Name, Steps);

    Irp = SendSystemPower(PowerSystemWorking);
    HOST_CHECK_MSG(Requests == 1 && RequestedState == PowerDeviceD0, "%s, wake: asked %u times, for D%d", Name, (unsigned)Requests,
                   RequestedState - PowerDeviceD0);
    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(Open() && Adapter->DevicePowerState == PowerDeviceD0 && KmdCalls == 1, "%s, wake: D%d after %u miniport calls", Name,
                   Adapter->DevicePowerState - PowerDeviceD0, (unsigned)KmdCalls);
    HOST_CHECK(Adapter->SystemPowerState == PowerSystemWorking && !PnpFailed());
    HOST_CHECK_MSG(!Adapter->KmtRequestsHeld, "%s, wake: programs still wait", Name);
    HOST_CHECK_MSG(!strcmp(Steps, "i0aptmslmgcrw"), "%s, wake: powered up as %s", Name, Steps);
}

/* The mode is tried again while there is no memory for it, and the picture is drawn only once it is set */
static VOID TestWakeMode(const char *Name, NTSTATUS Failure, ULONG Failures, const char *Expected, ULONG Delays)
{
    PIRP Irp;

    Restart();
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    CommitStatus = Failure;
    FailedCommits = Failures;
    CommitDelays = 0;
    Irp = SendSystemPower(PowerSystemWorking);
    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(!strcmp(Steps, Expected), "%s: powered up as %s", Name, Steps);
    HOST_CHECK_MSG(CommitDelays == Delays, "%s: waited %u times", Name, (unsigned)CommitDelays);
    HOST_CHECK(Open() && !Adapter->KmtRequestsHeld);
    FailedCommits = 0;
}

int main(void)
{
    ULONG Failures;
    PIRP Irp;

    PsInitialSystemProcess = PsGetCurrentProcess();
    TestSleep("S1", PowerSystemSleeping1, FALSE);
    TestSleep("S3", PowerSystemSleeping3, FALSE);
    TestSleep("S3, late bus driver", PowerSystemSleeping3, TRUE);
    TestSleep("S4", PowerSystemHibernate, FALSE);

    TestWakeMode("no memory once", STATUS_INSUFFICIENT_RESOURCES, 1, "i0aptmslmgccrw", 1);
    TestWakeMode("the driver has no memory", STATUS_NO_MEMORY, 10, "i0aptmslmgcccccccccccrw", 10);
    TestWakeMode("no memory at all", STATUS_NO_MEMORY, ~0u, "i0aptmslmgccccccccccc", 10);
    TestWakeMode("the driver refuses the mode", STATUS_UNSUCCESSFUL, 1, "i0aptmslmgc", 0);

    TestRefusedSleep(STATUS_NOT_SUPPORTED, FALSE);
    TestRefusedSleep(STATUS_NOT_SUPPORTED, TRUE);
    TestRefusedSleep(STATUS_UNSUCCESSFUL, FALSE);
    TestRefusedSleep(STATUS_UNSUCCESSFUL, TRUE);

    Restart();
    Adapter->NumberOfVideoPresentSources = 0;
    HOST_CHECK(NT_SUCCESS(SetPower(PowerDeviceD3)) && NT_SUCCESS(SetPower(PowerDeviceD0)) && Open());
    HOST_CHECK_MSG(!strcmp(Steps, "i0aptmslm"), "a render-only adapter has no mode to set: %s", Steps);

    Restart();
    LowerStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_UNSUCCESSFUL && Open());
    HOST_CHECK_MSG(!strcmp(Steps, "he3i0aptmlmcrw"), "the bus driver keeps D0: %s", Steps);

    Restart();
    LowerStatus = STATUS_UNSUCCESSFUL;
    Irp = SendSystemPower(PowerSystemSleeping3);
    HOST_CHECK_MSG(Requests == 0, "the bus driver refused and the adapter was powered down");
    CheckFinished("the bus driver refuses", Irp, STATUS_UNSUCCESSFUL);
    HOST_CHECK(Open());

    for (Failures = 0; Failures <= 12; ++Failures)
    {
        TestWakeRequest(Failures, STATUS_SUCCESS);
        TestWakeRequest(Failures, STATUS_UNSUCCESSFUL);
        TestUnpreparedSleep(PowerSystemSleeping3, Failures, TRUE);
        TestUnpreparedSleep(PowerSystemSleeping3, Failures, FALSE);
        TestUnpreparedSleep(PowerSystemHibernate, Failures, TRUE);
    }
    for (Failures = 0; Failures <= 23; ++Failures)
    {
        TestDarkDisplay(STATUS_NO_MEMORY, Failures);
        TestDarkDisplay(STATUS_UNSUCCESSFUL, Failures);
    }
    TestRecoveryEnds();
    TestBusyHardware();

    Restart();
    Adapter->State = DxgkAdapterStateStopped;
    Irp = SendSystemPower(PowerSystemSleeping3);
    HOST_CHECK(Requests == 0);
    CheckFinished("a stopped adapter", Irp, STATUS_SUCCESS);

    Restart();
    RunningRequests = 5;
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest("requests still running", STATUS_SUCCESS);
    CheckFinished("requests still running", Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(RunningRequests == 0, "went on with %u running requests", (unsigned)RunningRequests);

    Restart();
    RunningRequests = ~0u;
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest("a request that never ends", STATUS_SUCCESS);
    CheckFinished("a request that never ends", Irp, STATUS_SUCCESS);
    HOST_CHECK(Closed() && !strcmp(Steps, "qhbhe3"));
    RunningRequests = 0;

    Restart();
    BusHolds = FALSE;
    Irp = SendSystemPower(PowerSystemSleeping3);
    LowerStatus = STATUS_UNSUCCESSFUL;
    AnswerRequest("the bus driver keeps D0", STATUS_UNSUCCESSFUL);
    CheckFinished("the bus driver keeps D0", Irp, Irp->IoStatus.Status);
    HOST_CHECK_MSG(Open() && !Adapter->KmtRequestsHeld && !strcmp(Steps, "qhbhe3i0aptmlmgcrw"), "a refused sleep: %s", Steps);

    Restart();
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest("a failed wake", STATUS_SUCCESS);
    CheckFinished("a failed wake", Irp, STATUS_SUCCESS);
    HOST_CHECK(Adapter->KmtRequestsHeld);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    Irp = SendSystemPower(PowerSystemWorking);
    HOST_CHECK_MSG(!Adapter->KmtRequestsHeld, "the adapter did not return and programs wait for ever");
    CheckFinished("a failed wake", Irp, STATUS_SUCCESS);
    return HOST_CHECK_DONE();
}
