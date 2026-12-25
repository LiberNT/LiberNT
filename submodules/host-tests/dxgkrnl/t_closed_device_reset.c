/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Work an engine reset aborts stops being watched for a timeout whatever the state of its device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define COMPLETED_FENCE 90
#define ABORTED_FENCE 95

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engine;
static DXGKRNL_DEVICE Device;
static VIDSCH_DMA_PACKET Packet;
static DXGKRNL_SUBMIT_DMA_BUFFER Submission;
static ULONG EngineState;
static ULONG RetireThrough;
static BOOLEAN Retired;
static LONG StateDuringReset;
static ULONG Failed;
static ULONG Completed;
static ULONG CleanupsQueued;
static PCSTR Case;

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkBeginKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkEndKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ BOOLEAN Success) { (void)CallAdapter; (void)Success; }
VOID NTAPI DxgkEnterSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkLeaveSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkpDisarmTdrDdiDeadline(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI KeFlushQueuedDpcs(VOID) { }

VOID
NTAPI
DxgkNotifySubmissionFenceTermination(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_ ULONG NodeOrdinal,
    _In_ ULONG FenceId)
{
    HOST_CHECK(CallAdapter == &Adapter && NodeOrdinal == 0);
    Adapter.NodeLastTerminalFenceId[NodeOrdinal] = FenceId;
}

BOOLEAN
NTAPI
DxgkFailTrackedDmaBuffer(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    HOST_CHECK(CallAdapter == &Adapter);
    HOST_CHECK_MSG(Entry == &Submission, "%s: another submission is failed", Case);
    Failed++;
    return TRUE;
}

VOID
DxgkDeviceWorkComplete(_In_opt_ PDXGKRNL_DEVICE_WORK Work)
{
    (void)Work;
    Completed++;
}

VOID
NTAPI
ExQueueWorkItem(_Inout_ PWORK_QUEUE_ITEM WorkItem, _In_ WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    HOST_CHECK_MSG(WorkItem == &Packet.CleanupWorkItem, "%s: other work is queued", Case);
    CleanupsQueued++;
}

BOOLEAN
DxgkDeviceSetDmaFaultExecutionState(_In_ PDXGKRNL_DEVICE FaultedDevice)
{
    HOST_CHECK_MSG(FaultedDevice == &Device, "%s: another device is lost", Case);
    return InterlockedCompareExchange(&Device.ExecutionState, D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT, D3DKMT_DEVICEEXECUTION_ACTIVE) == D3DKMT_DEVICEEXECUTION_ACTIVE;
}

VOID DxgkContextOrderCompletePacket(_Inout_ PVIDSCH_DMA_PACKET CompletedPacket, _In_ NTSTATUS Status) { (void)CompletedPacket; (void)Status; }

static NTSTATUS NTAPI QueryEngine(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    (void)Handle;
    HOST_CHECK(EngineOrdinal == 0);
    Status->State = EngineState;
    Status->PendingPacketCount = Retired ? 0 : 1;
    Status->LastSubmittedFenceId = ABORTED_FENCE;
    Status->LastCompletedFenceId = COMPLETED_FENCE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SetEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONG Expected, ULONG New, PULONG Previous)
{
    (void)Handle; (void)EngineOrdinal;
    if (Previous != NULL)
        *Previous = EngineState;
    if (Expected != DXGMMS2_ENGINE_STATE_ANY && EngineState != Expected)
        return STATUS_INVALID_DEVICE_STATE;
    EngineState = New;
    return STATUS_SUCCESS;
}

static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal)
{
    (void)Handle; (void)EngineOrdinal;
    return EngineState;
}

static NTSTATUS NTAPI NotifyCompletion(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONG FenceId)
{
    (void)Handle; (void)EngineOrdinal;
    RetireThrough = FenceId;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI DrainRetirements(DXGMMS2_SCHEDULER_HANDLE Handle, DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records, ULONG Capacity, PULONG Count)
{
    (void)Handle; (void)Capacity;
    *Count = 0;
    if (Retired || (LONG)(RetireThrough - Packet.SubmissionFenceId) < 0)
        return STATUS_SUCCESS;
    RtlZeroMemory(&Records[0], sizeof(Records[0]));
    Records[0].PacketCookie = (ULONGLONG)(ULONG_PTR)&Packet;
    Records[0].SubmissionFenceId = Packet.SubmissionFenceId;
    Records[0].Reason = Dxgmms2RetireCompleted;
    Retired = TRUE;
    *Count = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI ResetDispatched(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, PULONGLONG Cookies, ULONG Capacity, PULONG Count)
{
    (void)Handle; (void)EngineOrdinal; (void)Cookies; (void)Capacity;
    *Count = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI ClaimNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    (void)Handle; (void)EngineOrdinal; (void)Claim;
    return STATUS_NO_MORE_ENTRIES;
}

static NTSTATUS APIENTRY DdiResetEngine(const HANDLE Context, DXGKARG_RESETENGINE *Reset)
{
    (void)Context;
    Device.ExecutionState = StateDuringReset;
    Reset->LastAbortedFenceId = ABORTED_FENCE;
    return STATUS_SUCCESS;
}

static VOID
Setup(PCSTR Name, ULONG Fence, LONG StateBefore)
{
    Case = Name;
    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(&Engine, sizeof(Engine));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Packet, sizeof(Packet));
    RtlZeroMemory(&Submission, sizeof(Submission));
    Retired = FALSE;
    RetireThrough = 0;
    Failed = 0;
    Completed = 0;
    CleanupsQueued = 0;
    EngineState = VidSchEngineRunning;
    Engine.Adapter = &Adapter;
    Engine.Scheduler = &Scheduler;
    KeInitializeSpinLock(&Engine.QueueLock);
    InitializeListHead(&Engine.ActivePacketList);
    KeInitializeEvent(&Engine.PreemptionCompletedEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Engine.CompletionEvent, NotificationEvent, FALSE);
    KeInitializeTimer(&Engine.TdrTimer);
    Device.Adapter = &Adapter;
    Device.ExecutionState = StateBefore;
    Submission.Adapter = &Adapter;
    Submission.SubmissionFenceId = Fence;
    Packet.OwnerEngine = &Engine;
    Packet.Device = &Device;
    Packet.SubmissionFenceId = Fence;
    Packet.ReferenceCount = 2;
    Packet.TrackerOwnsDmaBuffer = TRUE;
    Packet.TrackerReservation = &Submission;
    InsertTailList(&Engine.ActivePacketList, &Packet.ActiveEngineEntry);
    Adapter.NodeLastSubmittedFenceId[0] = ABORTED_FENCE;
    Adapter.NodeLastCompletedFenceId[0] = COMPLETED_FENCE;
    Adapter.NodeLastTerminalFenceId[0] = COMPLETED_FENCE;
    Adapter.NodeResetSubmittedFenceId[0] = 0;
    Scheduler.Engines = &Engine;
    Scheduler.EngineCount = 1;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    KeInitializeEvent(&Scheduler.EngineResetLock, SynchronizationEvent, TRUE);
}

static VOID
ResetWith(PCSTR Name, LONG StateBefore, LONG StateDuring, LONG StateAfter, BOOLEAN QueuedWorkCancelled)
{
    NTSTATUS Status;

    Setup(Name, ABORTED_FENCE, StateBefore);
    StateDuringReset = StateDuring;
    Status = VidSchResetEngine(&Adapter, 0, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the engine reset returns 0x%08X", Case, (unsigned)Status);
    HOST_CHECK_MSG(Retired, "%s: the aborted work is not retired", Case);
    HOST_CHECK_MSG(Failed == 1, "%s: the aborted submission is taken off the watched list %u times", Case, (unsigned)Failed);
    HOST_CHECK_MSG(Completed == 0, "%s: the aborted work is reported as completed", Case);
    HOST_CHECK_MSG(CleanupsQueued == 1, "%s: the aborted work is cleaned up %u times", Case, (unsigned)CleanupsQueued);
    HOST_CHECK_MSG(Device.ExecutionState == StateAfter, "%s: the device ends in state %ld", Case, (long)Device.ExecutionState);
    HOST_CHECK_MSG((Packet.CancelFaultedDevicePackets != 0) == QueuedWorkCancelled, "%s: the device's queued work is%s cancelled", Case, QueuedWorkCancelled ? " not" : "");
    HOST_CHECK_MSG(Packet.FaultCleanupStatus == STATUS_DEVICE_REMOVED, "%s: the aborted work ends with 0x%08X", Case, (unsigned)Packet.FaultCleanupStatus);
}

int main(void)
{
    BOOLEAN PagingAborted;

    Miniport.UseDodLayout = FALSE;
    Miniport.InitData.s.DxgkDdiResetEngine = DdiResetEngine;
    Adapter.NodeCount = 1;
    Adapter.MiniportContext = &Miniport;
    Adapter.VidSchContext = &Scheduler;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngine;
    Adapter.Mms2SchedulerInterface.SetEngineState = SetEngineState;
    Adapter.Mms2SchedulerInterface.ReadEngineState = ReadEngineState;
    Adapter.Mms2SchedulerInterface.NotifyCompletion = NotifyCompletion;
    Adapter.Mms2SchedulerInterface.DrainRetirements = DrainRetirements;
    Adapter.Mms2SchedulerInterface.ResetDispatched = ResetDispatched;
    Adapter.Mms2SchedulerInterface.ClaimNextPacket = ClaimNextPacket;

    ResetWith("a hung device", D3DKMT_DEVICEEXECUTION_HUNG, D3DKMT_DEVICEEXECUTION_HUNG, D3DKMT_DEVICEEXECUTION_HUNG, FALSE);
    ResetWith("a hung device closed during the reset", D3DKMT_DEVICEEXECUTION_HUNG, D3DKMT_DEVICEEXECUTION_STOPPED, D3DKMT_DEVICEEXECUTION_STOPPED, FALSE);
    ResetWith("a device closed before its work hung", D3DKMT_DEVICEEXECUTION_STOPPED, D3DKMT_DEVICEEXECUTION_STOPPED, D3DKMT_DEVICEEXECUTION_STOPPED, FALSE);
    ResetWith("a device that did not hang", D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_ACTIVE, D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT, TRUE);

    Setup("completed work of a closed device", COMPLETED_FENCE, D3DKMT_DEVICEEXECUTION_STOPPED);
    RetireThrough = COMPLETED_FENCE;
    (VOID)VidSchpDrainRetirementRecords(&Adapter);
    HOST_CHECK_MSG(Retired, "%s: the work is not retired", Case);
    HOST_CHECK_MSG(Failed == 0, "%s: the work is failed", Case);
    HOST_CHECK_MSG(Completed == 1, "%s: the work is completed %u times", Case, (unsigned)Completed);

    Setup("aborted paging work", ABORTED_FENCE, D3DKMT_DEVICEEXECUTION_ACTIVE);
    Packet.SubmitFlags = VIDSCH_SUBMITFLAG_PAGING;
    StateDuringReset = D3DKMT_DEVICEEXECUTION_ACTIVE;
    HOST_CHECK(VidSchResetEngine(&Adapter, 0, FALSE, &PagingAborted) == STATUS_SUCCESS);
    HOST_CHECK_MSG(PagingAborted, "%s: the caller is not told to reset the adapter", Case);
    HOST_CHECK_MSG(Device.ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE, "%s: the paging device is lost", Case);
    return HOST_CHECK_DONE();
}
