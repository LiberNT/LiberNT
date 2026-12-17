/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed adapter power-up is reported to PnP and keeps the adapter closed until it restarts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "adapter_power.h"

static VOID StartInD3(VOID)
{
    Start();
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS);
    HOST_CHECK(Closed() && !PnpFailed() && Adapter->DevicePowerState == PowerDeviceD3);
}

VOID DxgkAcquireKmdFeatureInterface(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPeriodicInterruptCoreDisableLocked(PDXGK_PERIODIC_INTERRUPT_CORE Core) { }
VOID DxgkPnpBeginChildEnumerationEpoch(PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkpScreenLogRequested(VOID) { return FALSE; }
BOOLEAN InbvHasValidGopFrameBuffer(VOID) { return FALSE; }
VOID InbvNotifyDisplayOwnershipLost(INBV_RESET_DISPLAY_PARAMETERS Callback) { }

static NTSTATUS APIENTRY StartMiniport(const PVOID Context, PDXGK_START_INFO StartInfo, PDXGKRNL_INTERFACE Interface,
                                       PULONG Sources, PULONG Children)
{
    KmdCalls++;
    HOST_CHECK_MSG(!PnpFailed(), "the adapter still counts as failed while it restarts");
    HOST_CHECK_MSG(Adapter->DevicePowerState == PowerDeviceD0, "the adapter restarts in D%d", Adapter->DevicePowerState - PowerDeviceD0);
    return STATUS_UNSUCCESSFUL;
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

    Adapter->State = DxgkAdapterStateStopped;
    KmdCalls = 0;
    HOST_CHECK(DxgkAdapterStart(Adapter, NULL, NULL) == STATUS_UNSUCCESSFUL && KmdCalls == 1);
    HOST_CHECK(Adapter->MiniportStartFailed && PnpFailed());
}

int main(void)
{
    PsInitialSystemProcess = PsGetCurrentProcess();
    Miniport.InitData.s.DxgkDdiStartDevice = StartMiniport;
    StartInD3();
    HOST_CHECK(SetPower(PowerDeviceD0) == STATUS_SUCCESS);
    HOST_CHECK(Open() && !PnpFailed() && !Invalidations && KmdCalls == 1 && Adapter->DevicePowerState == PowerDeviceD0);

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
