/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the software DMA scheduler and preemption DDI with a deterministic miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include "drivers/directx/dxgmms2/scheduler_core.c"
#include "drivers/directx/dxgmms2/timeline_core.c"
#include "drivers/directx/dxgmms2/scheduler.c"
#include "drivers/directx/dxgkrnl/node_stats_core.c"
#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGMMS2_ADAPTER_CONTEXT Provider;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[2];
static DXGKRNL_CONTEXT Contexts[8];
static DXGKRNL_DEVICE Devices[8];
static VIDSCH_DMA_PACKET Packets[8];
static ULONG Request, Attempts, Submitted, LastFence, AtDdi, Terminal[8], Success[8], Runs[8];
static ULONG Generation;
static BOOLEAN HardwareDone[8];
static LONG Calls;
static BOOLEAN Immediate, FixedTarget, ReadyInSubmit;
static ULONG DeferredKicks;
static DXGKRNL_SUBMIT_DMA_BUFFER Tracker;
static ULONG TrackerCommits, TrackerRetired, Monitored[8];

static VOID Notify(ULONG Id, ULONG Preemption, BOOLEAN Drain);

PDXGMMS2_ADAPTER_CONTEXT Dxgmms2ReferenceAdapterContext(DXGMMS2_ADAPTER_HANDLE Handle) { return (PDXGMMS2_ADAPTER_CONTEXT)Handle; }
VOID Dxgmms2DereferenceAdapterContext(PDXGMMS2_ADAPTER_CONTEXT Object) { (void)Object; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); ++Calls; return TRUE; }
BOOLEAN DxgkAcquireKmdCallForDispatch(PDXGKRNL_ADAPTER A) { return DxgkAcquireKmdCall(A); }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && Calls > 0); --Calls; }
VOID DxgkQueueEngineKick(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); ++DeferredKicks; }
VOID DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && !AtDdi); ++AtDdi; }
VOID DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && AtDdi == 1); --AtDdi; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { (void)Version; (void)Level; return TRUE; }
BOOLEAN DxgkGpuVaRootPageTableNeedsUpdate(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { (void)A; (void)P; (void)C; return FALSE; }
NTSTATUS DxgkGpuVaSetRootPageTable(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { (void)A; (void)P; (void)C; return STATUS_SUCCESS; }
LONG DxgkContextSchedulingPriority(PDXGKRNL_CONTEXT C) { return C->Device->PriorityClass; }
VOID DxgkContextOrderScheduleReferenced(PDXGKRNL_CONTEXT C) { (void)C; }
VOID NTAPI DxgkCommitTrackedDmaBuffer(PDXGKRNL_ADAPTER A, PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    HOST_CHECK(A == &Adapter && Entry == &Tracker && !TrackerCommits);
    HOST_CHECK(Entry->FenceIdentityOwned && Entry->SubmissionFenceId == 3);
    ++TrackerCommits;
}
VOID DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER A)
{
    if (TrackerCommits && !TrackerRetired && A->NodeLastCompletedFenceId[0] >= Tracker.SubmissionFenceId)
    {
        HOST_CHECK(HardwareDone[3]);
        HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, Tracker.SubmissionFenceId));
        ++TrackerRetired;
    }
}
VOID DxgkDeviceWorkComplete(PDXGKRNL_DEVICE_WORK W) { (void)W; }
VOID DxgkDeviceWorkCompleteWithStatus(PDXGKRNL_DEVICE_WORK W, NTSTATUS Status) { (void)W; HOST_CHECK(!NT_SUCCESS(Status)); }
ULONG DxgkAllocateSubmissionFenceId(PDXGKRNL_ADAPTER A) { (void)A; return Dxgmms2TimelineAllocateFence(&Provider.Timeline, Generation); }
BOOLEAN DxgkIsSubmittedFenceIdentity(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence)
{
    (void)A;
    return Dxgmms2TimelineIsFencePublished(&Provider.Timeline, Generation, Node, Fence);
}
VOID DxgkPublishSubmittedFence(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence)
{
    HOST_CHECK(!Node);
    if (Node)
        return;
    HOST_CHECK(Dxgmms2TimelinePublishFence(&Provider.Timeline, Generation, Node, Fence));
    A->NodeLastSubmittedFenceId[Node] = Fence;
}
NTSTATUS DxgkNotifySubmissionFenceCompletion(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence, BOOLEAN Preempted, DXGMMS2_FENCE_SNAPSHOT_V1 *Snapshot)
{
    NTSTATUS Status;

    HOST_CHECK(!Node);
    if (Node)
        return STATUS_INVALID_PARAMETER;
    Snapshot->Size = sizeof(*Snapshot);
    Snapshot->Version = DXGMMS2_SCHEDULER_TIMELINE_VERSION_1;
    Status = Dxgmms2TimelineNotifyFenceCompletion(&Provider.Timeline, Generation, Node, Fence, Preempted ? DXGMMS2_TIMELINE_NOTIFY_PREEMPTED : 0, Snapshot);
    HOST_CHECK(NT_SUCCESS(Status));
    HOST_CHECK(Snapshot->LastCompletedFence >= A->NodeLastCompletedFenceId[Node]);
    A->NodeLastCompletedFenceId[Node] = Snapshot->LastCompletedFence;
    A->NodeLastTerminalFenceId[Node] = Snapshot->LastCompletedFence;
    return Status;
}
VOID DxgkContextOrderCommitPacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status)
{
    HOST_CHECK(Status == STATUS_SUCCESS);
    Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_SUBMITTED;
}
VOID DxgkContextOrderCompletePacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status)
{
    ULONG Id = Packet - Packets;

    HOST_CHECK(Id < RTL_NUMBER_OF(Packets));
    HOST_CHECK(Terminal[Id] == 0);
    ++Terminal[Id];
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(HardwareDone[Id]);
        ULONG Owner = (PDXGKRNL_CONTEXT)Packet->Context - Contexts;

        HOST_CHECK(Monitored[Owner] < Id);
        Monitored[Owner] = Id;
        ++Success[Id];
    }
    if (Packet->FenceIdentityReserved)
        HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, Packet->SubmissionFenceId));
}
VOID DxgkContextOrderAbortPacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status)
{
    HOST_CHECK(!NT_SUCCESS(Status));
    DxgkContextOrderCompletePacket(Packet, Status);
}

static NTSTATUS APIENTRY Submit(HANDLE Handle, const DXGKARG_SUBMITCOMMANDVIRTUAL *Args)
{
    ULONG Id = (ULONG)Args->DmaBufferVirtualAddress;

    HOST_CHECK(Handle == &Adapter && AtDdi == 1);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(Id < RTL_NUMBER_OF(Packets));
    if (Id >= RTL_NUMBER_OF(Packets))
        return STATUS_INVALID_PARAMETER;
    HOST_CHECK(!Terminal[Id] && !HardwareDone[Id]);
    HOST_CHECK(Args->Flags.Resubmission == (Runs[Id] != 0));
    HOST_CHECK(Args->SubmissionFenceId > LastFence);
    HOST_CHECK(DxgkIsSubmittedFenceIdentity(&Adapter, 0, Args->SubmissionFenceId));
    LastFence = Args->SubmissionFenceId;
    ++Runs[Id];
    ++Submitted;
    if (Id == 2 && ReadyInSubmit)
    {
        ReadyInSubmit = FALSE;
        HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
        HOST_CHECK(!Attempts);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY Preempt(HANDLE Handle, const DXGKARG_PREEMPTCOMMAND *Args)
{
    HOST_CHECK(Handle == &Adapter && AtDdi == 1 && Calls > 0);
    HOST_CHECK(KeGetCurrentIrql() == (Adapter.SchedulingCaps.LowIrqlPreemptCommand ? PASSIVE_LEVEL : DISPATCH_LEVEL));
    HOST_CHECK(!Engines[0].QueueLock && !Provider.SchedulerLock);
    HOST_CHECK(!Args->NodeOrdinal && !Args->EngineOrdinal && !Args->Flags.Value);
    HOST_CHECK(Args->PreemptionFenceId && Args->PreemptionFenceId != LastFence);
    HOST_CHECK(VidSchpReadState(&Engines[0]) == VidSchEnginePreempting);
    Request = Args->PreemptionFenceId;
    ++Attempts;
    if (Immediate)
    {
        Notify(1, 0, TRUE);
        Notify(1, Request, TRUE);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY ResetEngine(HANDLE Handle, DXGKARG_RESETENGINE *Reset);

static VOID StartNodes(ULONG Nodes)
{
    DXGMMS2_PRIORITY_INTERFACE Extended = {0};
    DXGMMS2_SCHEDULER_INTERFACE_V1 *Interface = &Extended.Scheduler;

    RtlZeroMemory(&Provider, sizeof(Provider));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Engines, sizeof(Engines));
    RtlZeroMemory(&Tracker, sizeof(Tracker));
    RtlZeroMemory(Monitored, sizeof(Monitored));
    TrackerCommits = TrackerRetired = 0;
    FixedTarget = FALSE;
    DeferredKicks = 0;
    RtlZeroMemory(Devices, sizeof(Devices));
    RtlZeroMemory(Contexts, sizeof(Contexts));
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Devices); ++Index)
    {
        InitializeListHead(&Devices[Index].ContextListHead);
        ExInitializeFastMutex(&Devices[Index].DeviceMutex);
        InsertTailList(&Devices[Index].ContextListHead, &Contexts[Index].ContextListEntry);
    }
    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(Packets, sizeof(Packets));
    RtlZeroMemory(Runs, sizeof(Runs));
    RtlZeroMemory(Terminal, sizeof(Terminal));
    RtlZeroMemory(Success, sizeof(Success));
    RtlZeroMemory(HardwareDone, sizeof(HardwareDone));
    Request = Attempts = Submitted = LastFence = 0;
    HostSetInterruptTime(100);
    Provider.Signature = DXGMMS2_ADAPTER_SIGNATURE;
    Dxgmms2TimelineInitialize(&Provider.Timeline);
    HOST_CHECK(Dxgmms2TimelineStart(&Provider.Timeline, Nodes) == STATUS_SUCCESS);
    Generation = Provider.Timeline.Generation;
    Dxgmms2SchedulerInitializeContext(&Provider);
    HOST_CHECK(Dxgmms2SchedulerStartAdapter(&Provider, Nodes) == STATUS_SUCCESS);
    Interface->Size = sizeof(Extended);
    Interface->Version = DXGMMS2_SCHEDULER_VERSION_1;
    HOST_CHECK(Dxgmms2QuerySchedulerInterface((DXGMMS2_ADAPTER_HANDLE)&Provider, Interface) == STATUS_SUCCESS);
    HOST_CHECK(Interface->Size == sizeof(Extended) && Extended.BeginPreemption != NULL);
    Adapter.Mms2SchedulerInterface = *Interface;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Adapter;
    Adapter.NodeCount = Nodes;
    Adapter.VidSchContext = &Scheduler;
    Adapter.TdrCompletionNotificationsEnabled = 1;
    Adapter.SchedulingCaps.PreemptionAware = 1;
    Adapter.SchedulingCaps.MultiEngineAware = 1;
    Adapter.DriverCaps.Caps.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_PRIMITIVE_BOUNDARY;
    Adapter.DriverCaps.Caps.PreemptionCaps.ComputePreemptionGranularity = D3DKMDT_COMPUTE_PREEMPTION_DMA_BUFFER_BOUNDARY;
    Miniport.InitData.s.DxgkDdiSubmitCommandVirtual = Submit;
    Miniport.InitData.s.DxgkDdiPreemptCommand = Preempt;
    Miniport.InitData.s.DxgkDdiResetEngine = ResetEngine;
    KeInitializeEvent(&Engines[0].WorkersDrainedEvent, NotificationEvent, TRUE);
    KeInitializeMutex(&Adapter.SubmissionOrderMutex, 0);
    KeInitializeEvent(&Adapter.FenceProgressEvent, NotificationEvent, FALSE);
    Adapter.TdrConfig.TdrDelay = 2;
    Scheduler.PreemptionCaps = Adapter.DriverCaps.Caps.PreemptionCaps;
    Scheduler.BeginPreemption = Extended.BeginPreemption;
    Scheduler.Adapter = &Adapter;
    Scheduler.EngineCount = Nodes;
    Scheduler.Engines = Engines;
    Engines[1].Adapter = &Adapter;
    Engines[1].Scheduler = &Scheduler;
    Engines[1].SchedulerOrdinal = 1;
    InitializeListHead(&Engines[1].ActivePacketList);
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    KeInitializeEvent(&Scheduler.EngineResetLock, SynchronizationEvent, TRUE);
    KeInitializeTimer(&Engines[0].TdrTimer);
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    Engines[0].Adapter = &Adapter;
    Engines[0].Scheduler = &Scheduler;
    InitializeListHead(&Engines[0].ActivePacketList);
    KeInitializeEvent(&Engines[0].PreemptionCompletedEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Engines[0].CompletionEvent, SynchronizationEvent, FALSE);
}

static VOID Start(VOID)
{
    StartNodes(1);
}

static VOID Admit(ULONG Id, ULONG Owner, LONG Class)
{
    PVIDSCH_DMA_PACKET Packet = &Packets[Id];
    ULONG Fence;

    Packet->Device = &Devices[Owner];
    Packet->Device->PriorityClass = Class;
    Packet->Device->Adapter = &Adapter;
    Contexts[Owner].Device = Packet->Device;
    Packet->Context = &Contexts[Owner];
    Packet->ContextOrderOperation = (PVOID)Packet;
    Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    Packet->ContextOrderAbortStatus = STATUS_PENDING;
    Packet->ReferenceCount = 2;
    Packet->OwnerEngine = &Engines[0];
    InitializeListHead(&Packet->ActiveEngineEntry);
    Packet->UnboundFence = TRUE;
    Packet->VirtualAddressing = TRUE;
    Packet->DmaBufferGpuVa = Id;
    Packet->SubmissionFenceId = DxgkAllocateSubmissionFenceId(&Adapter);
    Packet->FenceIdentityReserved = TRUE;
    if (Id == 3 && FixedTarget)
    {
        Packet->UnboundFence = FALSE;
        Packet->IsPresent = TRUE;
        Packet->Tracked = TRUE;
        Packet->SubmitFlags = VIDSCH_SUBMITFLAG_PRESENT;
        Packet->TrackerReservation = &Tracker;
        Tracker.SubmissionFenceId = Packet->SubmissionFenceId;
    }
    HOST_CHECK(Dxgmms2TimelineReserveFence(&Provider.Timeline, Generation, 0, Packet->SubmissionFenceId));
    HOST_CHECK(VidSchpAdmitPacket(&Adapter, Packet, 0, &Fence) == STATUS_SUCCESS);
}

static VOID Dispatch(ULONG Id)
{
    PVIDSCH_DMA_PACKET Packet = &Packets[Id];
    ULONG Previous = Submitted;

    if (Packet->ContextOrderState == VIDSCH_CONTEXT_ORDER_SUBMITTED)
        HOST_CHECK(VidSchDispatchContextOrderPacketResubmission(Packet));
    else
    {
        HOST_CHECK(VidSchIsContextOrderPacketDispatchable(Packet));
        Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
        VidSchDispatchClaimedContextOrderPacket(Packet);
    }
    HOST_CHECK(Submitted == Previous + 1);
}

static VOID Notify(ULONG Id, ULONG Preemption, BOOLEAN Drain)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data = { .InterruptType = DXGK_INTERRUPT_DMA_COMPLETED };
    KIRQL OldIrql;
    ULONG Fence = Id ? Packets[Id].SubmissionFenceId : 0;
    ULONG Index;

    if (Preemption)
    {
        Data.InterruptType = DXGK_INTERRUPT_DMA_PREEMPTED;
        Data.DmaPreempted.PreemptionFenceId = Preemption;
        Data.DmaPreempted.LastCompletedFenceId = Fence;
    }
    else
    {
        Data.DmaCompleted.SubmissionFenceId = Fence;
    }
    if (!Preemption || Preemption == Request)
    {
        for (Index = 1; Index < RTL_NUMBER_OF(Packets); ++Index)
        {
            if (Packets[Index].Kicked && !Terminal[Index] && Packets[Index].SubmissionFenceId <= Fence &&
                !IsListEmpty(&Packets[Index].ActiveEngineEntry))
                HardwareDone[Index] = TRUE;
        }
    }
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    VidSchNotifyInterrupt(&Adapter, &Data);
    if (Drain)
        VidSchNotifyDpc(&Adapter);
    KeLowerIrql(OldIrql);
}

static VOID Begin(BOOLEAN Fixed)
{
    Start();
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    FixedTarget = Fixed;
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    HOST_CHECK(Request != 0 && Attempts == 1);
}

static VOID End(ULONG Count)
{
    ULONG Index;

    for (Index = 1; Index <= Count; ++Index)
    {
        HOST_CHECK(Terminal[Index] == 1);
        HOST_CHECK(Success[Index] == HardwareDone[Index]);
        HOST_CHECK(Packets[Index].ReferenceCount == 1);
        HOST_CHECK(!Packets[Index].ExecutionChargeStart);
    }
    HOST_CHECK(TrackerCommits == FixedTarget && TrackerRetired == FixedTarget);
    HOST_CHECK(Provider.SchedulerCore.TotalPackets == 0);
    HOST_CHECK(Provider.Timeline.LiveIdentityCount == 0);
    HOST_CHECK(IsListEmpty(&Engines[0].ActivePacketList));
    HOST_CHECK(IsListEmpty(&Provider.SchedulerRetirementList));
    HOST_CHECK(!Adapter.WithdrawnDma.Next);
    HOST_CHECK(!Adapter.NodeStatistics[0].ActiveCount);
    HOST_CHECK(!Adapter.SystemNodeStatistics[0].ActiveCount);
    HOST_CHECK(!Adapter.VidSchActiveCalls && !Calls && !AtDdi);
}

static VOID CheckReplay(ULONG Prefix, ULONG Order, BOOLEAN Fixed)
{
    ULONG Id;

    Begin(Fixed);
    if (!Request)
        return;
    if (Prefix && Order < 2)
        Notify(Prefix, 0, Order == 0);
    Notify(Prefix, Request, TRUE);
    HOST_CHECK(!Adapter.NodeStatistics[0].ActiveCount && !Adapter.NodeStatistics[0].BusySince);
    HOST_CHECK(!Adapter.SystemNodeStatistics[0].ActiveCount && !Adapter.SystemNodeStatistics[0].BusySince);
    HOST_CHECK(Adapter.NodeStatistics[0].PacketsRetired[VidSchpPacketType(&Packets[1])] == Prefix);
    HOST_CHECK(Adapter.NodeStatistics[0].PacketsPreempted[VidSchpPacketType(&Packets[1])] == 2 - Prefix);
    HOST_CHECK(!Engines[0].PriorityRequest);
    HOST_CHECK(Engines[0].CompletedPreemptionFenceId == (LONG)Request);
    HOST_CHECK(Engines[0].PendingPreemptionFenceId == 0);
    HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, 1));
    HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, 2));
    Dispatch(3);
    HOST_CHECK(Packets[3].SubmissionFenceId == 3);
    Notify(3, 0, TRUE);
    HOST_CHECK(Success[3] == 1);
    HOST_CHECK(Adapter.NodeWithdrawnThrough[0] == 0);
    {
        static DXGKVMM_ALLOCATION Allocation;
        DXGKVMM_RETIRE_SNAPSHOT Snapshot = {0};

        Snapshot.SubmittedFenceId[0] = 2;
        HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, &Allocation, 0, &Snapshot) == (Prefix == 2 ? STATUS_SUCCESS : STATUS_IO_TIMEOUT));
    }
    for (Id = 1; Id <= 2; ++Id)
    {
        HOST_CHECK(Success[Id] == (Id <= Prefix));
        if (Id > Prefix)
        {
            Dispatch(Id);
            HOST_CHECK(Runs[Id] == 2);
            HOST_CHECK(Adapter.NodeStatistics[0].ActiveCount == 1);
            HOST_CHECK(Adapter.SystemNodeStatistics[0].ActiveCount == 1);
            HOST_CHECK(Packets[Id].SubmissionFenceId > Packets[3].SubmissionFenceId);
            Notify(Id, 0, TRUE);
        }
        HOST_CHECK(Success[Id] == 1);
    }
    HOST_CHECK(Adapter.NodeStatistics[0].PacketsDispatched[VidSchpPacketType(&Packets[1])] == 3);
    HOST_CHECK(Adapter.NodeStatistics[0].PacketsRetired[VidSchpPacketType(&Packets[1])] == 3);
    End(3);
}

static VOID CheckCancellation(BOOLEAN Target, BOOLEAN Before)
{
    Begin(FALSE);
    if (Before)
        VidSchCancelContextPackets(&Adapter, &Contexts[Target ? 3 : 1], STATUS_DEVICE_REMOVED);
    Notify(0, Request, TRUE);
    if (!Before)
        VidSchCancelContextPackets(&Adapter, &Contexts[Target ? 3 : 1], STATUS_CANCELLED);
    if (!Target)
    {
        HOST_CHECK(Terminal[1] && Terminal[2]);
        Dispatch(3);
        Notify(3, 0, TRUE);
    }
    else
    {
        HOST_CHECK(Terminal[3] && !Runs[3]);
        Dispatch(1);
        Dispatch(2);
        Notify(2, 0, TRUE);
    }
    End(3);
}

static NTSTATUS MemoryWait(ULONG Submitted)
{
    static DXGKVMM_ALLOCATION Allocation;
    DXGKVMM_RETIRE_SNAPSHOT Snapshot = {0};

    Snapshot.SubmittedFenceId[0] = Submitted;
    return DxgkpVidMmWaitForAllocationReferences(&Adapter, &Allocation, 0, &Snapshot);
}

static VOID CheckRepeat(VOID)
{
    ULONG Id, Fence, Previous;

    Begin(FALSE);
    for (Id = 3; Id < 7 && Request; ++Id)
    {
        Previous = Request;
        Notify(Id == 3 ? 0 : Id - 1, Request, TRUE);
        HOST_CHECK(!Engines[0].PriorityRequest && !Engines[0].PendingPreemptionFenceId);
        HOST_CHECK(!Adapter.NodeStatistics[0].ActiveCount && !Adapter.NodeStatistics[0].BusySince);
        Dispatch(Id);
        Dispatch(1);
        Notify(Id, 0, TRUE);
        HOST_CHECK(Success[Id] == 1);
        Dispatch(2);
        HOST_CHECK(Runs[1] == Id - 1 && Runs[2] == Id - 1);
        HOST_CHECK(Packets[1].SubmissionFenceId > Packets[Id].SubmissionFenceId);
        HOST_CHECK(Packets[2].SubmissionFenceId > Packets[1].SubmissionFenceId);
        for (Fence = 1; Fence <= Packets[2].SubmissionFenceId; ++Fence)
            HOST_CHECK(MemoryWait(Fence) == STATUS_IO_TIMEOUT);
        HOST_CHECK(Attempts == Id - 2);
        if (Id == 6)
            break;
        Admit(Id + 1, Id + 1, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
        HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[Id + 1]));
        HOST_CHECK(Attempts == Id - 1 && Request != Previous);
        if (Attempts != Id - 1)
            return;
    }
    HOST_CHECK(Adapter.NodeStatistics[0].PreemptionsRequested == 4);
    HOST_CHECK(Adapter.NodeStatistics[0].PreemptionsCompleted == 4);
    Notify(1, 0, TRUE);
    HOST_CHECK(MemoryWait(1) == STATUS_SUCCESS);
    HOST_CHECK(MemoryWait(2) == STATUS_IO_TIMEOUT);
    Notify(2, 0, TRUE);
    HOST_CHECK(MemoryWait(2) == STATUS_SUCCESS);
    HOST_CHECK(MemoryWait(Packets[2].SubmissionFenceId) == STATUS_SUCCESS);
    End(6);
}

static VOID CheckWaiting(VOID)
{
    Begin(FALSE);
    Notify(0, Request, TRUE);
    Admit(4, 4, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[4]));
    Dispatch(3);
    Dispatch(1);
    HOST_CHECK(Attempts == 1);
    Notify(3, 0, TRUE);
    Dispatch(2);
    HOST_CHECK(Attempts == 2);
    if (Attempts != 2)
        return;
    Notify(3, Request, TRUE);
    Dispatch(4);
    Dispatch(1);
    Notify(4, 0, TRUE);
    Dispatch(2);
    HOST_CHECK(Runs[1] == 3 && Runs[2] == 3);
    Notify(2, 0, TRUE);
    End(4);
}

static NTSTATUS APIENTRY ResetEngine(HANDLE Handle, DXGKARG_RESETENGINE *Reset)
{
    HOST_CHECK(Handle == &Adapter && !Reset->NodeOrdinal && !Reset->EngineOrdinal);
    Reset->LastAbortedFenceId = Adapter.NodeLastCompletedFenceId[0];
    return STATUS_SUCCESS;
}

VOID DxgkBeginKmdExclusive(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && !Calls); }
VOID DxgkEndKmdExclusive(PDXGKRNL_ADAPTER A, BOOLEAN Success) { HOST_CHECK(A == &Adapter && Success); }
VOID DxgkNotifySubmissionFenceTermination(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence)
{
    HOST_CHECK(Node == 0);
    if (A->NodeLastTerminalFenceId[Node] < Fence)
        A->NodeLastTerminalFenceId[Node] = Fence;
}
BOOLEAN DxgkReferenceContext(PDXGKRNL_CONTEXT C) { ++C->ReferenceCount; return TRUE; }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT C) { --C->ReferenceCount; }

enum EVENT
{
    CompleteFirst,
    CompleteBoth,
    Combined,
    Reply,
    WrongReply,
    CancelTarget,
    CancelRunning,
    RemoveDevice,
    ResetNode,
    ResetAdapter,
    Stop,
    Expire,
    EventCount
};

static VOID Event(enum EVENT Action)
{
    ULONG Id, Fence;
    BOOLEAN Pending = Engines[0].PendingPreemptionFenceId != 0;

    if (!Scheduler.Initialized || Scheduler.LifecycleState != VidSchSchedulerRunning)
    {
        if (Action == Reply)
            Notify(0, Request, TRUE);
        return;
    }
    switch (Action)
    {
        case CompleteFirst:
        case CompleteBoth:
            Id = Action == CompleteBoth ? 2 : 1;
            if (Pending && !Terminal[Id])
                Notify(Id, 0, TRUE);
            break;
        case Combined:
            if (Pending && !Terminal[1])
                Notify(1, 0, FALSE);
            Notify(HardwareDone[2] ? 2 : HardwareDone[1] ? 1 : 0, Request, TRUE);
            break;
        case Reply:
            Notify(HardwareDone[2] ? 2 : HardwareDone[1] ? 1 : 0, Request, TRUE);
            break;
        case WrongReply:
            Notify(0, Request + 1, TRUE);
            HOST_CHECK(Pending == (Engines[0].PendingPreemptionFenceId != 0));
            break;
        case CancelTarget:
        case CancelRunning:
            VidSchCancelContextPackets(&Adapter, &Contexts[Action == CancelTarget ? 3 : 1], STATUS_CANCELLED);
            break;
        case RemoveDevice:
            Devices[1].ExecutionState = D3DKMT_DEVICEEXECUTION_STOPPED;
            VidSchCancelDevicePackets(&Adapter, &Devices[1], STATUS_DEVICE_REMOVED);
            HOST_CHECK(Contexts[1].ReferenceCount == 0);
            break;
        case ResetNode:
            HOST_CHECK(VidSchResetEngine(&Adapter, 0, FALSE, NULL) == STATUS_SUCCESS);
            break;
        case ResetAdapter:
            HOST_CHECK(VidSchPrepareAdapterReset(&Adapter) == STATUS_SUCCESS);
            VidSchCompleteAdapterReset(&Adapter, TRUE);
            break;
        case Stop:
            VidSchPrepareForStop(&Adapter);
            VidSchAbortAllPackets(&Adapter, STATUS_DEVICE_REMOVED);
            break;
        case EventCount:
            HOST_CHECK(FALSE);
            break;
        case Expire:
            HOST_CHECK(VidSchQueryPriorityRequest(&Adapter, 0, 20000099, &Id, &Fence) == (Pending ? STATUS_PENDING : STATUS_NOT_FOUND));
            HOST_CHECK(VidSchQueryPriorityRequest(&Adapter, 0, 20000100, &Id, &Fence) == (Pending ? STATUS_IO_TIMEOUT : STATUS_NOT_FOUND));
            if (Pending)
            {
                HOST_CHECK(Id == Request);
                HOST_CHECK(Fence == (Terminal[2] ? 0 : Terminal[1] ? 2 : 1));
            }
            break;
    }
}

static VOID CheckPair(ULONG First, ULONG Second)
{
    ULONG Iteration;

    Begin(FALSE);
    Event(First);
    Event(Second);
    if (Scheduler.Initialized && Scheduler.LifecycleState == VidSchSchedulerRunning)
    {
        if (Engines[0].PendingPreemptionFenceId)
            Event(Reply);
        for (Iteration = 0; Iteration < 3 && Provider.SchedulerCore.TotalPackets; ++Iteration)
        {
            PLIST_ENTRY Head = Provider.SchedulerCore.Engines[0].RunQueue.Flink;
            PDXGMMS2_SCHED_PACKET Packet = CONTAINING_RECORD(Head, DXGMMS2_SCHED_PACKET, Entry);
            ULONG Id = VidSchpPacketFromCookie(Packet->PacketCookie) - Packets;

            HOST_CHECK(!Terminal[Id]);
            HOST_CHECK(Id != 2 || Terminal[1]);
            Dispatch(Id);
            Notify(Id, 0, TRUE);
        }
    }
    HOST_CHECK(Attempts == 1);
    HOST_CHECK(!Engines[0].PendingPreemptionFenceId);
    HOST_CHECK(!Engines[0].PriorityRequest);
    End(3);
}

static VOID CheckArrival(VOID)
{
    PVIDSCH_ENGINE Slot = NULL;
    PVIDSCH_DMA_PACKET Packet = NULL;

    Begin(FALSE);
    HOST_CHECK(VidSchpPrepareSubmit(&Adapter, 0, 0, TRUE, &Slot, &Packet) == STATUS_SUCCESS);
    if (Packet)
    {
        HOST_CHECK(Slot == &Engines[0] && Packet->OwnerEngine == Slot);
        ExFreePoolWithTag(Packet, TAG_VIDSCH);
    }
    Admit(4, 4, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[4]));
    Notify(0, Request, TRUE);
    Dispatch(3);
    Dispatch(1);
    Notify(1, 0, TRUE);
    HOST_CHECK(Attempts == 1);
    Dispatch(2);
    HOST_CHECK(Attempts == 2);
    if (Attempts == 2)
        Notify(1, Request, TRUE);
    Dispatch(4);
    if (Attempts == 2)
        Dispatch(2);
    HOST_CHECK(Runs[1] == 2 && Runs[2] == 3);
    Notify(4, 0, TRUE);
    Notify(2, 0, TRUE);
    End(4);
}

static VOID CheckRollback(VOID)
{
    Start();
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(Dxgmms2TimelineReserveFence(&Provider.Timeline, Generation, 0, 5));
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
    HOST_CHECK(!Attempts && Provider.Timeline.LiveIdentityCount == 4);
    HOST_CHECK(Provider.Timeline.NextFenceId == 3);
    HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, 5));
    Notify(2, 0, TRUE);
    Dispatch(3);
    Notify(3, 0, TRUE);
    End(3);
}

static VOID CheckImmediate(VOID)
{
    ULONG Id;

    Start();
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Admit(4, 4, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    Immediate = TRUE;
    HOST_CHECK(VidSchIsContextOrderPacketDispatchable(&Packets[4]));
    Immediate = FALSE;
    HOST_CHECK(Success[1] && !Success[2]);
    HOST_CHECK(!Engines[0].PendingPreemptionFenceId && !Engines[0].PreemptionDdiState);
    Dispatch(4);
    Notify(4, 0, TRUE);
    for (Id = 2; Id <= 3; ++Id)
    {
        Dispatch(Id);
        Notify(Id, 0, TRUE);
    }
    HOST_CHECK(Runs[1] == 1 && Runs[2] == 2 && Attempts == 1);
    End(4);
}

static VOID CheckDeferred(ULONG Window)
{
    KIRQL OldIrql;

    Start();
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    ReadyInSubmit = Window == 0;
    Dispatch(2);
    if (Window)
    {
        if (Window == 1)
            VidSchpAcquireSubmissionOrder(&Adapter);
        else
            Notify(1, 0, FALSE);
        HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
        HOST_CHECK(!Attempts);
        if (Window == 1)
            VidSchpReleaseSubmissionOrder(&Adapter);
        else
        {
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            VidSchNotifyDpc(&Adapter);
            KeLowerIrql(OldIrql);
        }
        HOST_CHECK(DeferredKicks == 1);
        if (DeferredKicks)
            VidSchKickEngines(&Adapter);
    }
    HOST_CHECK(Attempts == 1);
    if (!Attempts)
        return;
    Notify(1, Request, TRUE);
    Dispatch(3);
    Notify(3, 0, TRUE);
    Dispatch(2);
    Notify(2, 0, TRUE);
    End(3);
}

static VOID CheckNode(VOID)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data = { .InterruptType = DXGK_INTERRUPT_DMA_PREEMPTED };
    KIRQL OldIrql;

    StartNodes(2);
    Adapter.SchedulingCaps.LowIrqlPreemptCommand = TRUE;
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[2]));
    HOST_CHECK(Attempts == 1 && Request);
    Data.DmaPreempted.PreemptionFenceId = Request;
    Data.DmaPreempted.NodeOrdinal = 1;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    VidSchNotifyInterrupt(&Adapter, &Data);
    VidSchNotifyDpc(&Adapter);
    KeLowerIrql(OldIrql);
    HOST_CHECK(Engines[0].PriorityRequest == Request && !Engines[1].PreemptionInterruptPending);
    HOST_CHECK(!Terminal[1] && !Terminal[2]);
    Notify(0, Request, TRUE);
    Dispatch(2);
    Notify(2, 0, TRUE);
    Dispatch(1);
    Notify(1, 0, TRUE);
    End(2);
}

int main(void)
{
    ULONG Prefix, Order;

    for (Prefix = 0; Prefix <= 2; ++Prefix)
        for (Order = 0; Order < 3; ++Order)
        {
            CheckReplay(Prefix, Order, FALSE);
            CheckReplay(Prefix, Order, TRUE);
        }
    CheckCancellation(FALSE, FALSE);
    CheckCancellation(TRUE, FALSE);
    CheckCancellation(FALSE, TRUE);
    CheckCancellation(TRUE, TRUE);
    CheckRepeat();
    CheckWaiting();
    CheckArrival();
    CheckRollback();
    CheckImmediate();
    CheckNode();
    for (ULONG Window = 0; Window < 3; ++Window)
        CheckDeferred(Window);
    for (ULONG First = 0; First < EventCount; ++First)
        for (ULONG Second = 0; Second < EventCount; ++Second)
            if (First != Second)
                CheckPair(First, Second);
    return HOST_CHECK_DONE();
}
