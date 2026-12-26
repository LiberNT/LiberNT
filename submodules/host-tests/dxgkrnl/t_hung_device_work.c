/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An engine reset takes the hung device's queued work off the GPU instead of running it again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/device_work_core.c"
#include <hostrt.h>

#define HUNG_NODE 9
#define HUNG_FENCE 86443
#define PREEMPTION_FENCE 86444

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE HungDevice;
static DXGKRNL_SUBMIT_DMA_BUFFER HungSubmission;
static PCSTR Case;
static LONG ExpectedState;
static NTSTATUS ResetStatus;
static LONG DeviceReferences;
static D3DKMT_DEVICEEXECUTION_STATE HungState;
static ULONG Cancels;
static PDXGKRNL_DEVICE CancelledDevice;
static NTSTATUS CancelStatus;
static BOOLEAN AnswerPreemption;
static BOOLEAN PacketActive;
static BOOLEAN CompleteWhilePreempting;
static ULONG EngineResets;

PDXGKRNL_DEVICE
VidSchReferenceDeviceOfFence(PDXGKRNL_ADAPTER CallAdapter, ULONG NodeOrdinal, ULONG FenceId)
{
    HOST_CHECK(CallAdapter == &Adapter);
    if (!PacketActive || NodeOrdinal != HUNG_NODE || FenceId != HUNG_FENCE)
        return NULL;
    return DxgkReferenceDevice(&HungDevice) ? &HungDevice : NULL;
}

NTSTATUS
VidSchWaitForPreemption(PDXGKRNL_ADAPTER CallAdapter, ULONG NodeOrdinal, ULONG EngineOrdinal, ULONG PreemptionFenceId, ULONG TimeoutMs)
{
    HOST_CHECK(CallAdapter == &Adapter && NodeOrdinal == HUNG_NODE);
    HOST_CHECK_MSG(AnswerPreemption && PreemptionFenceId == PREEMPTION_FENCE, "%s: waits for preemption %lu", Case, PreemptionFenceId);
    /* A completed preemption takes the packets off the engine's active list until they are submitted again. */
    PacketActive = FALSE;
    HOST_CHECK_MSG(DeviceReferences == 1, "%s: the device is not held across the preemption", Case);
    if (CompleteWhilePreempting)
        Adapter.NodeLastCompletedFenceId[HUNG_NODE] = HUNG_FENCE;
    return STATUS_SUCCESS;
}

NTSTATUS
VidSchPreemptEngine(PDXGKRNL_ADAPTER CallAdapter, ULONG NodeOrdinal, ULONG EngineOrdinal, PULONG PreemptionFenceId)
{
    HOST_CHECK(CallAdapter == &Adapter);
    *PreemptionFenceId = AnswerPreemption ? PREEMPTION_FENCE : 0;
    return AnswerPreemption ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

NTSTATUS
VidSchResetEngine(PDXGKRNL_ADAPTER CallAdapter, ULONG NodeOrdinal, BOOLEAN EndTdrDdiDeadline, PBOOLEAN PagingAborted)
{
    HOST_CHECK(CallAdapter == &Adapter);
    HOST_CHECK_MSG(NodeOrdinal == HUNG_NODE, "%s: another engine is reset", Case);
    HOST_CHECK_MSG(Cancels == 0, "%s: the hung device's work is taken off before the engine reset", Case);
    HOST_CHECK_MSG(HungDevice.ExecutionState == ExpectedState, "%s: the device enters the reset in state %ld", Case, HungDevice.ExecutionState);
    HOST_CHECK_MSG(DeviceReferences > 0, "%s: the hung device is not held across the reset", Case);
    *PagingAborted = FALSE;
    EngineResets++;
    return ResetStatus;
}

BOOLEAN
DxgkReferenceDevice(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK_MSG(Device == &HungDevice, "%s: another device is taken as hung", Case);
    DeviceReferences++;
    return TRUE;
}

VOID
DxgkDereferenceDevice(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(Device == &HungDevice);
    HOST_CHECK(DeviceReferences > 0);
    DeviceReferences--;
}

VOID
DxgkDeviceSetExecutionState(PDXGKRNL_DEVICE Device, D3DKMT_DEVICEEXECUTION_STATE ExecutionState)
{
    HOST_CHECK_MSG(Device == &HungDevice, "%s: another device changes state", Case);
    HungState = ExecutionState;
}

VOID
DxgkDeviceCompleteHungRecovery(PDXGKRNL_ADAPTER CallAdapter, PDXGKRNL_DEVICE Device)
{
    NTSTATUS CompletionStatus = STATUS_DEVICE_REMOVED;

    HOST_CHECK(CallAdapter == &Adapter);
    HOST_CHECK_MSG(DeviceReferences > 0, "%s: the hung device is not held while its work is cancelled", Case);
    HOST_CHECK_MSG(HungDevice.ExecutionState == ExpectedState, "%s: the work is cancelled in state %ld", Case, HungDevice.ExecutionState);
    Cancels++;
    CancelledDevice = Device;
    CancelStatus = CompletionStatus;
}

static VOID
Start(PCSTR Name, NTSTATUS Reset, LONG InitialState, LONG Expected)
{
    Case = Name;
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&HungDevice, sizeof(HungDevice));
    RtlZeroMemory(&HungSubmission, sizeof(HungSubmission));
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.TdrTimerActive = 1;
    Adapter.SupportPerEngineTdr = TRUE;
    Adapter.NodeCount = HUNG_NODE + 1;
    Adapter.TdrWorkNode = HUNG_NODE;
    Adapter.TdrWorkFence = HUNG_FENCE;
    Adapter.TdrConfig.TdrLevel = DXGKP_TDR_LEVEL_RECOVER;
    Adapter.TdrConfig.TdrDebugMode = DXGKP_TDR_DEBUG_RECOVER_NO_PROMPT;
    Adapter.TdrConfig.TdrLimitCount = 5;
    Adapter.TdrConfig.TdrLimitTime = 60;
    KeInitializeSpinLock(&Adapter.TdrHistoryLock);
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    ExInitializeRundownProtection(&Adapter.RundownRef);
    (VOID)ExAcquireRundownProtection(&Adapter.RundownRef);
    HungSubmission.NodeOrdinal = HUNG_NODE;
    HungSubmission.SubmissionFenceId = HUNG_FENCE;
    HungSubmission.Device = &HungDevice;
    InsertTailList(&Adapter.SubmitDmaListHead, &HungSubmission.ListEntry);
    KeInitializeMutex(&Adapter.Level3TransitionMutex, 0);
    HOST_CHECK(DxgkpShadowReserveSubmissionFenceIdentity(&Adapter, HUNG_NODE, HUNG_FENCE));
    DxgkpShadowPublishSubmittedFence(&Adapter, HUNG_NODE, HUNG_FENCE);
    HungDevice.Adapter = &Adapter;
    DxgkDeviceWorkCoreInitializeLedger(&HungDevice.WorkLedger, NULL);
    HungDevice.ExecutionState = InitialState;
    ExpectedState = Expected;
    ResetStatus = Reset;
    DeviceReferences = 0;
    HungState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Cancels = 0;
    CancelledDevice = NULL;
    CancelStatus = STATUS_SUCCESS;
    AnswerPreemption = FALSE;
    PacketActive = FALSE;
    CompleteWhilePreempting = FALSE;
    EngineResets = 0;
}

int
main(void)
{
    Start("an engine reset that recovers the GPU", STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_HUNG);
    DxgkpTdrWorker(&Adapter);
    HOST_CHECK_MSG(HungDevice.ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG, "%s: the device is not marked hung", Case);
    HOST_CHECK_MSG(Cancels == 1, "%s: the hung device's queued work is cancelled %lu times", Case, Cancels);
    HOST_CHECK_MSG(CancelledDevice == &HungDevice, "%s: another device's work is cancelled", Case);
    HOST_CHECK_MSG(CancelStatus == STATUS_DEVICE_REMOVED, "%s: the work ends with 0x%08X", Case, CancelStatus);
    HOST_CHECK_MSG(DeviceReferences == 0, "%s: %ld device references left", Case, DeviceReferences);

    Start("a device being destroyed during the hang", STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_STOPPED, D3DKMT_DEVICEEXECUTION_STOPPED);
    DxgkpTdrWorker(&Adapter);
    HOST_CHECK_MSG(HungDevice.ExecutionState == D3DKMT_DEVICEEXECUTION_STOPPED, "%s: the stopped device became %ld", Case, HungDevice.ExecutionState);
    HOST_CHECK_MSG(Cancels == 0, "%s: the work of a device its owner is destroying is cancelled as hung", Case);
    HOST_CHECK_MSG(DeviceReferences == 0, "%s: %ld device references left", Case, DeviceReferences);

    Start("a GPU that answers the preemption but does not finish the work", STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_HUNG);
    RemoveEntryList(&HungSubmission.ListEntry);
    AnswerPreemption = TRUE;
    PacketActive = TRUE;
    DxgkpTdrWorker(&Adapter);
    HOST_CHECK_MSG(!PacketActive, "%s: the engine was not preempted", Case);
    HOST_CHECK_MSG(EngineResets == 1, "%s: %lu engine resets", Case, EngineResets);
    HOST_CHECK_MSG(HungDevice.ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG, "%s: the device is left in state %ld", Case, HungDevice.ExecutionState);
    HOST_CHECK_MSG(Cancels == 1, "%s: the hung device's queued work is cancelled %lu times", Case, Cancels);
    HOST_CHECK_MSG(DeviceReferences == 0, "%s: %ld device references left", Case, DeviceReferences);

    Start("work that completes while its engine is preempted", STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_ACTIVE);
    RemoveEntryList(&HungSubmission.ListEntry);
    AnswerPreemption = TRUE;
    PacketActive = TRUE;
    CompleteWhilePreempting = TRUE;
    DxgkpTdrWorker(&Adapter);
    HOST_CHECK_MSG(!PacketActive, "%s: the engine was not preempted", Case);
    HOST_CHECK_MSG(HungDevice.ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE, "%s: the device is left in state %ld", Case, HungDevice.ExecutionState);
    HOST_CHECK_MSG(EngineResets == 0 && Cancels == 0, "%s: %lu engine resets, %lu cancels", Case, EngineResets, Cancels);
    HOST_CHECK_MSG(DeviceReferences == 0, "%s: %ld device references left", Case, DeviceReferences);

    Start("work that completed before the worker ran", STATUS_SUCCESS, D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_ACTIVE);
    Adapter.NodeLastCompletedFenceId[HUNG_NODE] = HUNG_FENCE;
    DxgkpTdrWorker(&Adapter);
    HOST_CHECK_MSG(HungDevice.ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE, "%s: the device is lost", Case);
    HOST_CHECK_MSG(Cancels == 0 && DeviceReferences == 0, "%s: %lu cancels, %ld references", Case, Cancels, DeviceReferences);
    return HOST_CHECK_DONE();
}
