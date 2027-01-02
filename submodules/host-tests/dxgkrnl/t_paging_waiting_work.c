/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paging work runs while the commands queued before it wait for a fence that only it can signal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include "drivers/directx/dxgmms2/scheduler_core.c"
#include "drivers/directx/dxgmms2/timeline_core.c"
#include "drivers/directx/dxgmms2/scheduler.c"
#include "drivers/directx/dxgkrnl/node_stats_core.c"
#include <hostrt.h>

#define PAGING_BUFFERS 4
#define CLIENTS 4

typedef struct _PAGING_JOB
{
    DXGKRNL_DMA_BUFFER Buffer;
    DXGKRNL_SUBMIT_DMA_BUFFER Tracker;
    ULONG Commands[16];
    ULONG Patched, Cleaned, Ran, Stamped, Cancelled, Committed;
    ULONG PatchFence, RunFence, ReturnedFence, StampFence;
} PAGING_JOB, *PPAGING_JOB;

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGMMS2_ADAPTER_CONTEXT Provider;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engine;
static DXGKRNL_CONTEXT Contexts[CLIENTS];
static DXGKRNL_DEVICE Devices[CLIENTS];
static VIDSCH_DMA_PACKET Clients[CLIENTS];
static ULONG ClientFence[CLIENTS];
static PAGING_JOB Jobs[PAGING_BUFFERS];
static ULONG Generation, LastFence, Submitted, AtDdi;
static LONG Calls, FlushMaps;
static PWORK_QUEUE_ITEM Work[16];
static ULONG WorkCount;
static BOOLEAN KickInPatch, AbortInPatch, FlushFails;
static NTSTATUS PatchStatus;
static ULONG CompleteInWait, RunInWait, EndInWait, Timeouts, AdapterKicks;
static BOOLEAN LateInWait;

VOID DxgkContextOrderKickAdapter(PDXGKRNL_ADAPTER Target) { AdapterKicks++; }

static PPAGING_JOB JobOf(CONST VOID *Address)
{
    ULONG Index = (ULONG)(((ULONG_PTR)Address - (ULONG_PTR)Jobs) / sizeof(Jobs[0]));

    HOST_CHECK(Index < RTL_NUMBER_OF(Jobs));
    return &Jobs[Index];
}

PDXGMMS2_ADAPTER_CONTEXT Dxgmms2ReferenceAdapterContext(DXGMMS2_ADAPTER_HANDLE Handle) { return (PDXGMMS2_ADAPTER_CONTEXT)Handle; }
VOID Dxgmms2DereferenceAdapterContext(PDXGMMS2_ADAPTER_CONTEXT Object) { (void)Object; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); if (Adapter.KmdCallsBlocked) return FALSE; ++Calls; return TRUE; }
BOOLEAN DxgkAcquireKmdCallForDispatch(PDXGKRNL_ADAPTER A) { return DxgkAcquireKmdCall(A); }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && Calls > 0); --Calls; }
VOID DxgkQueueEngineKick(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter); }
VOID DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && !AtDdi); ++AtDdi; }
VOID DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER A) { HOST_CHECK(A == &Adapter && AtDdi == 1); --AtDdi; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { (void)Version; (void)Level; return TRUE; }
BOOLEAN DxgkGpuVaRootPageTableNeedsUpdate(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { (void)A; (void)P; (void)C; return FALSE; }
NTSTATUS DxgkGpuVaSetRootPageTable(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { (void)A; (void)P; (void)C; return STATUS_SUCCESS; }
LONG DxgkContextSchedulingPriority(PDXGKRNL_CONTEXT C) { (void)C; return 0; }
VOID DxgkContextOrderScheduleReferenced(PDXGKRNL_CONTEXT C) { (void)C; }
VOID DxgkContextOrderCommitPacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status) { HOST_CHECK(Status == STATUS_SUCCESS); Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_SUBMITTED; }
static VOID ReleaseClient(PVIDSCH_DMA_PACKET Packet)
{
    if (Packet->ContextOrderOperation && Packet->FenceIdentityReserved)
        HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, Packet->SubmissionFenceId));
}
VOID DxgkContextOrderCompletePacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status) { HOST_CHECK(NT_SUCCESS(Status)); ReleaseClient(Packet); }
VOID DxgkContextOrderAbortPacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status) { HOST_CHECK(!NT_SUCCESS(Status)); ReleaseClient(Packet); }
VOID ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Type)
{
    (void)Type;
    HOST_CHECK(WorkCount < RTL_NUMBER_OF(Work));
    if (WorkCount < RTL_NUMBER_OF(Work))
        Work[WorkCount++] = Item;
}
VOID DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER A) { (void)A; }
VOID DxgkDeviceWorkComplete(PDXGKRNL_DEVICE_WORK W) { (void)W; }
VOID DxgkDeviceWorkCompleteWithStatus(PDXGKRNL_DEVICE_WORK W, NTSTATUS Status) { (void)W; (void)Status; }
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK W) { (void)W; }
VOID DxgPresentTracePacket(ULONG Pid, ULONG Node, ULONG Fence, DPT_SCOPE Queue, DPT_SCOPE Dispatch, BOOLEAN Complete, ULONGLONG Visit, ULONGLONG Claim, ULONGLONG RootTicks) { (void)Pid; (void)Node; (void)Fence; (void)Queue; (void)Dispatch; (void)Complete; (void)Visit; (void)Claim; (void)RootTicks; }

ULONG DxgkAllocateSubmissionFenceId(PDXGKRNL_ADAPTER A) { (void)A; return Dxgmms2TimelineAllocateFence(&Provider.Timeline, Generation); }
BOOLEAN DxgkReserveSubmissionFenceIdentity(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence, PULONG Epoch)
{
    (void)A;
    *Epoch = 1;
    return Dxgmms2TimelineReserveFence(&Provider.Timeline, Generation, Node, Fence);
}
VOID DxgkReleaseSubmittedFenceIdentity(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence, ULONG Epoch)
{
    (void)A;
    HOST_CHECK(Epoch == 1);
    HOST_CHECK_MSG(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, Node, Fence), "fence %u was released by its packet but is not its own", (unsigned)Fence);
}
BOOLEAN DxgkIsSubmittedFenceIdentity(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence) { (void)A; return Dxgmms2TimelineIsFencePublished(&Provider.Timeline, Generation, Node, Fence); }
VOID DxgkPublishSubmittedFence(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence)
{
    HOST_CHECK(Dxgmms2TimelinePublishFence(&Provider.Timeline, Generation, Node, Fence));
    A->NodeLastSubmittedFenceId[Node] = Fence;
}
NTSTATUS DxgkNotifySubmissionFenceCompletion(PDXGKRNL_ADAPTER A, ULONG Node, ULONG Fence, BOOLEAN Preempted, DXGMMS2_FENCE_SNAPSHOT_V1 *Snapshot)
{
    Snapshot->Size = sizeof(*Snapshot);
    Snapshot->Version = DXGMMS2_SCHEDULER_TIMELINE_VERSION_1;
    HOST_CHECK(!Preempted);
    HOST_CHECK(NT_SUCCESS(Dxgmms2TimelineNotifyFenceCompletion(&Provider.Timeline, Generation, Node, Fence, 0, Snapshot)));
    A->NodeLastCompletedFenceId[Node] = A->NodeLastTerminalFenceId[Node] = Snapshot->LastCompletedFence;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkPrepareTrackedDmaBuffer(PDXGKRNL_ADAPTER A, CONST DXGKRNL_TRACK_DMA_ARGS *Args, PDXGKRNL_SUBMIT_DMA_BUFFER *Entry)
{
    PPAGING_JOB Job = JobOf(Args->DmaBuffer);

    HOST_CHECK(A == &Adapter && Args->MemoryWork == !Miniport.InitData.s.DxgkDdiSubmitCommand);
    *Entry = &Job->Tracker;
    return STATUS_SUCCESS;
}
NTSTATUS DxgkActivateTrackedDmaBuffer(PDXGKRNL_SUBMIT_DMA_BUFFER Entry) { (void)Entry; return STATUS_SUCCESS; }
VOID DxgkAdoptTrackedDmaBuffer(PDXGKRNL_SUBMIT_DMA_BUFFER Entry) { (void)Entry; }
VOID DxgkReturnAdoptedTrackedDmaBufferDeviceWork(PDXGKRNL_SUBMIT_DMA_BUFFER Entry) { (void)Entry; }
VOID DxgkCancelTrackedDmaBuffer(PDXGKRNL_SUBMIT_DMA_BUFFER Entry) { ++JobOf(Entry)->Cancelled; }
VOID DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER Buffer) { HOST_CHECK(JobOf(Buffer)->Cancelled == 1); }
VOID DxgkStampTrackedDmaBufferReferences(PDXGKRNL_ADAPTER A, PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    PPAGING_JOB Job = JobOf(Entry);

    (void)A;
    ++Job->Stamped;
    Job->StampFence = Entry->SubmissionFenceId;
}
VOID DxgkCommitTrackedDmaBuffer(PDXGKRNL_ADAPTER A, PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    PPAGING_JOB Job = JobOf(Entry);

    (void)A;
    ++Job->Committed;
    HOST_CHECK(Entry->FenceIdentityOwned && Entry->SubmissionFenceId == Job->RunFence);
}

static VOID Clean(PDXGKRNL_DMA_BUFFER Buffer)
{
    PPAGING_JOB Job = JobOf(Buffer);

    HOST_CHECK(Job->Ran + 1 == Job->Patched);
    HOST_CHECK(Job->Patched);
    ++Job->Cleaned;
}
NTSTATUS DxgkFlushDmaBufferForSubmission(PDXGKRNL_DMA_BUFFER Buffer)
{
    if (FlushFails)
        return STATUS_INSUFFICIENT_RESOURCES;
    Clean(Buffer);
    return STATUS_SUCCESS;
}
NTSTATUS DxgkDescribeDmaBufferForFlush(PDXGKRNL_DMA_BUFFER Buffer, PMDL *Mdl)
{
    if (FlushFails)
        return STATUS_INSUFFICIENT_RESOURCES;
    ++FlushMaps;
    *Mdl = (PMDL)Buffer;
    return STATUS_SUCCESS;
}
VOID DxgkFlushDescribedDmaBuffer(PMDL Mdl) { --FlushMaps; Clean((PDXGKRNL_DMA_BUFFER)Mdl); }
VOID DxgkReleaseDescribedDmaBuffer(PMDL Mdl) { if (Mdl) --FlushMaps; }

static NTSTATUS APIENTRY Patch(HANDLE Handle, const DXGKARG_PATCH *Args)
{
    PPAGING_JOB Job = JobOf(Args->pDmaBuffer);

    HOST_CHECK(Handle == &Adapter && AtDdi == 1 && Calls > 0);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Args->Flags.Present)
    {
        HOST_CHECK(Args->AllocationListSize == 1 && Args->pAllocationList[0].hDeviceSpecificAllocation == &Adapter);
        HOST_CHECK(Args->PatchLocationListSize == 1 && Args->pPatchLocationList[0].PatchOffset == 12);
        HOST_CHECK(Args->DmaBufferPrivateDataSize == sizeof(ULONG) && *(PULONG)Args->pDmaBufferPrivateData == 106);
    }
    else
    {
        HOST_CHECK(Args->Flags.Paging);
        HOST_CHECK(!Job->Ran);
    }
    ++Job->Patched;
    Job->PatchFence = Args->SubmissionFenceId;
    Job->Commands[15] = Args->SubmissionFenceId;
    if (KickInPatch)
    {
        ULONG Before = Submitted;

        KickInPatch = FALSE;
        --AtDdi;
        (VOID)VidSchpKickEngine(&Engine, NULL);
        ++AtDdi;
        HOST_CHECK_MSG(!Job->Ran, "paging work ran before the driver had patched it");
        HOST_CHECK(Submitted == Before);
    }
    if (AbortInPatch)
    {
        AbortInPatch = FALSE;
        VidSchAbortAllPackets(&Adapter, STATUS_DEVICE_REMOVED);
        HOST_CHECK_MSG(!Job->Cancelled, "the buffer was taken away while the driver wrote it");
    }
    return PatchStatus;
}

static VOID Ran(ULONG Fence)
{
    HOST_CHECK_MSG(Fence > LastFence, "fence %u was submitted after fence %u", (unsigned)Fence, (unsigned)LastFence);
    LastFence = Fence;
    ++Submitted;
}

static NTSTATUS APIENTRY SubmitVirtual(HANDLE Handle, const DXGKARG_SUBMITCOMMANDVIRTUAL *Args)
{
    HOST_CHECK(Handle == &Adapter && AtDdi == 1);
    Ran(Args->SubmissionFenceId);
    if (Args->Flags.Paging)
    {
        PPAGING_JOB Job = JobOf((PVOID)(ULONG_PTR)Args->DmaBufferVirtualAddress);

        ++Job->Ran;
        Job->RunFence = Args->SubmissionFenceId;
        HOST_CHECK(Job->Patched == 1 && Job->Cleaned == 1);
        HOST_CHECK_MSG(Job->Commands[15] == Args->SubmissionFenceId, "the buffer signals fence %u but was submitted as fence %u",
                       (unsigned)Job->Commands[15], (unsigned)Args->SubmissionFenceId);
    }
    else
    {
        HOST_CHECK(Args->DmaBufferVirtualAddress < CLIENTS);
        ClientFence[Args->DmaBufferVirtualAddress] = Args->SubmissionFenceId;
    }
    return STATUS_SUCCESS;
}

static VOID Start(VOID)
{
    DXGMMS2_SCHEDULER_INTERFACE_V1 Interface = {0};
    ULONG Index;

    RtlZeroMemory(&Provider, sizeof(Provider));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Engine, sizeof(Engine));
    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(Contexts, sizeof(Contexts));
    RtlZeroMemory(Devices, sizeof(Devices));
    RtlZeroMemory(Clients, sizeof(Clients));
    RtlZeroMemory(ClientFence, sizeof(ClientFence));
    RtlZeroMemory(Jobs, sizeof(Jobs));
    LastFence = Submitted = WorkCount = CompleteInWait = Timeouts = 0;
    RunInWait = CLIENTS;
    KickInPatch = AbortInPatch = FlushFails = FALSE;
    PatchStatus = STATUS_SUCCESS;
    Provider.Signature = DXGMMS2_ADAPTER_SIGNATURE;
    Dxgmms2TimelineInitialize(&Provider.Timeline);
    HOST_CHECK(Dxgmms2TimelineStart(&Provider.Timeline, 1) == STATUS_SUCCESS);
    Generation = Provider.Timeline.Generation;
    Dxgmms2SchedulerInitializeContext(&Provider);
    HOST_CHECK(Dxgmms2SchedulerStartAdapter(&Provider, 1) == STATUS_SUCCESS);
    Interface.Size = sizeof(Interface);
    Interface.Version = DXGMMS2_SCHEDULER_VERSION_1;
    HOST_CHECK(Dxgmms2QuerySchedulerInterface((DXGMMS2_ADAPTER_HANDLE)&Provider, &Interface) == STATUS_SUCCESS);
    Adapter.Mms2SchedulerInterface = Interface;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Adapter;
    Adapter.NodeCount = 1;
    Adapter.VidSchContext = &Scheduler;
    Adapter.SchedulingCaps.MultiEngineAware = 1;
    Adapter.PagingVirtualReady = 1;
    Adapter.TdrCompletionNotificationsEnabled = 1;
    Miniport.InitData.s.DxgkDdiPatch = Patch;
    Miniport.InitData.s.DxgkDdiSubmitCommandVirtual = SubmitVirtual;
    KeInitializeMutex(&Adapter.SubmissionOrderMutex, 0);
    KeInitializeEvent(&Adapter.FenceProgressEvent, NotificationEvent, FALSE);
    Scheduler.Adapter = &Adapter;
    Scheduler.EngineCount = 1;
    Scheduler.Engines = &Engine;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    KeInitializeEvent(&Scheduler.EngineResetLock, SynchronizationEvent, TRUE);
    Engine.Adapter = &Adapter;
    Engine.Scheduler = &Scheduler;
    InitializeListHead(&Engine.ActivePacketList);
    KeInitializeTimer(&Engine.TdrTimer);
    KeInitializeEvent(&Engine.WorkersDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Engine.CompletionEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Engine.PreemptionCompletedEvent, NotificationEvent, FALSE);
    for (Index = 0; Index < RTL_NUMBER_OF(Jobs); ++Index)
    {
        Jobs[Index].Buffer.VirtualAddress = Jobs[Index].Commands;
        Jobs[Index].Buffer.Capacity = sizeof(Jobs[Index].Commands);
        Jobs[Index].Buffer.SubmissionEndOffset = sizeof(Jobs[Index].Commands);
        Jobs[Index].Buffer.GpuVirtualAddress = (ULONG_PTR)Jobs[Index].Commands;
    }
}

/* A virtual command whose context still waits for a fence */
static VOID Queue(ULONG Id)
{
    PVIDSCH_DMA_PACKET Packet = &Clients[Id];
    ULONG Fence;

    Devices[Id].Adapter = &Adapter;
    Contexts[Id].Device = &Devices[Id];
    Packet->Device = &Devices[Id];
    Packet->Context = &Contexts[Id];
    Packet->ContextOrderOperation = Packet;
    Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    Packet->ContextOrderAbortStatus = STATUS_PENDING;
    Packet->ReferenceCount = 2;
    Packet->OwnerEngine = &Engine;
    InitializeListHead(&Packet->ActiveEngineEntry);
    Packet->UnboundFence = TRUE;
    Packet->VirtualAddressing = TRUE;
    Packet->DmaBufferGpuVa = Id;
    Packet->SubmissionFenceId = DxgkAllocateSubmissionFenceId(&Adapter);
    HOST_CHECK(DxgkReserveSubmissionFenceIdentity(&Adapter, 0, Packet->SubmissionFenceId, &Packet->FenceIdentityEpoch));
    Packet->FenceIdentityReserved = TRUE;
    HOST_CHECK(VidSchpAdmitPacket(&Adapter, Packet, 0, &Fence) == STATUS_SUCCESS);
}

static VOID Run(ULONG Id)
{
    HOST_CHECK(VidSchIsContextOrderPacketDispatchable(&Clients[Id]));
    Clients[Id].ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    VidSchDispatchClaimedContextOrderPacket(&Clients[Id]);
    HOST_CHECK(ClientFence[Id] != 0);
}

static NTSTATUS Page(ULONG Id)
{
    DXGKRNL_TRACK_DMA_ARGS Args = {0};
    PPAGING_JOB Job = &Jobs[Id];

    return VidSchSubmitCommandTracked(&Adapter, 0, 0, &Job->Buffer, NULL, 0, NULL, 0, NULL, 0, NULL, &Adapter, 0, &Args,
                                      VIDSCH_SUBMITFLAG_PAGING, 0, &Job->ReturnedFence);
}

static VOID Complete(ULONG Fence)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data = { .InterruptType = DXGK_INTERRUPT_DMA_COMPLETED };
    KIRQL OldIrql;
    ULONG Index;

    Data.DmaCompleted.SubmissionFenceId = Fence;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    VidSchNotifyInterrupt(&Adapter, &Data);
    VidSchNotifyDpc(&Adapter);
    KeLowerIrql(OldIrql);
    while (WorkCount)
    {
        PWORK_QUEUE_ITEM Item = Work[--WorkCount];

        Item->WorkerRoutine(Item->Parameter);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Jobs); ++Index)
        if (Jobs[Index].Committed && Jobs[Index].RunFence == Fence)
            HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, Fence));
}

static VOID CheckJob(ULONG Id)
{
    PPAGING_JOB Job = &Jobs[Id];

    HOST_CHECK_MSG(Job->Ran == 1, "paging job %u ran %u times", (unsigned)Id, (unsigned)Job->Ran);
    HOST_CHECK(Job->PatchFence == Job->RunFence);
    HOST_CHECK(Job->ReturnedFence == Job->RunFence);
    HOST_CHECK(Job->Stamped == 1 && Job->StampFence == Job->RunFence);
    HOST_CHECK(Job->Tracker.SubmissionFenceId == Job->RunFence);
    HOST_CHECK(Job->Committed == 1 && !Job->Cancelled);
}

static VOID CheckIdle(VOID)
{
    HOST_CHECK(Provider.SchedulerCore.TotalPackets == 0);
    HOST_CHECK(Provider.Timeline.LiveIdentityCount == 0);
    HOST_CHECK(IsListEmpty(&Engine.ActivePacketList));
    HOST_CHECK_MSG(!Calls && !AtDdi && !FlushMaps && !Adapter.VidSchActiveCalls, "left open: %d driver calls, %u in the driver, %d buffer descriptions, %d scheduler calls",
                   (int)Calls, (unsigned)AtDdi, (int)FlushMaps, (int)Adapter.VidSchActiveCalls);
}

static VOID TestWaitingClients(ULONG Waiting, ULONG Paging)
{
    ULONG Index;

    Start();
    for (Index = 0; Index < Waiting; ++Index)
        Queue(Index);
    for (Index = 0; Index < Paging; ++Index)
        HOST_CHECK(Page(Index) == STATUS_SUCCESS);
    for (Index = 0; Index < Paging; ++Index)
    {
        /* The hardware queue holds two; each completion makes room for the next. */
        CheckJob(Index);
        if (!Jobs[Index].Ran)
            return;
        Complete(Jobs[Index].RunFence);
        (VOID)VidSchpKickEngine(&Engine, NULL);
    }
    for (Index = 0; Index < Waiting; ++Index)
    {
        Run(Index);
        HOST_CHECK(ClientFence[Index] > Jobs[Paging - 1].RunFence);
        Complete(ClientFence[Index]);
    }
    CheckIdle();
}

static VOID TestAfterRunningWork(VOID)
{
    Start();
    Queue(0);
    Run(0);
    Queue(1);
    HOST_CHECK(Page(0) == STATUS_SUCCESS);
    CheckJob(0);
    if (!Jobs[0].Ran)
        return;
    HOST_CHECK(Jobs[0].RunFence > ClientFence[0]);
    Complete(Jobs[0].RunFence);
    Run(1);
    Complete(ClientFence[1]);
    CheckIdle();
}

static VOID TestKickWhilePatching(VOID)
{
    Start();
    Queue(0);
    KickInPatch = TRUE;
    HOST_CHECK(Page(0) == STATUS_SUCCESS);
    HOST_CHECK(!KickInPatch);
    CheckJob(0);
    if (!Jobs[0].Ran)
        return;
    Complete(Jobs[0].RunFence);
    Run(0);
    Complete(ClientFence[0]);
    CheckIdle();
}

static VOID TestAbortWhilePatching(VOID)
{
    Start();
    Queue(0);
    AbortInPatch = TRUE;
    HOST_CHECK(Page(0) == STATUS_SUCCESS);
    HOST_CHECK(!AbortInPatch);
    /* Work already in the queue goes with the queue, work that is not yet in it runs afterwards. */
    HOST_CHECK_MSG(Jobs[0].Ran + Jobs[0].Cancelled == 1, "the job ran %u times and was given back %u times", (unsigned)Jobs[0].Ran, (unsigned)Jobs[0].Cancelled);
    if (Jobs[0].Ran)
    {
        CheckJob(0);
        Complete(Jobs[0].RunFence);
    }
    CheckIdle();
}

static VOID TestRefusals(VOID)
{
    ULONG Fence;

    Start();
    Queue(0);
    Fence = Provider.SchedulerCore.Engines[0].LastSubmittedFenceId;
    FlushFails = TRUE;
    HOST_CHECK(Page(0) == STATUS_INSUFFICIENT_RESOURCES);
    FlushFails = FALSE;
    HOST_CHECK(Jobs[0].Cancelled == 1 && !Jobs[0].Ran);
    Adapter.KmdCallsBlocked = 1;
    HOST_CHECK(Page(1) == STATUS_DELETE_PENDING);
    Adapter.KmdCallsBlocked = 0;
    HOST_CHECK(Jobs[1].Cancelled == 1 && !Jobs[1].Ran);
    HOST_CHECK(Provider.SchedulerCore.TotalPackets == 1);
    HOST_CHECK(Provider.SchedulerCore.Engines[0].LastSubmittedFenceId == Fence);
    HOST_CHECK(Provider.Timeline.LiveIdentityCount == 1);
    Run(0);
    Complete(ClientFence[0]);
    CheckIdle();
}

BOOLEAN FASTCALL KeTestSpinLock(PKSPIN_LOCK Lock) { return !*Lock; }

VOID DxgkpStampTrackedDmaReferencesLocked(PDXGKRNL_ADAPTER A, PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    HOST_CHECK(A == &Adapter && A->SubmitDmaLock);
    DxgkStampTrackedDmaBufferReferences(A, Entry);
}

static NTSTATUS APIENTRY SubmitPhysical(HANDLE Handle, const DXGKARG_SUBMITCOMMAND *Args)
{
    PPAGING_JOB Job = &Jobs[0];

    HOST_CHECK(Handle == &Adapter && AtDdi == 1);
    HOST_CHECK(Args->Flags.Resubmission == (Job->Ran != 0));
    HOST_CHECK(Job->Commands[15] == Args->SubmissionFenceId);
    HOST_CHECK(Job->Patched == Job->Ran + 1 && Job->Cleaned == Job->Patched);
    Job->RunFence = Args->SubmissionFenceId;
    ++Job->Ran;
    Ran(Job->RunFence);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI DxgkFailTrackedDmaBuffer(PDXGKRNL_ADAPTER A, PDXGKRNL_SUBMIT_DMA_BUFFER Entry)
{
    PPAGING_JOB Job = JobOf(Entry);

    HOST_CHECK(A == &Adapter && !Job->Cancelled && Job->Committed == 1);
    HOST_CHECK(Entry->FenceIdentityOwned);
    HOST_CHECK(Dxgmms2TimelineReleaseFence(&Provider.Timeline, Generation, 0, Entry->SubmissionFenceId));
    ++Job->Cancelled;
    return TRUE;
}

static VOID TestRenderReplay(BOOLEAN Fail)
{
    DXGKRNL_TRACK_DMA_ARGS Args = {0};
    DXGK_ALLOCATIONLIST Allocation = {0};
    D3DDDI_PATCHLOCATIONLIST Location = {0};
    ULONG Private = 106;
    PPAGING_JOB Job = &Jobs[0];
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched = &Adapter.Mms2SchedulerInterface;
    ULONGLONG Cookie;
    ULONG Count;
    KIRQL OldIrql;

    Start();
    Miniport.InitData.s.DxgkDdiSubmitCommand = SubmitPhysical;
    Allocation.hDeviceSpecificAllocation = &Adapter;
    Location.PatchOffset = 12;
    HOST_CHECK(VidSchSubmitCommandTracked(&Adapter, 0, 0, &Job->Buffer, &Private, sizeof(Private), &Allocation, 1, &Location, 1, NULL, &Adapter, 0, &Args, VIDSCH_SUBMITFLAG_PRESENT, 0, &Job->ReturnedFence) == STATUS_SUCCESS);
    HOST_CHECK(Job->RunFence == 1 && Job->Committed == 1);
    Allocation.hDeviceSpecificAllocation = NULL;
    Location.PatchOffset = Private = 0;
    KeAcquireSpinLock(&Engine.QueueLock, &OldIrql);
    HOST_CHECK(VidSchpTryTransitionEngine(&Engine, VidSchEngineRunning, VidSchEngineResetting));
    HOST_CHECK(Sched->ResetDispatched(&Provider, 0, &Cookie, 1, &Count) == STATUS_SUCCESS && Count == 1);
    PLIST_ENTRY Active = RemoveHeadList(&Engine.ActivePacketList);
    InitializeListHead(Active);
    HOST_CHECK(VidSchpTryTransitionEngine(&Engine, VidSchEngineResetting, VidSchEngineResetComplete));
    HOST_CHECK(VidSchpTryTransitionEngine(&Engine, VidSchEngineResetComplete, VidSchEngineIdle));
    KeReleaseSpinLock(&Engine.QueueLock, OldIrql);
    FlushFails = Fail;
    HOST_CHECK(VidSchpKickEngine(&Engine, NULL));
    if (Fail && Job->Ran == 1)
    {
        HOST_CHECK(Job->Patched == 2 && Job->Cleaned == 1 && Job->Cancelled == 1);
        HOST_CHECK(!Adapter.WithdrawnDma.Next);
        CheckIdle();
        return;
    }
    HOST_CHECK(!Fail);
    HOST_CHECK(Job->RunFence > Job->ReturnedFence && Job->RunFence == Job->Tracker.SubmissionFenceId);
    HOST_CHECK(Job->StampFence == Job->RunFence && Job->Committed == 1);
    HOST_CHECK(Job->Patched == 2 && Job->Cleaned == 2 && Job->Ran == 2);
    Complete(Job->RunFence);
    CheckIdle();
}

/* The card finishes a job, or a context gets its signal, only while the scheduler waits for it */
NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Object == &Engine.CompletionEvent && Header->SignalState == 0)
    {
        ULONG Id = RunInWait, Fence = CompleteInWait;

        RunInWait = CLIENTS;
        CompleteInWait = 0;
        if (EndInWait)
        {
            Id = EndInWait - 1;
            EndInWait = 0;
            VidSchCancelContextPackets(&Adapter, &Contexts[Id], STATUS_CANCELLED);
            if (Header->SignalState != 0)
            {
                Header->SignalState = 0;
                return STATUS_SUCCESS;
            }
            Id = CLIENTS;
        }
        if (Id < CLIENTS)
        {
            Run(Id);
            CompleteInWait = ClientFence[Id];
        }
        if (Fence)
            Complete(Fence);
        if (LateInWait || (Id == CLIENTS && !Fence))
        {
            LateInWait = FALSE;
            ++Timeouts;
            HostSetInterruptTime(KeQueryInterruptTime() + 600ULL * 10000000);
            return STATUS_TIMEOUT;
        }
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Header->SignalState > 0);
    if (Header->Type != NotificationEvent)
        --Header->SignalState;
    return STATUS_SUCCESS;
}

typedef enum _SIGNAL { SignalInSleep, SignalAfterwards, SignalWhileStopping } SIGNAL;

/* A job that waits for a signal sleeps with the card and runs once, after the card is back */
static VOID TestSleep(ULONG Waiting, BOOLEAN Running, SIGNAL Signal)
{
    ULONG Index, Before;

    Start();
    if (Running)
    {
        Queue(CLIENTS - 1);
        Run(CLIENTS - 1);
        CompleteInWait = ClientFence[CLIENTS - 1];
    }
    for (Index = 0; Index < Waiting; ++Index)
        Queue(Index);
    if (Signal == SignalWhileStopping)
        RunInWait = 0;
    HOST_CHECK_MSG(VidSchSuspendScheduler(&Adapter) == STATUS_SUCCESS, "%u waiting jobs keep the scheduler from stopping", (unsigned)Waiting);
    HOST_CHECK_MSG(Timeouts == 0, "the scheduler waited %u times until the time was over", (unsigned)Timeouts);
    HOST_CHECK(CompleteInWait == 0 && RunInWait == CLIENTS);
    HOST_CHECK(Scheduler.LifecycleState == VidSchSchedulerSuspended);
    HOST_CHECK(Provider.SchedulerCore.Engines[0].State == Dxgmms2EngineSuspended);
    if (Running)
        HOST_CHECK_MSG(Clients[CLIENTS - 1].ActiveEngineEntry.Flink == &Clients[CLIENTS - 1].ActiveEngineEntry, "the job on the card was not waited for");
    Before = Submitted;
    if (Signal == SignalInSleep)
        for (Index = 0; Index < Waiting; ++Index)
            HOST_CHECK_MSG(!VidSchIsContextOrderPacketDispatchable(&Clients[Index]), "job %u could go to a sleeping card", (unsigned)Index);
    (VOID)VidSchpKickEngine(&Engine, NULL);
    HOST_CHECK(Submitted == Before);
    HOST_CHECK(VidSchResumeScheduler(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK(Scheduler.LifecycleState == VidSchSchedulerRunning && Submitted == Before);
    for (Index = Signal == SignalWhileStopping ? 1 : 0; Index < Waiting; ++Index)
    {
        HOST_CHECK(ClientFence[Index] == 0);
        Run(Index);
        Complete(ClientFence[Index]);
    }
    HOST_CHECK_MSG(Submitted == Waiting + (Running ? 1 : 0), "%u jobs ran", (unsigned)Submitted);
    CheckIdle();
    HOST_CHECK(Page(0) == STATUS_SUCCESS);
    CheckJob(0);
    Complete(Jobs[0].RunFence);
    CheckIdle();
}

/* While rendering is held only paging work and what was ready before reach the card */
static VOID TestHold(BOOLEAN Running, BOOLEAN Sleep)
{
    ULONG Before;

    Start();
    if (Running)
    {
        Queue(0);
        Run(0);
        CompleteInWait = ClientFence[0];
    }
    Queue(1);
    HOST_CHECK(VidSchHoldRendering(&Adapter, 5000) == STATUS_SUCCESS && Timeouts == 0 && CompleteInWait == 0);
    Before = Submitted;
    HOST_CHECK_MSG(!VidSchIsContextOrderPacketDispatchable(&Clients[1]), "a job whose signal came writes memory that was copied");
    HOST_CHECK(Submitted == Before);
    HOST_CHECK(Page(0) == STATUS_SUCCESS);
    CheckJob(0);
    Complete(Jobs[0].RunFence);
    if (Sleep)
    {
        HOST_CHECK(VidSchSuspendScheduler(&Adapter) == STATUS_SUCCESS);
        HOST_CHECK(VidSchResumeScheduler(&Adapter) == STATUS_SUCCESS);
        HOST_CHECK_MSG(!VidSchIsContextOrderPacketDispatchable(&Clients[1]), "a job runs before its memory is back");
        HOST_CHECK(Page(1) == STATUS_SUCCESS);
        CheckJob(1);
        Complete(Jobs[1].RunFence);
    }
    AdapterKicks = 0;
    VidSchReleaseRendering(&Adapter);
    HOST_CHECK_MSG(AdapterKicks == 1, "nothing starts the held jobs again");
    VidSchReleaseRendering(&Adapter);
    HOST_CHECK(AdapterKicks == 1);
    Run(1);
    Complete(ClientFence[1]);
    CheckIdle();
}

/* A job that was ready before still runs, and the copies wait for it */
static VOID TestHoldReady(VOID)
{
    Start();
    Queue(0);
    HOST_CHECK(VidSchIsContextOrderPacketDispatchable(&Clients[0]));
    RunInWait = 0;
    HOST_CHECK(VidSchHoldRendering(&Adapter, 5000) == STATUS_SUCCESS);
    HOST_CHECK(Timeouts == 0 && RunInWait == CLIENTS && CompleteInWait == 0 && ClientFence[0] != 0);
    VidSchReleaseRendering(&Adapter);
    CheckIdle();
}

/* The program of the last ready job ends: nothing is left to wait for */
static VOID TestHoldEnded(VOID)
{
    Start();
    Queue(0);
    HOST_CHECK(VidSchIsContextOrderPacketDispatchable(&Clients[0]));
    EndInWait = 1;
    HOST_CHECK(VidSchHoldRendering(&Adapter, 5000) == STATUS_SUCCESS);
    HOST_CHECK(EndInWait == 0 && Submitted == 0);
    HOST_CHECK_MSG(Timeouts == 0, "the scheduler waits to the end for a job that is gone");
    VidSchReleaseRendering(&Adapter);
    CheckIdle();
}

/* The card finishes just after the time is over: the engine is quiet all the same */
static VOID TestQuietAtTimeout(BOOLEAN Sleep)
{
    Start();
    Queue(0);
    Run(0);
    CompleteInWait = ClientFence[0];
    LateInWait = TRUE;
    HOST_CHECK_MSG((Sleep ? VidSchSuspendScheduler(&Adapter) : VidSchHoldRendering(&Adapter, 5000)) == STATUS_SUCCESS, "a quiet engine counts as busy");
    HOST_CHECK(Timeouts == 1 && !LateInWait && CompleteInWait == 0);
    if (Sleep)
        HOST_CHECK(VidSchResumeScheduler(&Adapter) == STATUS_SUCCESS);
    else
        VidSchReleaseRendering(&Adapter);
    CheckIdle();
}

/* The card never finishes: stopping fails after its time and the scheduler goes on */
static VOID TestSleepTimeout(VOID)
{
    Start();
    Queue(0);
    Run(0);
    Queue(1);
    HOST_CHECK(VidSchSuspendScheduler(&Adapter) == STATUS_IO_TIMEOUT && Timeouts == 1);
    HOST_CHECK(Scheduler.LifecycleState == VidSchSchedulerRunning);
    Complete(ClientFence[0]);
    Run(1);
    Complete(ClientFence[1]);
    CheckIdle();
}

int main(void)
{
    ULONG Waiting, Paging;

    for (Waiting = 0; Waiting <= CLIENTS; ++Waiting)
        for (Paging = 1; Paging <= PAGING_BUFFERS; ++Paging)
            TestWaitingClients(Waiting, Paging);
    TestAfterRunningWork();
    TestKickWhilePatching();
    TestAbortWhilePatching();
    TestRefusals();
    for (Waiting = 0; Waiting < CLIENTS; ++Waiting)
    {
        TestSleep(Waiting, FALSE, SignalInSleep);
        TestSleep(Waiting, FALSE, SignalAfterwards);
        TestSleep(Waiting, TRUE, SignalInSleep);
        TestSleep(Waiting, TRUE, SignalAfterwards);
        if (Waiting)
            TestSleep(Waiting, TRUE, SignalWhileStopping);
    }
    TestSleepTimeout();
    TestHold(FALSE, FALSE);
    TestHold(FALSE, TRUE);
    TestHold(TRUE, FALSE);
    TestHold(TRUE, TRUE);
    TestHoldReady();
    TestHoldEnded();
    TestQuietAtTimeout(FALSE);
    TestQuietAtTimeout(TRUE);
    TestRenderReplay(FALSE);
    TestRenderReplay(TRUE);
    return HOST_CHECK_DONE();
}
