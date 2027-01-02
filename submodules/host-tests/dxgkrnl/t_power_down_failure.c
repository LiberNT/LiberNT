/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed adapter power-down still reaches the bus driver, with the GPU stopped or its memory kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "adapter_power.h"
#include "drivers/directx/dxgkrnl/tracked_work_core.c"

static ULONG Resets, FreedBuffers, BuffersFreedAtBus, BuffersFreedAtRemove, ResetsAtBus, Removals;
static NTSTATUS ResetStatus, StopStatus;
static PIRP PendingIrp;
static BOOLEAN PendAtBus;

VOID DxgkAcpiEventsStop(PDXGKRNL_ADAPTER Adapter) { }
DXGK_VSYNC_CONTROL_DDI DxgkAdapterStartVsyncControlDdi(BOOLEAN HasControlInterrupt3, BOOLEAN HasControlInterrupt2, BOOLEAN
                                                       HasControlInterrupt)
{
    return 0;
}
VOID DxgkAssertNoAdapterProcesses(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkBeginAdapterRundown(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkCleanupAdapterDevices(PDXGKRNL_ADAPTER Adapter) { return STATUS_SUCCESS; }
NTSTATUS DxgkDestroyPagingSystemContext(PDXGKRNL_ADAPTER Adapter) { return STATUS_SUCCESS; }
VOID DxgkDestroySharedPrimary(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkDisplayUnregister(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkMarkAdapterDevicesStopped(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPagingDiscardAperturePool(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPeriodicInterruptCoreDisableLocked(PDXGK_PERIODIC_INTERRUPT_CORE Core) { }
VOID DxgkPnpDisableHotPlugDetection(PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkPresentHasScanoutPins(struct _DXGKRNL_ADAPTER *Adapter) { return FALSE; }
VOID DxgkPresentRetireScanout(struct _DXGKRNL_ADAPTER *Adapter) { }
VOID DxgkPresentTeardown(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkReleaseKmdFeatureInterface(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkSyncObjectReleaseTrackedSignal(PVOID Reference, BOOLEAN Completed, UINT64 FenceValue) { }
NTSTATUS DxgkVidMmPrepareForStop(PDXGKRNL_ADAPTER Adapter) { return STATUS_SUCCESS; }
static UINT EarlyReaps;
VOID DxgkVidMmReapRetiredBackings(PDXGKRNL_ADAPTER Adapter, BOOLEAN Force) { EarlyReaps += Force && !Adapter->MiniportDeviceStopped; }
VOID DxgkVidMmTeardownAdapter(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidMmTrackedWorkEnded(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION *Allocations, UINT Count) { HOST_CHECK(Count == 0); }
VOID DxgkVidPnDestroyDisplayModeCache(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidPnForgetOffDesktopModes(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId) { }
VOID DxgkVidPnPublishVsyncTargetMap(PDXGKRNL_ADAPTER Adapter, D3DKMDT_HVIDPN hVidPn) { }
VOID DxgkWaitForAdapterRundown(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkWaitForDeviceLifecycleOperations(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkpDestroyBlockList(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkpMms2DestroyAdapter(DXGMMS2_ADAPTER_HANDLE Mms2Adapter) { return STATUS_SUCCESS; }
VOID DxgkpSharedPowerShutdown(PDXGKRNL_ADAPTER Adapter) { }
VOID VidSchAbortAllPackets(struct _DXGKRNL_ADAPTER *Adapter, NTSTATUS CompletionStatus) { }
NTSTATUS VidSchBeginStopDrain(struct _DXGKRNL_ADAPTER *Adapter) { return STATUS_SUCCESS; }
VOID VidSchCompleteAdapterReset(struct _DXGKRNL_ADAPTER *Adapter, BOOLEAN ResetSucceeded) { }
VOID VidSchDestroy(struct _DXGKRNL_ADAPTER *Adapter) { }
VOID VidSchPrepareForStop(struct _DXGKRNL_ADAPTER *Adapter) { }
NTSTATUS VidSchWaitForIdle(struct _DXGKRNL_ADAPTER *Adapter, ULONG TimeoutMs) { return STATUS_SUCCESS; }

NTSTATUS VidSchPrepareAdapterReset(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmRecoverFromTimeout(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }

VOID NTAPI MmFreeContiguousMemory(PVOID BaseAddress)
{
    FreedBuffers++;
    free(BaseAddress);
}

static NTSTATUS APIENTRY ResetFromTimeout(const HANDLE Context)
{
    HOST_CHECK_MSG(!LowerCalls, "the GPU was reset after the bus driver had powered it off");
    Resets++;
    return ResetStatus;
}

static NTSTATUS NTAPI PendingBusDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction != IRP_MJ_POWER)
        return BusDispatch(DeviceObject, Irp);
    BuffersFreedAtBus = FreedBuffers;
    ResetsAtBus = Resets;
    HOST_CHECK(Adapter->KmdCallsBlocked && Adapter->InterruptCallbacksBlocked && Adapter->SubmitDmaStopping);
    if (!PendAtBus)
        return BusDispatch(DeviceObject, Irp);
    LowerCalls++;
    IoMarkIrpPending(Irp);
    PendingIrp = Irp;
    return STATUS_PENDING;
}

static VOID CompletePending(VOID)
{
    PIRP Irp = PendingIrp;

    PendingIrp = NULL;
    Irp->IoStatus.Status = LowerStatus;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* A wait on the bus driver is where it completes the request it pended */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->SignalState <= 0 && PendingIrp)
        CompletePending();
    HOST_CHECK_MSG(Header->SignalState > 0, "a wait on %p would never end", Object);
    if (Header->Type != NotificationEvent)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY StopMiniport(const PVOID Context)
{
    return StopStatus;
}

static NTSTATUS APIENTRY RemoveMiniport(const PVOID Context)
{
    Removals++;
    BuffersFreedAtRemove = FreedBuffers;
    return STATUS_SUCCESS;
}

static VOID StartWithDma(BOOLEAN Dma, BOOLEAN CanReset)
{
    DXGKRNL_TRACK_DMA_ARGS Args = { 0 };
    PDXGKRNL_SUBMIT_DMA_BUFFER Entry;

    Miniport.InitData.s.DxgkDdiResetFromTimeout = CanReset ? ResetFromTimeout : NULL;
    Miniport.InitData.s.DxgkDdiStopDevice = StopMiniport;
    Miniport.InitData.s.DxgkDdiRemoveDevice = RemoveMiniport;
    Start();
    BusDriver.MajorFunction[IRP_MJ_POWER] = PendingBusDispatch;
    Resets = FreedBuffers = BuffersFreedAtBus = ResetsAtBus = 0;
    ResetStatus = StopStatus = STATUS_SUCCESS;
    Removals = BuffersFreedAtRemove = EarlyReaps = 0;
    PendAtBus = FALSE;
    if (!Dma)
        return;

    Args.DmaBuffer = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Args.DmaBuffer), TAG_DXGK_SUBMITDMA);
    memset(Args.DmaBuffer, 0, sizeof(*Args.DmaBuffer));
    Args.DmaBuffer->BackingKind = DxgkDmaBackingContiguousMemory;
    Args.DmaBuffer->VirtualAddress = malloc(PAGE_SIZE);
    Args.SubmissionFenceId = 1;
    Adapter->NodeCount = 1;
    HOST_CHECK(DxgkPrepareTrackedDmaBuffer(Adapter, &Args, &Entry) == STATUS_SUCCESS);
    DxgkCommitTrackedDmaBuffer(Adapter, Entry);
    HOST_CHECK(!IsListEmpty(&Adapter->SubmitDmaListHead));
}

static VOID CheckFailed(const char *Name, NTSTATUS Status)
{
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the power request failed with 0x%08x", Name, (unsigned)Status);
    HOST_CHECK_MSG(Invalidations == 1, "%s: PnP was told %u times", Name, (unsigned)Invalidations);
    HOST_CHECK_MSG(PnpFailed() && Closed(), "%s: failed %d, closed %d", Name, PnpFailed(), Closed());
}

/* The GPU cannot be stopped, so its memory stays until the miniport has given the device up */
static VOID TestKeptMemory(const char *Name, BOOLEAN CanReset)
{
    StartWithDma(TRUE, CanReset);
    ResetStatus = StopStatus = STATUS_UNSUCCESSFUL;
    CheckFailed(Name, SetPower(PowerDeviceD3));
    HOST_CHECK_MSG(!FreedBuffers && !IsListEmpty(&Adapter->SubmitDmaListHead), "%s: memory of a running GPU was freed", Name);
    SetPower(PowerDeviceD0);
    SetPower(PowerDeviceD3);
    HOST_CHECK_MSG(Closed() && !FreedBuffers && !KmdCalls, "%s: a later request touched the failed adapter", Name);

    DxgkAdapterRemove(Adapter);
    HOST_CHECK_MSG(Removals == 1 && !BuffersFreedAtRemove, "%s: %u removals, %u buffers freed before", Name, (unsigned)Removals,
                   (unsigned)BuffersFreedAtRemove);
    HOST_CHECK_MSG(!EarlyReaps, "%s: memory that a running GPU may write was freed %u times", Name, (unsigned)EarlyReaps);
    HOST_CHECK_MSG(FreedBuffers == 1 && IsListEmpty(&Adapter->SubmitDmaListHead), "%s: removal freed %u buffers", Name,
                   (unsigned)FreedBuffers);
}

static VOID TestPendingBus(const char *Name, BOOLEAN Dma, BOOLEAN CanReset)
{
    PIRP Irp;

    StartWithDma(Dma, CanReset);
    PendAtBus = TRUE;
    Irp = NewPowerIrp(PowerDeviceD3);
    if (Dma)
    {
        HOST_CHECK_MSG(DxgkpMiniportPowerDispatch(Fdo, Irp) == STATUS_PENDING && !Completions && PendingIrp == Irp,
                       "%s: the request did not stay with the bus driver", Name);
        HOST_CHECK(!Adapter->Level3TransitionOwnerThread && !Adapter->KmdExclusiveOwnerThread);
        HOST_CHECK(BuffersFreedAtBus == (CanReset ? 1 : 0));
        if (PendingIrp)
            CompletePending();
        HOST_CHECK_MSG(Completions == 1 && LowerCalls == 1, "%s: completed %u times", Name, (unsigned)Completions);
        HOST_CHECK_MSG(FreedBuffers == BuffersFreedAtBus, "%s: the completion freed memory", Name);
        CheckFailed(Name, Irp->IoStatus.Status);
    }
    else
    {
        HOST_CHECK(DxgkpMiniportPowerDispatch(Fdo, Irp) == STATUS_SUCCESS && Completions == 1 && LowerCalls == 1);
        HOST_CHECK(Closed() && !PnpFailed() && Adapter->DevicePowerState == PowerDeviceD3);
    }
    free(Irp);
}

int main(void)
{
    PsInitialSystemProcess = PsGetCurrentProcess();
    StartWithDma(FALSE, TRUE);
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_SUCCESS);
    HOST_CHECK(Closed() && !PnpFailed() && !Invalidations && KmdCalls == 1 && !Resets && Adapter->DevicePowerState == PowerDeviceD3);

    StartWithDma(FALSE, TRUE);
    LowerStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Open() && !PnpFailed() && !Invalidations && KmdCalls == 2 && !Resets && Adapter->DevicePowerState == PowerDeviceD0);

    StartWithDma(FALSE, TRUE);
    SuspendStatus = STATUS_IO_TIMEOUT;
    CheckFailed("the scheduler cannot be suspended", SetPower(PowerDeviceD3));
    HOST_CHECK_MSG(ResetsAtBus == 1, "the scheduler still had work and the GPU was reset %u times", (unsigned)ResetsAtBus);

    StartWithDma(FALSE, TRUE);
    PrepareStatus = STATUS_DEVICE_BUSY;
    CheckFailed("video memory cannot be emptied", SetPower(PowerDeviceD3));
    HOST_CHECK_MSG(ResetsAtBus == 1, "paging may still run and the GPU was reset %u times", (unsigned)ResetsAtBus);

    StartWithDma(FALSE, TRUE);
    KmdStatus = STATUS_UNSUCCESSFUL;
    CheckFailed("DxgkDdiSetPowerState fails", SetPower(PowerDeviceD3));

    StartWithDma(FALSE, TRUE);
    KmdStatus = STATUS_NOT_SUPPORTED;
    ExpectedLowerCalls = 0;
    HOST_CHECK(SetPower(PowerDeviceD3) == STATUS_NOT_SUPPORTED && KmdCalls == 1);
    ExpectedLowerCalls = 1;
    HOST_CHECK_MSG(Open() && !PnpFailed() && !Invalidations && !Resets && Adapter->DevicePowerState == PowerDeviceD0,
                   "a driver without power states loses its adapter");

    StartWithDma(FALSE, TRUE);
    Adapter->RundownStarted = 1;
    CheckFailed("the miniport is going away", SetPower(PowerDeviceD3));

    StartWithDma(TRUE, TRUE);
    CheckFailed("DMA does not finish", SetPower(PowerDeviceD3));
    HOST_CHECK_MSG(ResetsAtBus == 1 && BuffersFreedAtBus == 1 && IsListEmpty(&Adapter->SubmitDmaListHead),
                   "the bus driver powered a GPU off that still ran: %u resets, %u buffers back", (unsigned)ResetsAtBus,
                   (unsigned)BuffersFreedAtBus);

    TestKeptMemory("DMA does not finish and the miniport cannot reset", FALSE);
    TestKeptMemory("DMA does not finish and the reset fails", TRUE);
    TestPendingBus("power-down that works, pended", FALSE, TRUE);
    TestPendingBus("DMA does not finish, pended", TRUE, TRUE);
    TestPendingBus("DMA does not finish and the miniport cannot reset, pended", TRUE, FALSE);
    return HOST_CHECK_DONE();
}
