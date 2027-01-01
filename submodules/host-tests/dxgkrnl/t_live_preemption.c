/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the software DMA scheduler and preemption DDI with a deterministic miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
static NTSTATUS NTAPI WaitForObject(PVOID, KWAIT_REASON, KPROCESSOR_MODE, BOOLEAN, PLARGE_INTEGER);
#define KeWaitForSingleObject WaitForObject
#include "drivers/directx/dxgkrnl/vidsch.c"
#undef KeWaitForSingleObject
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
static ULONG Generation, LastAborted;
static PDXGKRNL_DEVICE ExpectedDevice;
static BOOLEAN HardwareDone[8];
static LONG Calls;
static BOOLEAN FixedSubmission, SubmissionBusy;
static BOOLEAN Immediate, PresentTarget, ReadyInSubmit;
static ULONG DeferredKicks;
static DXGKRNL_SUBMIT_DMA_BUFFER Tracker;
static ULONG TrackerCommits, TrackerRetired, Monitored[8];

static VOID Notify(ULONG Id, ULONG Preemption, BOOLEAN Drain);
static NTSTATUS (*DuringWait)(VOID);
static VOID (*SchedulerClassChange)(BOOLEAN Enter);
static BOOLEAN PhysicalPresent, PagingSubmission;

PDXGMMS2_ADAPTER_CONTEXT Dxgmms2ReferenceAdapterContext(DXGMMS2_ADAPTER_HANDLE Handle) { return (PDXGMMS2_ADAPTER_CONTEXT)Handle; }
VOID Dxgmms2DereferenceAdapterContext(PDXGMMS2_ADAPTER_CONTEXT Object) { (void)Object; }
BOOLEAN FASTCALL KeTestSpinLock(PKSPIN_LOCK Lock) { return !*Lock; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); ++Calls; return TRUE; }
BOOLEAN DxgkAcquireKmdCallForDispatch(PDXGKRNL_ADAPTER A) { return DxgkAcquireKmdCall(A); }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && Calls > 0); --Calls; }
VOID DxgkQueueEngineKick(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); ++DeferredKicks; }
VOID DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER A)
{
    HOST_CHECK(A == &Adapter && !AtDdi);
    ++AtDdi;
    if (SchedulerClassChange)
        SchedulerClassChange(TRUE);
}
VOID DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER A)
{
    HOST_CHECK(A == &Adapter && AtDdi == 1);
    if (SchedulerClassChange)
        SchedulerClassChange(FALSE);
    --AtDdi;
}
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { (void)Version; (void)Level; return TRUE; }
BOOLEAN DxgkGpuVaRootPageTableNeedsUpdate(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { (void)A; (void)P; (void)C; return FALSE; }
NTSTATUS DxgkGpuVaSetRootPageTable(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { (void)A; (void)P; (void)C; return STATUS_SUCCESS; }
LONG DxgkContextSchedulingPriority(PDXGKRNL_CONTEXT C) { return C->Device->PriorityClass; }
VOID DxgkContextOrderScheduleReferenced(PDXGKRNL_CONTEXT C) { (void)C; }
VOID NTAPI DxgkCommitTrackedDmaBuffer(PDXGKRNL_ADAPTER A, PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    HOST_CHECK(A == &Adapter && Entry == &Tracker && !TrackerCommits);
    HOST_CHECK(Entry->FenceIdentityOwned && Entry->SubmissionFenceId == Request + 1);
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
VOID DxgkDeviceWorkComplete(PDXGKRNL_DEVICE_WORK W)
{
    if (W)
        DxgkDeviceWorkCoreComplete(&W->CoreItem);
}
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

static VOID OnReset(VOID);
static NTSTATUS APIENTRY ResetEngine(HANDLE Handle, DXGKARG_RESETENGINE *Reset);

static VOID EnableTimeline(VOID);

static VOID StartNodes(ULONG Nodes)
{
    DXGMMS2_PRIORITY_INTERFACE Extended = {0};
    DXGMMS2_SCHEDULER_INTERFACE_V1 *Interface = &Extended.Scheduler;

    ExpectedDevice = &Devices[1];
    LastAborted = 0;
    RtlZeroMemory(&Provider, sizeof(Provider));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Engines, sizeof(Engines));
    RtlZeroMemory(&Tracker, sizeof(Tracker));
    RtlZeroMemory(Monitored, sizeof(Monitored));
    TrackerCommits = TrackerRetired = 0;
    PresentTarget = FALSE;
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

    Packet->Device = Contexts[Owner].Device ? Contexts[Owner].Device : &Devices[Owner];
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
    Packet->UnboundFence = !FixedSubmission;
    Packet->VirtualAddressing = !PhysicalPresent && !PagingSubmission;
    if (PagingSubmission)
        Packet->SubmitFlags = VIDSCH_SUBMITFLAG_PAGING;
    if (PhysicalPresent)
    {
        Packet->IsPresent = TRUE;
        Packet->SubmitFlags = VIDSCH_SUBMITFLAG_PRESENT;
    }
    Packet->DmaBufferGpuVa = Id;
    if (Id == 3 && PresentTarget)
    {
        EnableTimeline();
        Packet->FencePending = 1;
        Packet->IsPresent = TRUE;
        Packet->Tracked = TRUE;
        Packet->SubmitFlags = VIDSCH_SUBMITFLAG_PRESENT;
        Packet->TrackerReservation = &Tracker;
        Tracker.Adapter = &Adapter;
        Tracker.PresentPending = TRUE;
    }
    else
    {
        Packet->SubmissionFenceId = DxgkAllocateSubmissionFenceId(&Adapter);
        Packet->FenceIdentityReserved = TRUE;
        HOST_CHECK(Dxgmms2TimelineReserveFence(&Provider.Timeline, Generation, 0, Packet->SubmissionFenceId));
    }
    HOST_CHECK(VidSchpAdmitPacket(&Adapter, Packet, PagingSubmission ? DXGMMS2_SCHEDULER_ADMIT_PAGING : 0, &Fence) == STATUS_SUCCESS);
    if (Packet->FencePending)
    {
        HOST_CHECK(Packet->FenceIdentityReserved && !Packet->SubmissionFenceId && !Tracker.SubmissionFenceId);
        Packet->FencePending = 0;
    }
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

static VOID Begin(BOOLEAN Present)
{
    Start();
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    PresentTarget = Present;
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
    HOST_CHECK(TrackerCommits == PresentTarget && TrackerRetired == PresentTarget);
    HOST_CHECK(Provider.SchedulerCore.TotalPackets == 0);
    HOST_CHECK(Provider.Timeline.LiveIdentityCount == 0);
    HOST_CHECK(IsListEmpty(&Engines[0].ActivePacketList));
    HOST_CHECK(IsListEmpty(&Provider.SchedulerRetirementList));
    HOST_CHECK(!Adapter.WithdrawnDma.Next);
    HOST_CHECK(!Adapter.NodeStatistics[0].ActiveCount);
    HOST_CHECK(!Adapter.SystemNodeStatistics[0].ActiveCount);
    HOST_CHECK(!Adapter.VidSchActiveCalls && !Calls && !AtDdi);
}

static VOID CheckReplay(ULONG Prefix, ULONG Order, BOOLEAN Present)
{
    ULONG Id;

    Begin(Present);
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
    HOST_CHECK(Request == 3 && Packets[3].SubmissionFenceId == 4);
    Notify(3, 0, TRUE);
    HOST_CHECK(Success[3] == 1);
    HOST_CHECK(Adapter.NodeWithdrawnThrough[0] == 0);
    {
        static DXGKVMM_ALLOCATION Allocation;
        DXGKVMM_RETIRE_SNAPSHOT Snapshot = { .SubmittedEpoch = Adapter.SubmittedFenceIdentityEpoch };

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
    DXGKVMM_RETIRE_SNAPSHOT Snapshot = { .SubmittedEpoch = Adapter.SubmittedFenceIdentityEpoch };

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
    OnReset();
    Reset->LastAbortedFenceId = LastAborted ? LastAborted : Adapter.NodeLastCompletedFenceId[0];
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
        {
            VidSchpAcquireSubmissionOrder(&Adapter);
            /* Another thread is the one that holds it */
            SubmissionBusy = TRUE;
        }
        else
            Notify(1, 0, FALSE);
        HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[3]));
        HOST_CHECK(!Attempts);
        SubmissionBusy = FALSE;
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

static ULONG Resets, Recoveries, Waits, References, LateReplies;
static ULONG Newcomer, Mismatches;
static DXGKRNL_DEVICE_WORK Work[3];
static DXGK_DEVICE_WORK_MARKER Markers[3];
static ULONG Wakes[3];

static VOID NTAPI Wake(PVOID Context)
{
    ULONG Id = (PDXGKRNL_DEVICE_WORK)Context - Work;

    HOST_CHECK(Id == 1 || Id == 2);
    HOST_CHECK(HardwareDone[Id] && !Wakes[Id]);
    ++Wakes[Id];
}

ULONG vDbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, va_list Args)
{
    if (strstr(Format, "DMA_PREEMPTED"))
    {
        HOST_CHECK(Level == 0);
        ++Mismatches;
    }
    return 0;
}
static enum { Answer, Silent, Late, Expired, Finish, Cancel, Remove, Stopping, DelayedDpc, CancelTail } Response;

static VOID OnReset(VOID)
{
    ++Resets;
    if (Response == Late)
    {
        HOST_CHECK(VidSchpReadState(&Engines[0]) == VidSchEngineResetting);
        Notify(0, Request, TRUE);
        HOST_CHECK(!Engines[0].PreemptionInterruptPending);
        HOST_CHECK(!Engines[0].CompletedPreemptionFenceId);
        ++LateReplies;
    }
}

VOID DxgkKmtReportStuckIoctls(ULONGLONG Now) { (void)Now; }
BOOLEAN DxgkKmtIoctlsInFlight(VOID) { return FALSE; }

BOOLEAN DxgkReferenceDevice(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(Device == ExpectedDevice);
    ++References;
    return TRUE;
}

VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(Device == ExpectedDevice && References > 0);
    --References;
}

VOID DxgkDeviceCompleteHungRecovery(PDXGKRNL_ADAPTER A, PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(A == &Adapter && Device == &Devices[1] && References == 1);
    HOST_CHECK(Device->ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG);
    ++Recoveries;
    VidSchCancelDevicePackets(A, Device, STATUS_DEVICE_REMOVED);
}

static NTSTATUS NTAPI WaitForObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (SubmissionBusy && Object == &Adapter.SubmissionOrderMutex && Timeout && !Timeout->QuadPart)
        return STATUS_TIMEOUT;
    if (Object != &Engines[0].PreemptionCompletedEvent)
        return KeWaitForSingleObject(Object, Reason, Mode, Alertable, Timeout);
    HOST_CHECK(Timeout && Timeout->QuadPart == -20000000);
    if (!Timeout)
        return STATUS_INVALID_PARAMETER;
    HOST_CHECK(!Adapter.TdrDdiTimerArmed);
    HOST_CHECK(References == 1 && !Resets && !Recoveries);
    HOST_CHECK(Engines[0].PendingPreemptionFenceId == (LONG)Request);
    ++Waits;
    if (DuringWait)
        return DuringWait();
    if (Newcomer)
    {
        ULONG Before = Attempts;
        Admit(Newcomer, Newcomer, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
        HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[Newcomer]));
        HOST_CHECK(Attempts == Before);
    }
    if (Response == Silent || Response == Late || Response == Expired)
    {
        HostSetInterruptTime(KeQueryInterruptTime() - Timeout->QuadPart);
        return STATUS_TIMEOUT;
    }
    if (Response == Finish)
        Event(CompleteFirst);
    if (Response == CancelTail)
        VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
    if (Response == Cancel)
        Event(CancelRunning);
    if (Response == Remove)
        Event(RemoveDevice);
    HOST_CHECK(Terminal[1] == (Response == Finish));
    Mismatches = 0;
    Notify(0, Request + 1, TRUE);
    HOST_CHECK(Mismatches == 1);
    HOST_CHECK(Engines[0].PendingPreemptionFenceId == (LONG)Request);
    HostSetInterruptTime(KeQueryInterruptTime() - Timeout->QuadPart - 1);
    Notify(Response == Finish ? 1 : 0, Request, Response != DelayedDpc);
    if (Response == DelayedDpc)
    {
        HostSetInterruptTime(KeQueryInterruptTime() + 1);
        return STATUS_TIMEOUT;
    }
    HOST_CHECK(KeReadStateEvent(&Engines[0].PreemptionCompletedEvent));
    if (Response == Answer)
    {
        HOST_CHECK(Packets[1].WithdrawnFence != 0);
        HOST_CHECK(Provider.Timeline.LiveIdentityCount == Provider.SchedulerCore.TotalPackets);
        HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, LastFence));
    }
    return KeWaitForSingleObject(Object, Reason, Mode, Alertable, Timeout);
}

static NTSTATUS WaitForReply(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Engine, ULONG Fence, ULONG Delay)
{
    if (Response == Stopping)
    {
        HOST_CHECK(Engines[0].PendingPreemptionFenceId == (LONG)Request);
        Event(Stop);
    }
    NTSTATUS Status = VidSchWaitForPreemption(A, Node, Engine, Fence, Delay);
    if (Response == Expired)
        HOST_CHECK(Status == STATUS_TIMEOUT);
    return Status;
}

static NTSTATUS ResetWhileRunning(PDXGKRNL_ADAPTER A, ULONG Node, BOOLEAN Deadline, PBOOLEAN Paging)
{
    if (Response == Expired)
    {
        Notify(0, Request, TRUE);
        HOST_CHECK(!Engines[0].CompletedPreemptionFenceId);
    }
    HOST_CHECK(!A->VidSchStopping);
    if (!A->VidSchStopping)
        return VidSchResetEngine(A, Node, Deadline, Paging);
    ++Resets;
    return STATUS_SUCCESS;
}

#define VidSchResetEngine ResetWhileRunning
#include "drivers/directx/dxgkrnl/device_work_core.c"
#include "drivers/directx/dxgmms2/timeline.c"
__typeof__(DxgkAcquireKmdCall) AdapterAcquireKmdCall;
__typeof__(DxgkReleaseKmdCall) AdapterReleaseKmdCall;
__typeof__(DxgkBeginKmdExclusive) AdapterBeginKmdExclusive;
__typeof__(DxgkEndKmdExclusive) AdapterEndKmdExclusive;
__typeof__(DxgkIsSubmittedFenceIdentity) AdapterIsSubmittedFenceIdentity;
__typeof__(DxgkRetireCompletedDmaBuffers) AdapterRetireCompletedDmaBuffers;
#define VidSchWaitForPreemption WaitForReply
#define DxgkAcquireKmdCall AdapterAcquireKmdCall
#define DxgkAcquireKmdCallForDispatch AdapterAcquireKmdCallForDispatch
#define DxgkReleaseKmdCall AdapterReleaseKmdCall
#define DxgkQueueEngineKick AdapterQueueEngineKick
#define DxgkEnterSchedulerClass AdapterEnterSchedulerClass
#define DxgkLeaveSchedulerClass AdapterLeaveSchedulerClass
#define DxgkBeginKmdExclusive AdapterBeginKmdExclusive
#define DxgkEndKmdExclusive AdapterEndKmdExclusive
#define DxgkCommitTrackedDmaBuffer AdapterCommitTrackedDmaBuffer
#define DxgkRetireCompletedDmaBuffers AdapterRetireCompletedDmaBuffers
#define DxgkAllocateSubmissionFenceId AdapterAllocateSubmissionFenceId
#define DxgkIsSubmittedFenceIdentity AdapterIsSubmittedFenceIdentity
#define DxgkPublishSubmittedFence AdapterPublishSubmittedFence
#define DxgkNotifySubmissionFenceCompletion AdapterNotifySubmissionFenceCompletion
#define DxgkNotifySubmissionFenceTermination AdapterNotifySubmissionFenceTermination
#include "drivers/directx/dxgkrnl/adapter.c"

VOID DxgkPresentSubmissionsOpened(PDXGKRNL_ADAPTER Target) { }

static VOID EnableTimeline(VOID)
{
    Adapter.Mms2Timeline.TimelineHandle = &Provider.Timeline;
    Adapter.Mms2Timeline.Generation = Generation;
    Adapter.Mms2Timeline.ReserveFence = Dxgmms2ReserveFence;
    Adapter.Mms2Timeline.IsFencePublished = Dxgmms2IsFencePublished;
    Adapter.SubmittedFenceIdentityEpoch = 1;
    DxgkpPublishMms2TimelineCalls(&Adapter);
}

static VOID StartTimeout(ULONG Count)
{
    Start();
    Resets = Recoveries = Waits = References = LateReplies = Newcomer = 0;
    Response = Answer;
    Adapter.TdrTimerActive = 1;
    Adapter.SupportPerEngineTdr = TRUE;
    Adapter.TdrConfig.TdrLevel = DXGKP_TDR_LEVEL_RECOVER;
    Adapter.TdrConfig.TdrDebugMode = DXGKP_TDR_DEBUG_RECOVER_NO_PROMPT;
    Adapter.TdrConfig.TdrLimitCount = 5;
    Adapter.TdrConfig.TdrLimitTime = 60;
    EnableTimeline();
    KeInitializeMutex(&Adapter.Level3TransitionMutex, 0);
    KeInitializeSpinLock(&Adapter.TdrHistoryLock);
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    ExInitializeRundownProtection(&Adapter.RundownRef);
    ExInitializeWorkItem(&Adapter.TdrWorkItem, DxgkpTdrWorker, &Adapter);
    DxgkDeviceWorkCoreInitializeLedger(&Devices[1].WorkLedger, NULL);
    DxgkDeviceWorkCoreInitializeLedger(&Devices[2].WorkLedger, NULL);
    Devices[1].ExecutionState = Devices[2].ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    for (ULONG Id = 1; Id <= Count; ++Id)
    {
        Admit(Id, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
        Dispatch(Id);
    }
}

static VOID Tick(ULONGLONG Time, ULONG Expected)
{
    KIRQL OldIrql;

    HostSetInterruptTime(Time);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    DxgkpTdrDpcRoutine(NULL, &Adapter, NULL, NULL);
    KeLowerIrql(OldIrql);
    HOST_CHECK(HostQueuedWorkItems() == Expected);
}

static VOID Timeout(VOID)
{
    ULONGLONG StartTime = KeQueryInterruptTime();

    Tick(StartTime, 0);
    Tick(StartTime + 19999999, 0);
    Tick(StartTime + 20000000, 1);
    HOST_CHECK(Adapter.TdrWorkFence == Packets[1].SubmissionFenceId);
    HOST_CHECK(!Adapter.TdrWorkPreemption);
    HOST_CHECK(HostRunWorkItems() == 1 + (LastAborted != 0));
    HOST_CHECK(!References && !Adapter.TdrWorkQueued && !Adapter.TdrDdiTimerArmed);
}

static VOID CheckEndless(BOOLEAN WithPriority)
{
    StartTimeout(0);
    RtlZeroMemory(Wakes, sizeof(Wakes));
    for (ULONG Id = 1; Id <= 2; ++Id)
    {
        Admit(Id, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
        Packets[Id].DeviceWork = &Work[Id];
        DxgkDeviceWorkCoreInitializeItem(&Work[Id].CoreItem, &Devices[1].WorkLedger);
        HOST_CHECK(DxgkDeviceWorkCoreActivate(&Work[Id].CoreItem) == STATUS_SUCCESS);
        HOST_CHECK(DxgkDeviceWorkCorePlaceMarker(&Devices[1].WorkLedger, &Markers[Id], Wake, &Work[Id]));
        Dispatch(Id);
    }
    for (ULONG Round = 1; Round <= 4; ++Round)
    {
        ULONG Previous = LastFence;
        ULONG Before = Attempts;
        Newcomer = WithPriority ? Round + 2 : 0;
        Timeout();
        HOST_CHECK(Attempts == Before + 1 && Waits == Round);
        HOST_CHECK(!Resets && !Recoveries && !Adapter.TdrDetectedCount);
        HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
        HOST_CHECK(!Terminal[1] && !Terminal[2] && !Monitored[1]);
        HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, Previous));
        HOST_CHECK(!Engines[0].PendingPreemptionFenceId && !Engines[0].PriorityRequest);
        if (Resets || !Request)
            return;
        ULONG TimeoutRequest = Request;
        if (WithPriority)
        {
            BOOLEAN First = VidSchIsContextOrderPacketDispatchable(&Packets[Newcomer]);

            HOST_CHECK(First);
            if (!First)
                return;
            Dispatch(Newcomer);
            HOST_CHECK(LastFence > TimeoutRequest);
            Notify(Newcomer, 0, TRUE);
            HOST_CHECK(Success[Newcomer] == 1 && Attempts == Before + 1);
        }
        Dispatch(1);
        Dispatch(2);
        HOST_CHECK(Packets[1].SubmissionFenceId > TimeoutRequest);
        HOST_CHECK(Packets[2].SubmissionFenceId > Packets[1].SubmissionFenceId);
        HOST_CHECK(MemoryWait(1) == STATUS_IO_TIMEOUT && MemoryWait(2) == STATUS_IO_TIMEOUT);
        HOST_CHECK(!Wakes[1] && !Wakes[2]);
        HOST_CHECK(Runs[1] == Attempts + 1 && Runs[2] == Runs[1]);
        HOST_CHECK(!Terminal[1] && !Terminal[2] && !Monitored[1]);
    }
    Notify(1, 0, TRUE);
    HOST_CHECK(Wakes[1] == 1 && !Wakes[2]);
    HOST_CHECK(Success[1] == 1 && !Terminal[2] && Monitored[1] == 1);
    HOST_CHECK(MemoryWait(1) == STATUS_SUCCESS && MemoryWait(2) == STATUS_IO_TIMEOUT);
    Notify(2, 0, TRUE);
    HOST_CHECK(Success[2] == 1 && Monitored[1] == 2 && MemoryWait(2) == STATUS_SUCCESS);
    HOST_CHECK(Wakes[1] == 1 && Wakes[2] == 1);
    HOST_CHECK(DxgkDeviceWorkCoreIsEmpty(&Devices[1].WorkLedger));
    HOST_CHECK(IsListEmpty(&Devices[1].WorkLedger.MarkerList));
    End(WithPriority ? 6 : 2);
}

static VOID CheckTimeoutRace(ULONG Action)
{
    StartTimeout(1);
    Response = Action;
    Timeout();
    HOST_CHECK(Attempts == 1 && Waits == (Action != Stopping));
    if (Action == Silent || Action == Late || Action == Expired)
    {
        HOST_CHECK(KeQueryInterruptTime() == 40000100);
        HOST_CHECK(Resets == 1 && Recoveries == 1 && Adapter.TdrDetectedCount == 1);
        HOST_CHECK(LateReplies == (Action == Late));
        HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG);
        HOST_CHECK(Devices[2].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
    }
    else
    {
        HOST_CHECK(!Resets && !Recoveries && !Adapter.TdrDetectedCount);
        HOST_CHECK(Devices[1].ExecutionState == (Action == Remove ? D3DKMT_DEVICEEXECUTION_STOPPED : D3DKMT_DEVICEEXECUTION_ACTIVE));
        if (Resets)
            return;
        if (Action == DelayedDpc || Action == Answer)
        {
            KIRQL OldIrql;

            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            VidSchNotifyDpc(&Adapter);
            KeLowerIrql(OldIrql);
            HOST_CHECK(!Terminal[1]);
            Dispatch(1);
            HOST_CHECK(LastFence > Request && Runs[1] == 2);
            Notify(1, 0, TRUE);
        }
    }
    HOST_CHECK(!Engines[0].PendingPreemptionFenceId && !Engines[0].PriorityRequest);
    HOST_CHECK(Success[1] == (Action == Finish || Action == Answer || Action == DelayedDpc));
    End(1);
}

static VOID CheckCannotReplay(BOOLEAN Fixed)
{
    StartTimeout(0);
    Scheduler.PreemptionDisabled = Fixed;
    FixedSubmission = Fixed;
    Admit(1, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    FixedSubmission = FALSE;
    Dispatch(1);
    if (!Fixed)
    {
        Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
        Dispatch(2);
        HOST_CHECK(Dxgmms2TimelineReserveFence(&Provider.Timeline, Generation, 0, 5));
    }
    Timeout();
    HOST_CHECK(!Attempts && !Waits);
    HOST_CHECK(!Engines[0].PendingPreemptionFenceId && !Engines[0].PreemptionDdiState);
    HOST_CHECK(!Engines[0].PriorityRequest && Adapter.TdrDetectedCount == 1);
    HOST_CHECK(Resets == 1 && Recoveries == 1);
    HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_HUNG);
    if (!Fixed)
        HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, 5));
    End(Fixed ? 1 : 2);
}

static VOID CheckBusySubmission(VOID)
{
    StartTimeout(1);
    SubmissionBusy = TRUE;
    Timeout();
    SubmissionBusy = FALSE;
    HOST_CHECK(!Resets && !Recoveries && !Terminal[1] && !Attempts);
    HOST_CHECK(Devices[1].ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE);
    if (Resets || Attempts)
        return;
    Tick(KeQueryInterruptTime() + 1000000, 1);
    HOST_CHECK(Adapter.TdrWorkQueued);
    HOST_CHECK(Adapter.TdrWorkNode == 0 && Adapter.TdrWorkEngine == 0);
    HOST_CHECK(Adapter.TdrWorkFence == Packets[1].SubmissionFenceId);
    HOST_CHECK(!Adapter.TdrWorkPreemption);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(!References && !Adapter.TdrWorkQueued && !Adapter.TdrDdiTimerArmed);
    if (!Attempts)
        return;
    HOST_CHECK(!Resets && !Recoveries && Waits == 1 && Attempts == 1);
    if (Resets)
        return;
    Dispatch(1);
    HOST_CHECK(LastFence > Request);
    Notify(1, 0, TRUE);
    End(1);
}

static VOID CheckWaitingAtTimeout(VOID)
{
    StartTimeout(1);
    Admit(2, 1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Timeout();
    HOST_CHECK(!Resets && !Recoveries && Waits == 1);
    if (Resets)
        return;
    Dispatch(1);
    HOST_CHECK(LastFence > Request);
    Dispatch(2);
    HOST_CHECK(!Terminal[1] && !Terminal[2]);
    Notify(2, 0, TRUE);
    End(2);
}

static VOID CheckPriorityWon(VOID)
{
    StartTimeout(1);
    Tick(100, 0);
    Tick(20000100, 1);
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(&Packets[2]));
    HOST_CHECK(Attempts == 1 && Engines[0].PriorityRequest == Request);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(Attempts == 1 && !Waits && !Resets && !References);
    Notify(0, Request, TRUE);
    Dispatch(2);
    Notify(2, 0, TRUE);
    Dispatch(1);
    Notify(1, 0, TRUE);
    End(2);
}

static VOID CheckTimeoutNode(VOID)
{
    DXGMMS2_SCHEDULER_ADMIT_INFO_V1 Info = {0};
    DXGMMS2_SCHEDULER_CLAIM_V1 Claim = {0};
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;
    DXGMMS2_SCHEDULER_RETIREMENT_V1 Record;
    ULONG Node, Engine, Fence, Count;

    StartNodes(2);
    Info.NodeOrdinal = Info.EngineOrdinal = 1;
    Info.Size = sizeof(Info);
    Info.Version = DXGMMS2_SCHEDULER_VERSION_1;
    Info.PacketCookie = 1;
    Claim.Size = sizeof(Claim);
    Claim.Version = DXGMMS2_SCHEDULER_VERSION_1;
    HOST_CHECK(Sched->AdmitPacket(&Provider, &Info, &Fence) == STATUS_SUCCESS);
    HOST_CHECK(Sched->ClaimNextPacket(&Provider, 1, &Claim) == STATUS_SUCCESS);
    HOST_CHECK(Sched->PublishDispatch(&Provider, 1, Claim.ClaimToken) == STATUS_SUCCESS);
    HOST_CHECK(Sched->CompleteDispatch(&Provider, 1, Claim.ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(VidSchGetOldestKickedPacket(&Adapter, &Fence, &Node, &Engine));
    HOST_CHECK(Node == 1 && Engine == 0 && Fence == Claim.SubmissionFenceId);
    HOST_CHECK(Sched->NotifyCompletion(&Provider, 1, Fence) == STATUS_SUCCESS);
    HOST_CHECK(Sched->DrainRetirements(&Provider, &Record, 1, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 1 && Record.PacketCookie == Info.PacketCookie);
}

static VOID CheckCancelTail(VOID)
{
    StartTimeout(1);
    Admit(2, 2, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(2);
    Response = CancelTail;
    Timeout();
    HOST_CHECK(!Resets && Terminal[2] == 1 && !Success[2] && !Terminal[1]);
    if (Resets)
        return;
    Admit(3, 3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    if (Provider.SchedulerCore.TotalPackets != 2)
        return;
    Dispatch(1);
    Dispatch(3);
    Notify(3, 0, TRUE);
    End(3);
}

#ifndef DXGKRNL_TIMEOUT_TEST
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
    CheckCancelTail();
    CheckTimeoutNode();
    CheckBusySubmission();
    CheckWaitingAtTimeout();
    CheckPriorityWon();
    CheckCannotReplay(TRUE);
    CheckCannotReplay(FALSE);
    CheckEndless(FALSE);
    CheckEndless(TRUE);
    for (ULONG Action = Answer; Action <= DelayedDpc; ++Action)
        CheckTimeoutRace(Action);
    return HOST_CHECK_DONE();
}
#endif
