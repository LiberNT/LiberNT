/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A graphics adapter powers down before the system sleeps and up again after it wakes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "adapter_power.h"

static NTSTATUS RequestStatus;
static ULONG Requests;
static DEVICE_POWER_STATE RequestedState;
static PREQUEST_POWER_COMPLETE RequestDone;
static PVOID RequestContext;
static PIRP HeldIrp;
static BOOLEAN BusHolds;

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    HOST_CHECK((DeviceObject == Fdo || DeviceObject == &Pdo) && MinorFunction == IRP_MN_SET_POWER && Irp == NULL);
    HOST_CHECK_MSG(LowerCalls == 1, "the adapter changes power before the bus driver has seen the system state");
    Requests++;
    RequestedState = PowerState.DeviceState;
    RequestDone = CompletionFunction;
    RequestContext = Context;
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
    HOST_CHECK_MSG(!strcmp(Steps, "0aptimslmgcrw"), "%s, wake: powered up as %s", Name, Steps);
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
    PIRP Irp;

    PsInitialSystemProcess = PsGetCurrentProcess();
    TestSleep("S1", PowerSystemSleeping1, FALSE);
    TestSleep("S3", PowerSystemSleeping3, FALSE);
    TestSleep("S3, late bus driver", PowerSystemSleeping3, TRUE);
    TestSleep("S4", PowerSystemHibernate, FALSE);

    TestWakeMode("no memory once", STATUS_INSUFFICIENT_RESOURCES, 1, "0aptimslmgccrw", 1);
    TestWakeMode("the driver has no memory", STATUS_NO_MEMORY, 10, "0aptimslmgcccccccccccrw", 10);
    TestWakeMode("no memory at all", STATUS_NO_MEMORY, ~0u, "0aptimslmgccccccccccc", 10);
    TestWakeMode("the driver refuses the mode", STATUS_UNSUCCESSFUL, 1, "0aptimslmgc", 0);

    Restart();
    KmdStatus = STATUS_UNSUCCESSFUL;
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest("DxgkDdiSetPowerState fails", STATUS_SUCCESS);
    CheckFinished("DxgkDdiSetPowerState fails", Irp, STATUS_SUCCESS);
    HOST_CHECK(Closed() && PnpFailed());

    Restart();
    Adapter->NumberOfVideoPresentSources = 0;
    HOST_CHECK(NT_SUCCESS(SetPower(PowerDeviceD3)) && NT_SUCCESS(SetPower(PowerDeviceD0)) && Open());
    HOST_CHECK_MSG(!strcmp(Steps, "0aptimslm"), "a render-only adapter has no mode to set: %s", Steps);

    Restart();
    LowerStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_UNSUCCESSFUL && Open());
    HOST_CHECK_MSG(!strcmp(Steps, "he30aptimlmcrw"), "the bus driver keeps D0: %s", Steps);

    Restart();
    LowerStatus = STATUS_UNSUCCESSFUL;
    Irp = SendSystemPower(PowerSystemSleeping3);
    HOST_CHECK_MSG(Requests == 0, "the bus driver refused and the adapter was powered down");
    CheckFinished("the bus driver refuses", Irp, STATUS_UNSUCCESSFUL);
    HOST_CHECK(Open());

    Restart();
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    Irp = SendSystemPower(PowerSystemSleeping3);
    HOST_CHECK_MSG(Requests == 1, "no memory: %u requests", (unsigned)Requests);
    CheckFinished("no memory for the request", Irp, STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Open());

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
    HOST_CHECK_MSG(Open() && !Adapter->KmtRequestsHeld && !strcmp(Steps, "qhbhe30aptimlmgcrw"), "a refused sleep: %s", Steps);

    Restart();
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest("a failed wake", STATUS_SUCCESS);
    CheckFinished("a failed wake", Irp, STATUS_SUCCESS);
    HOST_CHECK(Adapter->KmtRequestsHeld);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    Irp = SendSystemPower(PowerSystemWorking);
    HOST_CHECK_MSG(!Adapter->KmtRequestsHeld, "the adapter did not return and programs wait for ever");
    free(Irp);
    return HOST_CHECK_DONE();
}
