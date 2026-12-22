/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Work a reset took off an engine and that never runs again stops holding memory references
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define NODE_COUNT 10
#define HUNG_NODE 9

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[NODE_COUNT];
static ULONG States[NODE_COUNT];
static ULONG Pending[NODE_COUNT];
static ULONG Terminal[NODE_COUNT];
static ULONG NextFence = 200;
static int HungContext;
static ULONG LeftAfterCancel;
static BOOLEAN ResetFails;
static BOOLEAN FaultDuringReset;

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkBeginKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkEndKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ BOOLEAN Success) { (void)CallAdapter; (void)Success; }
VOID NTAPI DxgkEnterSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkLeaveSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
ULONG NTAPI DxgkAllocateSubmissionFenceId(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return NextFence++; }
VOID NTAPI DxgkpDisarmTdrDdiDeadline(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI KeFlushQueuedDpcs(VOID) { }
VOID NTAPI DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID DxgkpRequestAdapterTimeoutRecovery(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
BOOLEAN NTAPI DxgkIsSubmittedFenceIdentity(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ ULONG NodeOrdinal, _In_ ULONG SubmissionFenceId) { (void)CallAdapter; (void)NodeOrdinal; (void)SubmissionFenceId; return TRUE; }

static BOOLEAN NTAPI OldestDispatchedOnEngine(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, PULONG FenceId, PULONGLONG PacketCookie)
{
    (void)Handle; (void)EngineOrdinal;
    *FenceId = 0;
    *PacketCookie = 0;
    return FALSE;
}

VOID
NTAPI
DxgkNotifySubmissionFenceTermination(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_ ULONG NodeOrdinal,
    _In_ ULONG FenceId)
{
    HOST_CHECK_MSG(CallAdapter == &Adapter, "the fence ends on the reset adapter");
    if (NodeOrdinal < NODE_COUNT && FenceId != 0 && (Terminal[NodeOrdinal] == 0 || (LONG)(FenceId - Terminal[NodeOrdinal]) > 0))
    {
        Terminal[NodeOrdinal] = FenceId;
        Adapter.NodeLastTerminalFenceId[NodeOrdinal] = FenceId;
    }
}

static NTSTATUS NTAPI QueryEngine(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    (void)Handle;
    if (EngineOrdinal >= NODE_COUNT)
        return STATUS_INVALID_PARAMETER;
    Status->State = States[EngineOrdinal];
    Status->PendingPacketCount = Pending[EngineOrdinal];
    Status->LastSubmittedFenceId = 100;
    Status->LastCompletedFenceId = 90;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SetEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONG Expected, ULONG New, PULONG Previous)
{
    (void)Handle;
    if (EngineOrdinal >= NODE_COUNT)
        return STATUS_INVALID_PARAMETER;
    if (Previous != NULL)
        *Previous = States[EngineOrdinal];
    if (Expected != DXGMMS2_ENGINE_STATE_ANY && States[EngineOrdinal] != Expected)
        return STATUS_INVALID_DEVICE_STATE;
    States[EngineOrdinal] = New;
    return STATUS_SUCCESS;
}

static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal)
{
    (void)Handle;
    return EngineOrdinal < NODE_COUNT ? States[EngineOrdinal] : (ULONG)VidSchEngineError;
}

static NTSTATUS NTAPI NotifyCompletion(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONG FenceId)
{
    (void)Handle; (void)EngineOrdinal; (void)FenceId;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI DrainRetirements(DXGMMS2_SCHEDULER_HANDLE Handle, DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records, ULONG Capacity, PULONG Count)
{
    (void)Handle; (void)Records; (void)Capacity;
    *Count = 0;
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

static NTSTATUS NTAPI CancelOwnerPackets(DXGMMS2_SCHEDULER_HANDLE Handle, ULONGLONG OwnerCookie, NTSTATUS CancelStatus)
{
    (void)Handle; (void)CancelStatus;
    HOST_CHECK_MSG(OwnerCookie == (ULONGLONG)(ULONG_PTR)&HungContext, "the hung context's packets are cancelled");
    Pending[HUNG_NODE] = LeftAfterCancel;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY DdiResetEngine(const HANDLE Context, DXGKARG_RESETENGINE *Reset)
{
    (void)Context;
    HOST_CHECK_MSG(Reset->NodeOrdinal == HUNG_NODE, "only the hung engine is reset");
    if (FaultDuringReset)
    {
        Engines[HUNG_NODE].PageFaultInterruptData.InterruptType = DXGK_INTERRUPT_DMA_PAGE_FAULTED;
        Engines[HUNG_NODE].PageFaultInterruptData.DmaPageFaulted.FaultedFenceId = 98;
        Engines[HUNG_NODE].PageFaultInterruptData.DmaPageFaulted.NodeOrdinal = HUNG_NODE;
        Engines[HUNG_NODE].PageFaultInterruptData.DmaPageFaulted.PageFaultFlags = DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED;
        Engines[HUNG_NODE].PageFaultInterruptState = 2;
        VidSchpConsumePageFaultInterrupt(&Engines[HUNG_NODE]);
    }
    Reset->LastAbortedFenceId = 95;
    return ResetFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static VOID
Setup(_In_ ULONG QueuedAfterReset)
{
    ULONG Node;

    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(Engines, sizeof(Engines));
    RtlZeroMemory(Terminal, sizeof(Terminal));
    RtlZeroMemory(Pending, sizeof(Pending));
    RtlZeroMemory((PVOID)Adapter.NodeLastSubmittedFenceId, sizeof(Adapter.NodeLastSubmittedFenceId));
    RtlZeroMemory((PVOID)Adapter.NodeLastTerminalFenceId, sizeof(Adapter.NodeLastTerminalFenceId));
    RtlZeroMemory((PVOID)Adapter.NodeResetSubmittedFenceId, sizeof(Adapter.NodeResetSubmittedFenceId));
    ResetFails = FALSE;
    FaultDuringReset = FALSE;
    for (Node = 0; Node < NODE_COUNT; Node++)
    {
        States[Node] = VidSchEngineIdle;
        Engines[Node].Adapter = &Adapter;
        Engines[Node].Scheduler = &Scheduler;
        Engines[Node].SchedulerOrdinal = Node;
        KeInitializeSpinLock(&Engines[Node].QueueLock);
        InitializeListHead(&Engines[Node].ActivePacketList);
        KeInitializeEvent(&Engines[Node].PreemptionCompletedEvent, NotificationEvent, FALSE);
        KeInitializeEvent(&Engines[Node].CompletionEvent, NotificationEvent, FALSE);
        KeInitializeTimer(&Engines[Node].TdrTimer);
    }
    States[HUNG_NODE] = VidSchEngineRunning;
    Pending[HUNG_NODE] = QueuedAfterReset;
    Adapter.NodeLastSubmittedFenceId[HUNG_NODE] = 100;
    Scheduler.Engines = Engines;
    Scheduler.EngineCount = NODE_COUNT;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    KeInitializeEvent(&Scheduler.EngineResetLock, SynchronizationEvent, TRUE);
}

int main(void)
{
    NTSTATUS Status;
    ULONG Index;

    Miniport.UseDodLayout = FALSE;
    Miniport.InitData.s.DxgkDdiResetEngine = DdiResetEngine;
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
    Adapter.Mms2SchedulerInterface.CancelOwnerPackets = CancelOwnerPackets;
    Adapter.Mms2SchedulerInterface.GetOldestDispatchedOnEngine = OldestDispatchedOnEngine;

    Setup(5);
    LeftAfterCancel = 0;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset");
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "the aborted work ends with the reset");
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 100, "work the reset took off the engine ends once nothing of it is queued");
    HOST_CHECK_MSG(Terminal[0] == 0, "an engine that was not reset keeps its fences");

    Setup(0);
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset with nothing left queued");
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 100, "work the reset took off an empty engine ends with the reset");

    Setup(2);
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset with work queued");
    LeftAfterCancel = 1;
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "work the reset took off the engine still holds its references while some of it is queued");

    Setup(5);
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset before it hangs again");
    States[HUNG_NODE] = VidSchEngineRunning;
    ResetFails = TRUE;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "the second reset of the engine fails");
    HOST_CHECK_MSG(States[HUNG_NODE] == VidSchEngineError, "an engine whose reset failed is in error");
    LeftAfterCancel = 0;
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "work on an engine whose reset failed keeps its references");

    Setup(5);
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset before its work completes");
    DxgkNotifySubmissionFenceTermination(&Adapter, HUNG_NODE, 150);
    LeftAfterCancel = 1;
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Adapter.NodeResetSubmittedFenceId[HUNG_NODE] == 0, "work the hardware completed past is no longer tracked as taken off by the reset");
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 150, "the completed work stays ended");

    Setup(5);
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset before its work faults");
    Engines[HUNG_NODE].PageFaultInterruptData.InterruptType = DXGK_INTERRUPT_DMA_PAGE_FAULTED;
    Engines[HUNG_NODE].PageFaultInterruptData.DmaPageFaulted.FaultedFenceId = 101;
    Engines[HUNG_NODE].PageFaultInterruptData.DmaPageFaulted.NodeOrdinal = HUNG_NODE;
    Engines[HUNG_NODE].PageFaultInterruptData.DmaPageFaulted.PageFaultFlags = DXGK_PAGE_FAULT_ADAPTER_RESET_REQUIRED;
    Engines[HUNG_NODE].PageFaultInterruptState = 2;
    VidSchpConsumePageFaultInterrupt(&Engines[HUNG_NODE]);
    HOST_CHECK_MSG(Engines[HUNG_NODE].PageFaultInterruptState == 0, "the fault is consumed");
    LeftAfterCancel = 0;
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "work after a fault that needs an adapter reset keeps its references");

    Setup(5);
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset before its work is preempted");
    States[HUNG_NODE] = VidSchEnginePreempting;
    Engines[HUNG_NODE].PendingPreemptionFenceId = 102;
    Engines[HUNG_NODE].PreemptionInterruptPending = 1;
    VidSchpProcessCompletion(&Engines[HUNG_NODE]);
    HOST_CHECK_MSG(Engines[HUNG_NODE].PendingPreemptionFenceId == 0, "the preemption completes");
    LeftAfterCancel = 0;
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "preempted work keeps its references when it is cancelled");

    Setup(5);
    FaultDuringReset = TRUE;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset while its work faults");
    HOST_CHECK_MSG(Engines[HUNG_NODE].PageFaultInterruptState == 0, "the fault during the reset is consumed");
    LeftAfterCancel = 0;
    VidSchCancelContextPackets(&Adapter, (PDXGKRNL_CONTEXT)&HungContext, STATUS_DEVICE_REMOVED);
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "work after a fault during the reset that needs an adapter reset keeps its references");

    Setup(0);
    for (Index = 0; Index < NODE_COUNT; Index++)
        States[Index] = VidSchEngineSuspended;
    Scheduler.LifecycleState = VidSchSchedulerSuspended;
    Status = VidSchResetEngine(&Adapter, HUNG_NODE, FALSE, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the hung engine is reset while the scheduler is suspended");
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 95, "work the reset took off a suspended engine waits for the engine to be idle");
    Status = VidSchResumeScheduler(&Adapter);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the scheduler resumes");
    HOST_CHECK_MSG(States[HUNG_NODE] == VidSchEngineIdle, "the reset engine is idle after the resume");
    HOST_CHECK_MSG(Terminal[HUNG_NODE] == 100, "work the reset took off a suspended engine ends when the scheduler resumes");
    HOST_CHECK_MSG(Adapter.NodeResetSubmittedFenceId[HUNG_NODE] == 0, "the resumed engine no longer tracks work taken off by the reset");
    return HOST_CHECK_DONE();
}
