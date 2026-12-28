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
    HOST_CHECK_MSG(!strcmp(Steps, "he3"), "%s: powered down as %s", Name, Steps);

    Irp = SendSystemPower(PowerSystemWorking);
    HOST_CHECK_MSG(Requests == 1 && RequestedState == PowerDeviceD0, "%s, wake: asked %u times, for D%d", Name, (unsigned)Requests,
                   RequestedState - PowerDeviceD0);
    AnswerRequest(Name, STATUS_SUCCESS);
    CheckFinished(Name, Irp, STATUS_SUCCESS);
    HOST_CHECK_MSG(Open() && Adapter->DevicePowerState == PowerDeviceD0 && KmdCalls == 1, "%s, wake: D%d after %u miniport calls", Name,
                   Adapter->DevicePowerState - PowerDeviceD0, (unsigned)KmdCalls);
    HOST_CHECK(Adapter->SystemPowerState == PowerSystemWorking && !PnpFailed());
    HOST_CHECK_MSG(!strcmp(Steps, "0aptimslcr"), "%s, wake: powered up as %s", Name, Steps);
}

int main(void)
{
    PIRP Irp;

    PsInitialSystemProcess = PsGetCurrentProcess();
    TestSleep("S1", PowerSystemSleeping1, FALSE);
    TestSleep("S3", PowerSystemSleeping3, FALSE);
    TestSleep("S3, late bus driver", PowerSystemSleeping3, TRUE);
    TestSleep("S4", PowerSystemHibernate, FALSE);

    Restart();
    KmdStatus = STATUS_UNSUCCESSFUL;
    Irp = SendSystemPower(PowerSystemSleeping3);
    AnswerRequest("DxgkDdiSetPowerState fails", STATUS_SUCCESS);
    CheckFinished("DxgkDdiSetPowerState fails", Irp, STATUS_SUCCESS);
    HOST_CHECK(Closed() && PnpFailed());

    Restart();
    Adapter->NumberOfVideoPresentSources = 0;
    HOST_CHECK(NT_SUCCESS(SetPower(PowerDeviceD3)) && NT_SUCCESS(SetPower(PowerDeviceD0)) && Open());
    HOST_CHECK_MSG(!strcmp(Steps, "0aptimsl"), "a render-only adapter has no mode to set: %s", Steps);

    Restart();
    LowerStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_UNSUCCESSFUL && Open());
    HOST_CHECK_MSG(!strcmp(Steps, "he30aptimlcr"), "the bus driver keeps D0: %s", Steps);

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
    return HOST_CHECK_DONE();
}
