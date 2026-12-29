/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter takes interrupts while it changes power; a failed power-up is reported to PnP and keeps it closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "adapter_power.h"

static NTSTATUS StartStatus;
static ULONG Interrupts, InterruptsLost, Dpcs;
static DEVICE_POWER_STATE InterruptState;

VOID DxgkPnpDisableHotPlugDetection(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentRetireScanout(struct _DXGKRNL_ADAPTER *Adapter) { }
VOID DxgkPresentTeardown(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkVidMmPrepareForStop(PDXGKRNL_ADAPTER Adapter) { return STATUS_SUCCESS; }
VOID DxgkpSharedPowerShutdown(PDXGKRNL_ADAPTER Adapter) { }
VOID VidSchPrepareForStop(struct _DXGKRNL_ADAPTER *Adapter) { }
VOID VidSchNotifyDpc(PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkPeriodicInterruptCoreDequeueLocked(PDXGK_PERIODIC_INTERRUPT_CORE Core, PDXGK_PERIODIC_INTERRUPT_CORE_ENTRY Entry)
{
    return FALSE;
}
ULONG DxgkMonitoredInterruptCoreDrain(volatile LONG *PendingNodes) { return 0; }
VOID DxgkAcquireKmdFeatureInterface(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPeriodicInterruptCoreDisableLocked(PDXGK_PERIODIC_INTERRUPT_CORE Core) { }
VOID DxgkPnpBeginChildEnumerationEpoch(PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkpScreenLogRequested(VOID) { return FALSE; }
BOOLEAN InbvHasValidGopFrameBuffer(VOID) { return FALSE; }
VOID InbvNotifyDisplayOwnershipLost(INBV_RESET_DISPLAY_PARAMETERS Callback) { }

BOOLEAN DxgkAcquireInterruptCallback(PDXGKRNL_ADAPTER Target) { return !Target->InterruptCallbacksBlocked; }
VOID DxgkReleaseInterruptCallback(PDXGKRNL_ADAPTER Target) { }

static BOOLEAN APIENTRY InterruptRoutine(const PVOID Context, ULONG MessageNumber)
{
    Interrupts++;
    return TRUE;
}

static VOID APIENTRY DpcRoutine(const PVOID Context)
{
    Dpcs++;
}

/* The device signals the end of its own power change, once: a message nobody dismisses is its last */
static NTSTATUS APIENTRY SetPowerStateWithInterrupt(const HANDLE Context, ULONG DeviceUid, DEVICE_POWER_STATE State,
                                                    POWER_ACTION Action)
{
    KIRQL OldIrql;

    if (State == InterruptState)
    {
        if (!DxgkpInvokeMiniportInterrupt(Adapter, 0, "SetPowerState"))
            InterruptsLost++;
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        DxgkpAdapterDpcRoutine(&Adapter->DpcObject, Adapter, NULL, NULL);
        KeLowerIrql(OldIrql);
    }
    return SetPowerState(Context, DeviceUid, State, Action);
}

static VOID TakeInterrupts(DEVICE_POWER_STATE State)
{
    InterruptState = State;
    Miniport.InitData.s.DxgkDdiSetPowerState = SetPowerStateWithInterrupt;
    Miniport.InitData.s.DxgkDdiInterruptRoutine = InterruptRoutine;
    Miniport.InitData.s.DxgkDdiDpcRoutine = DpcRoutine;
    Interrupts = InterruptsLost = Dpcs = 0;
}

static VOID CheckInterrupts(const char *Name)
{
    HOST_CHECK_MSG(Interrupts == 1 && !InterruptsLost, "%s: %u interrupts reached the miniport, %u were lost", Name,
                   (unsigned)Interrupts, (unsigned)InterruptsLost);
    HOST_CHECK_MSG(Dpcs == 1, "%s: the miniport's DPC routine ran %u times", Name, (unsigned)Dpcs);
}

static VOID StartInD3(VOID)
{
    Start();
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS);
    HOST_CHECK(Closed() && !PnpFailed() && Adapter->DevicePowerState == PowerDeviceD3);
}

static NTSTATUS APIENTRY StartMiniport(const PVOID Context, PDXGK_START_INFO StartInfo, PDXGKRNL_INTERFACE Interface,
                                       PULONG Sources, PULONG Children)
{
    KmdCalls++;
    HOST_CHECK_MSG(!PnpFailed(), "the adapter still counts as failed while it restarts");
    HOST_CHECK_MSG(Adapter->DevicePowerState == PowerDeviceD0, "the adapter restarts in D%d", Adapter->DevicePowerState - PowerDeviceD0);
    return StartStatus;
}

static NTSTATUS APIENTRY StopMiniport(const PVOID Context) { return STATUS_SUCCESS; }
NTSTATUS DxgkPnpCacheInitialChildRelations(PDXGKRNL_ADAPTER Target) { return STATUS_DEVICE_HARDWARE_ERROR; }

/* The restart of a failed adapter fails as well: in the miniport, or once the miniport runs */
static VOID TestFailedRestart(const char *Name, NTSTATUS Miniport, NTSTATUS Expected)
{
    NTSTATUS Status;

    Adapter->State = DxgkAdapterStateStopped;
    Adapter->MiniportDeviceStopped = FALSE;
    StartStatus = Miniport;
    KmdCalls = 0;
    Status = DxgkAdapterStart(Adapter, NULL, NULL);
    HOST_CHECK_MSG(Status == Expected && KmdCalls == 1, "%s: the restart gave 0x%08x, %u miniport calls", Name, (unsigned)Status,
                   (unsigned)KmdCalls);
    HOST_CHECK_MSG(PnpFailed() && Closed(), "%s, after a failed restart: failed %d, closed %d", Name, PnpFailed(), Closed());
}

static VOID TestFailure(const char *Name, NTSTATUS Kmd, NTSTATUS Resume)
{
    NTSTATUS Status;

    StartInD3();
    KmdStatus = Kmd;
    ResumeStatus = Resume;
    Status = SetPower(PowerDeviceD0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the power request failed with 0x%08x", Name, (unsigned)Status);
    HOST_CHECK_MSG(Invalidations == 1, "%s: PnP was told %u times", Name, (unsigned)Invalidations);
    HOST_CHECK_MSG(PnpFailed(), "%s: PnP sees a working adapter", Name);
    HOST_CHECK_MSG(Closed(), "%s: the failed adapter is open", Name);

    KmdStatus = ResumeStatus = STATUS_SUCCESS;
    Status = SetPower(PowerDeviceD0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the second request failed with 0x%08x", Name, (unsigned)Status);
    HOST_CHECK_MSG(!KmdCalls, "%s: the second request reached the miniport", Name);
    HOST_CHECK_MSG(PnpFailed() && Closed(), "%s, second request: failed %d, closed %d", Name, PnpFailed(), Closed());

    SetPower(PowerDeviceD3);
    SetPower(PowerDeviceD0);
    HOST_CHECK_MSG(PnpFailed() && Closed(), "%s, after D3 and D0: failed %d, closed %d", Name, PnpFailed(), Closed());

    DxgkBeginKmdExclusive(Adapter);
    DxgkEndKmdExclusive(Adapter, TRUE);
    HOST_CHECK_MSG(Closed(), "%s: another exclusive owner opened the failed adapter", Name);

    TestFailedRestart(Name, STATUS_UNSUCCESSFUL, STATUS_UNSUCCESSFUL);
    TestFailedRestart(Name, STATUS_SUCCESS, STATUS_DEVICE_HARDWARE_ERROR);
    TestFailedRestart(Name, STATUS_SUCCESS, STATUS_DEVICE_HARDWARE_ERROR);
}

int main(void)
{
    PsInitialSystemProcess = PsGetCurrentProcess();
    Miniport.InitData.s.DxgkDdiStartDevice = StartMiniport;
    Miniport.InitData.s.DxgkDdiStopDevice = StopMiniport;
    StartInD3();
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS);
    HOST_CHECK(Open() && !PnpFailed() && !Invalidations && KmdCalls == 1 && Adapter->DevicePowerState == PowerDeviceD0);

    StartInD3();
    TakeInterrupts(PowerDeviceD0);
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS && Open());
    CheckInterrupts("power-up");

    Start();
    TakeInterrupts(PowerDeviceD0);
    LowerStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_UNSUCCESSFUL && Open() && KmdCalls == 2);
    CheckInterrupts("back to D0 after the bus driver refused the power-down");

    StartInD3();
    TakeInterrupts(PowerDeviceD0);
    KmdStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS && Closed() && PnpFailed());
    CheckInterrupts("power-up that fails");

    Start();
    TakeInterrupts(PowerDeviceD3);
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS && Closed() && !PnpFailed());
    CheckInterrupts("power-down");

    Start();
    TakeInterrupts(PowerDeviceD3);
    KmdStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS && Closed() && PnpFailed());
    CheckInterrupts("power-down that fails");

    StartInD3();
    LowerStatus = STATUS_NO_SUCH_DEVICE;
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!Open() && !PnpFailed() && !Invalidations && !KmdCalls);
    LowerStatus = STATUS_SUCCESS;
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS && Open());

    TestFailure("DxgkDdiSetPowerState fails", STATUS_UNSUCCESSFUL, STATUS_SUCCESS);
    TestFailure("the scheduler cannot resume", STATUS_SUCCESS, STATUS_UNSUCCESSFUL);
    return HOST_CHECK_DONE();
}
