/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise queued presents across scheduler claims and retirement
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include "drivers/directx/dxgmms2/scheduler_core.c"
#include "drivers/directx/dxgmms2/timeline_core.c"
#include "drivers/directx/dxgmms2/context_stream_core.c"
#include "drivers/directx/dxgmms2/scheduler.c"
#include "drivers/directx/dxgmms2/timeline.c"
#include "drivers/directx/dxgkrnl/node_stats_core.c"
#include "drivers/directx/dxgkrnl/device_work_core.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include "drivers/directx/dxgkrnl/tracked_work_core.c"
#include "drivers/directx/dxgkrnl/present_queue_core.c"
#include "drivers/directx/dxgkrnl/present.c"
#include <hostrt.h>

#define DxgkQueueRedirectedBltPresent QueueToWindowManager
#include "drivers/directx/dxgkrnl/redirection.c"
#undef DxgkQueueRedirectedBltPresent

#define DxgkVidMmMapVirtualPresentAllocation RealMap
#include "drivers/directx/dxgkrnl/vidmm.c"
#undef DxgkVidMmMapVirtualPresentAllocation

__typeof__(DxgkAcquireKmdCall) RealAcquire;
__typeof__(DxgkReleaseKmdCall) RealRelease;
__typeof__(DxgkFlushDmaBufferForSubmission) RealFlush;
#define DxgkAcquireKmdCall RealAcquire
#define DxgkAcquireKmdCallForDispatch RealAcquireDispatch
#define DxgkReleaseKmdCall RealRelease
#define DxgkAllocateVirtualDmaBufferWithPrivateData RealAllocate
#define DxgkFlushDmaBufferForSubmission RealFlush
#define DxgkQueueEngineKick RealKick
#define DxgkVsyncPowerDemand RealDemand
#include "drivers/directx/dxgkrnl/adapter.c"
#undef DxgkAcquireKmdCall
#undef DxgkAcquireKmdCallForDispatch
#undef DxgkReleaseKmdCall
#undef DxgkAllocateVirtualDmaBufferWithPrivateData
#undef DxgkFlushDmaBufferForSubmission
#undef DxgkQueueEngineKick
#undef DxgkVsyncPowerDemand

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGMMS2_ADAPTER_CONTEXT Provider;
static DXGMMS2_CONTEXT_STREAM_MANAGER Manager;
static DXGMMS2_CONTEXT_STREAM_HANDLE Stream;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engine;
static DXGKRNL_PRESENT_QUEUE Queue;
static BOOLEAN Rendering;
static DXGKRNL_CONTEXT Contexts[8];
static DXGKRNL_DEVICE Devices[8];
static DXGKRNL_PROCESS Process;
static DXGKVMM_ALLOCATION Surfaces[8], Sources[8];
static VIDSCH_DMA_PACKET Clients[8];
static PVIDSCH_DMA_PACKET Jobs[8];
static DXGKRNL_DMA_BUFFER Buffers[8];
static ULONG Data[8], Submitted[8], Published[8], Damage[8], Cancelled[8], Completed[8], Freed[8], Frames;
static NTSTATUS Retired[8];
static ULONG Request, Last, Calls, Retry, Yields, Baseline;
static BOOLEAN Dropped, Split, Refuse, CancelOnSubmit, Immediate, HoldMarker, CloseAdmission;
static PVIDSCH_DMA_PACKET Marker;
static BOOLEAN HeldOnCard;
static ULONG AdapterReferences;
static PDXGKVMM_ALLOCATION JobOpens[8][2];
static ULONG Opened[8], Closed[8], LongWaits, WaitingJob, Finished;

static ULONG JobId(PVIDSCH_DMA_PACKET Packet) { return Packet->VirtualAddressing ? (ULONG)Packet->DmaBufferGpuVa : (ULONG)((PDXGKRNL_DEVICE)Packet->Device - Devices); }

PDXGMMS2_ADAPTER_CONTEXT Dxgmms2ReferenceAdapterContext(DXGMMS2_ADAPTER_HANDLE Handle) { return (PDXGMMS2_ADAPTER_CONTEXT)Handle; }
VOID Dxgmms2DereferenceAdapterContext(PDXGMMS2_ADAPTER_CONTEXT Object) { (void)Object; }
BOOLEAN FASTCALL KeTestSpinLock(PKSPIN_LOCK Lock) { return !*Lock; }
BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER A) { if (Refuse) return FALSE; ++Calls; return TRUE; }
VOID DxgkpFlipStop(PDXGKRNL_ADAPTER A, D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId) { }
BOOLEAN DxgkAcquireKmdCallForDispatch(PDXGKRNL_ADAPTER A) { return DxgkAcquireKmdCall(A); }
VOID DxgkSyncObjectReleaseTrackedSignal(PVOID Object, BOOLEAN Completed, UINT64 Value) { HOST_CHECK(!Object); }
VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER A) { HOST_CHECK(Calls > 0); --Calls; }
VOID DxgkQueueEngineKick(PDXGKRNL_ADAPTER A) { (void)A; }
VOID DxgkVsyncPowerDemand(PDXGKRNL_ADAPTER A) { (void)A; }
BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER A) { A->KmdTransactionOwnerThread = PsGetCurrentThread(); return TRUE; }
VOID DxgkEndKmdTransaction(PDXGKRNL_ADAPTER A) { A->KmdTransactionOwnerThread = NULL; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return TRUE; }
BOOLEAN DxgkGpuVaRootPageTableNeedsUpdate(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { return FALSE; }
NTSTATUS DxgkGpuVaSetRootPageTable(PDXGKRNL_ADAPTER A, PDXGKRNL_PROCESS P, PDXGKRNL_CONTEXT C) { return STATUS_SUCCESS; }
LONG DxgkContextSchedulingPriority(PDXGKRNL_CONTEXT C)
{
    PVIDSCH_DMA_PACKET Packet = Jobs[C - Contexts];
    if (Packet && Packet->Tracked && Packet->VirtualAddressing)
    {
        HOST_CHECK(!Packet->UnboundFence || !Packet->SubmissionFenceId);
        HOST_CHECK(!Packet->UnboundFence || !Packet->TrackerReservation->SubmissionFenceId);
    }
    return C->Device->PriorityClass;
}
VOID DxgkContextOrderScheduleReferenced(PDXGKRNL_CONTEXT C) { (void)C; }
static VOID Dispatch(ULONG Id);
VOID DxgkContextOrderKickContext(PDXGKRNL_CONTEXT C)
{
    if (Immediate)
        Dispatch(C - Contexts);
}
BOOLEAN DxgkReferenceAdapter(PDXGKRNL_ADAPTER A) { ++AdapterReferences; return TRUE; }
VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER A) { HOST_CHECK(AdapterReferences > 0); --AdapterReferences; }
BOOLEAN DxgkReferenceDevice(PDXGKRNL_DEVICE D) { ++D->ReferenceCount; return TRUE; }
VOID DxgkDereferenceDevice(PDXGKRNL_DEVICE D) { HOST_CHECK(D->ReferenceCount > 0); --D->ReferenceCount; }
BOOLEAN DxgkReferenceContext(PDXGKRNL_CONTEXT C) { ++C->ReferenceCount; return TRUE; }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT C) { HOST_CHECK(C->ReferenceCount > 0); --C->ReferenceCount; }
NTSTATUS DxgkDeviceWorkCreate(PDXGKRNL_DEVICE D, BOOLEAN Memory, PDXGKRNL_DEVICE_WORK *Work)
{
    *Work = ExAllocatePoolWithTag(NonPagedPool, sizeof(**Work), TAG_DXGK_PRESENT);
    if (!*Work)
        return STATUS_INSUFFICIENT_RESOURCES;
    (*Work)->Device = D;
    DxgkDeviceWorkCoreInitializeItem(&(*Work)->CoreItem, &D->WorkLedger);
    return STATUS_SUCCESS;
}
NTSTATUS DxgkDeviceWorkActivate(PDXGKRNL_DEVICE_WORK Work) { return DxgkDeviceWorkCoreActivate(&Work->CoreItem); }
VOID DxgkDeviceWorkComplete(PDXGKRNL_DEVICE_WORK Work) { if (Work) DxgkDeviceWorkCoreComplete(&Work->CoreItem); }
VOID DxgkDeviceWorkCompleteWithStatus(PDXGKRNL_DEVICE_WORK Work, NTSTATUS Status) { DxgkDeviceWorkComplete(Work); }
VOID DxgkDeviceCompletePresent(PDXGKRNL_DEVICE D, PDXGKRNL_DEVICE_WORK Work, NTSTATUS Status) { Retired[D - Devices] = Status; DxgkDeviceWorkComplete(Work); }
VOID DxgkDisplayRequestDesktopFrame(PDXGKRNL_ADAPTER A) { HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL); ++Frames; }
VOID DxgkDeviceWorkDestroy(PDXGKRNL_DEVICE_WORK Work)
{
    if (Work)
    {
        DxgkDeviceWorkComplete(Work);
        ExFreePoolWithTag(Work, TAG_DXGK_PRESENT);
    }
}
NTSTATUS DxgkContextOrderCheckRoom(PDXGKRNL_CONTEXT C, DXGK_CONTEXT_ORDER_ROOM Room) { return STATUS_SUCCESS; }
NTSTATUS DxgkYieldKmdTransactionForContextRoom(PDXGKRNL_ADAPTER A, PDXGKRNL_CONTEXT C, DXGK_CONTEXT_ORDER_ROOM Room, ULONGLONG Deadline, PBOOLEAN Held)
{
    HOST_CHECK(*Held && !Provider.Timeline.LiveIdentityCount);
    ++Yields;
    return STATUS_SUCCESS;
}
static NTSTATUS AdmitPresent(PDXGKRNL_CONTEXT C, PVIDSCH_DMA_PACKET Packet, DXGK_CONTEXT_ORDER_ROOM Room)
{
    ULONG Id = JobId(Packet);

    HOST_CHECK(Room == DxgkContextOrderRoomPresent || !Packet->VirtualAddressing);
    if (Retry)
    {
        --Retry;
        return STATUS_RETRY;
    }
    HOST_CHECK(!Jobs[Id]);
    if (Stream && Id == 2)
    {
        DXGMMS2_ADMIT_CONTEXT_WORK_V1 Work = {sizeof(Work), DXGMMS2_CONTEXT_STREAM_VERSION_1, Id};
        ULONGLONG Sequence;
        HOST_CHECK(Dxgmms2ContextStreamAdmitWork(&Manager, Stream, &Work, &Sequence) == STATUS_SUCCESS);
    }
    if (CloseAdmission)
        HOST_CHECK(Dxgmms2SchedulerSetAdmission((DXGMMS2_SCHEDULER_HANDLE)&Provider, FALSE) == STATUS_SUCCESS);
    if (HoldMarker)
    {
        Marker = Packet;
        VidSchReferenceContextOrderPacket(Packet);
    }
    Jobs[Id] = Packet;
    Packet->ContextOrderOperation = (PVOID)Packet;
    Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    Packet->ContextOrderAbortStatus = STATUS_PENDING;
    return STATUS_SUCCESS;
}
NTSTATUS DxgkContextOrderAdmitPacket(PDXGKRNL_CONTEXT C, PVIDSCH_DMA_PACKET Packet, DXGK_CONTEXT_ORDER_ROOM Room)
{
    HOST_CHECK(!Rendering || Room == DxgkContextOrderRoomWork);
    return AdmitPresent(C, Packet, Rendering ? DxgkContextOrderRoomPresent : Room);
}
VOID DxgkContextOrderCommitPacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status)
{
    HOST_CHECK(NT_SUCCESS(Status));
    Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_SUBMITTED;
}
VOID DxgkContextOrderCompletePacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status)
{
    ULONG Id = JobId(Packet);
    HOST_CHECK(!Completed[Id] && Jobs[Id] == Packet);
    ++Completed[Id];
    Jobs[Id] = NULL;
    if (Packet == &Clients[Id] && Packet->FenceIdentityReserved)
        DxgkReleaseSubmittedFenceIdentity(&Adapter, 0, Packet->SubmissionFenceId, Packet->FenceIdentityEpoch);
}
VOID DxgkContextOrderAbortPacket(PVIDSCH_DMA_PACKET Packet, NTSTATUS Status)
{
    HOST_CHECK(!NT_SUCCESS(Status));
    DxgkContextOrderCompletePacket(Packet, Status);
}
NTSTATUS DxgkAllocateVirtualDmaBufferWithPrivateData(PDXGKRNL_DEVICE D, ULONG Capacity, ULONG Set, ULONG Size, PDXGKRNL_DMA_BUFFER *Buffer)
{
    ULONG Id = D - Devices;
    if (Split && Buffers[Id].VirtualAddress)
        Id = 6;
    HOST_CHECK(!Size && Capacity == sizeof(ULONG));
    *Buffer = &Buffers[Id];
    (*Buffer)->VirtualAddress = &Data[Id];
    (*Buffer)->Capacity = Capacity;
    (*Buffer)->GpuVirtualAddress = Id;
    (*Buffer)->VirtualBacking = (PVOID)*Buffer;
    (*Buffer)->PagingPoolOwned = TRUE;
    (*Buffer)->OwnerAdapter = &Adapter;
    return STATUS_SUCCESS;
}
NTSTATUS DxgkVidMmMapVirtualPresentAllocation(struct _DXGKVMM_VIRTUAL_DMA_BACKING *Backing, PDXGKVMM_ALLOCATION Binding, PDXGKVMM_ALLOCATION Allocation, HANDLE Handle, BOOLEAN Write, D3DGPU_VIRTUAL_ADDRESS *Address)
{
    *Address = (ULONG_PTR)Handle * PAGE_SIZE;
    return STATUS_SUCCESS;
}
NTSTATUS DxgkFlushDmaBufferForSubmission(PDXGKRNL_DMA_BUFFER Buffer) { return STATUS_SUCCESS; }
BOOLEAN DxgkMeasureDmaPrivateData(PVOID Data, ULONG Size, PVOID Next, ULONG NextSize, PULONG Used) { *Used = 0; return TRUE; }
VOID DxgkPagingNoteBuffer(ULONG Type, ULONG Node, ULONG Bytes, const VOID *Buffer) {}
VOID DxgkQueueRedirectedBltPresent(PVOID Work, const DXGKRNL_REDIRECTED_BLT_PRESENT *Blt, BOOLEAN Complete, const RECT *Rects, UINT Count, PDXGKRNL_CONTEXT C)
{
    ULONG Id = (PDXGKVMM_ALLOCATION)Work - Surfaces;
    if (Complete)
    {
        HOST_CHECK(Count == 1 && Rects[0].right == Id + 20 && C == &Contexts[Id]);
        HOST_CHECK(!Published[Id]);
        Published[Id] = Surfaces[Id].RedirectionSubmittedFenceId[0];
        HOST_CHECK(Published[Id] != 0);
        ++Damage[Id];
    }
    else
        ++Cancelled[Id];
}

static NTSTATUS APIENTRY Present(HANDLE Context, PDXGKARG_PRESENT Args)
{
    Args->pDmaBuffer = (PULONG)Args->pDmaBuffer + 1;
    if (Split && !Args->MultipassOffset)
    {
        ++Args->MultipassOffset;
        return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    }
    return STATUS_SUCCESS;
}
static NTSTATUS APIENTRY Preempt(HANDLE Handle, const DXGKARG_PREEMPTCOMMAND *Args)
{
    HOST_CHECK(!Request && !Engine.QueueLock && !Provider.SchedulerLock);
    Request = Args->PreemptionFenceId;
    return STATUS_SUCCESS;
}
static NTSTATUS APIENTRY Submit(HANDLE Handle, const DXGKARG_SUBMITCOMMANDVIRTUAL *Args)
{
    ULONG Id = Args->DmaBufferVirtualAddress;
    ULONG Fence = Args->SubmissionFenceId;
    PVIDSCH_DMA_PACKET Packet = Jobs[Id];

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Calls);
    HOST_CHECK(!Engine.QueueLock && !Provider.SchedulerLock && !Adapter.SubmitDmaLock);
    HOST_CHECK(Fence == max(Last, Request) + 1);
    HOST_CHECK(DxgkIsSubmittedFenceIdentity(&Adapter, 0, Fence));
    Last = Submitted[Id] = Fence;
    if (Args->Flags.Present)
    {
        ULONG Owner = Packet->Device - Devices;
        PDXGKRNL_SUBMIT_DMA_BUFFER Tracker = Packet->TrackerReservation;
        HOST_CHECK(Tracker->SubmissionFenceId == Fence && Tracker->FenceIdentityOwned);
        HOST_CHECK(Packet->TrackerOwnsDmaBuffer && !Packet->FenceIdentityReserved);
        HOST_CHECK(Surfaces[Owner].LastRefFenceId[0] == Fence);
        if (!Args->Flags.Flip)
        {
            HOST_CHECK(Surfaces[Owner].LastWriteFenceId[0] == Fence);
            HOST_CHECK(Sources[Owner].LastRefFenceId[0] == Fence);
            HOST_CHECK(!Sources[Owner].LastWriteFenceId[0]);
        }
        else
            HOST_CHECK(!Surfaces[Owner].LastWriteFenceId[0]);
        if (Dropped)
            HOST_CHECK(!Queue.DmaFlipActive && !Devices[Owner].PresentStatsCount[0]);
        else if (Tracker->RefreshPresentId)
        {
            HOST_CHECK(Devices[Owner].PresentStatsCount[0] == 1);
            if (Args->Flags.Flip)
            {
                HOST_CHECK(Queue.DmaFlipActive && Queue.FlipPresentId == Owner);
                HOST_CHECK(Queue.FlipEpoch == 3 && Queue.FrameEpoch != 3);
            }
            else
                HOST_CHECK(Published[Owner] == (Args->Flags.Resubmission ? Packet->WithdrawnFence : Fence) && Damage[Owner] == 1);
        }
        else
            HOST_CHECK(!Damage[Owner] && !Published[Owner] && !Devices[Owner].PresentStatsCount[0]);
        if (CancelOnSubmit)
            VidSchCancelContextPackets(&Adapter, Packet->Context, STATUS_CANCELLED);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY SubmitPhysical(HANDLE Handle, const DXGKARG_SUBMITCOMMAND *Args)
{
    HOST_CHECK(Calls && Args->SubmissionFenceId > Last);
    Last = Submitted[(PDXGKRNL_CONTEXT)Args->hContext - Contexts] = Args->SubmissionFenceId;
    HeldOnCard = Adapter.SharedSurfaceRundown.Count != 0;
    return STATUS_SUCCESS;
}

static VOID Start(VOID)
{
    DXGMMS2_PRIORITY_INTERFACE Extended = {0};
    DXGMMS2_SCHEDULER_INTERFACE_V1 *Interface = &Extended.Scheduler;

    Baseline = HostPoolAllocations - HostPoolFrees;
    RtlZeroMemory(&Provider, sizeof(Provider));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Queue, sizeof(Queue));
    RtlZeroMemory(&Engine, sizeof(Engine));
    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(Devices, sizeof(Devices));
    RtlZeroMemory(Contexts, sizeof(Contexts));
    RtlZeroMemory(Surfaces, sizeof(Surfaces));
    RtlZeroMemory(Sources, sizeof(Sources));
    RtlZeroMemory(Clients, sizeof(Clients));
    RtlZeroMemory(Buffers, sizeof(Buffers));
    RtlZeroMemory(Submitted, sizeof(Submitted));
    RtlZeroMemory(Published, sizeof(Published));
    RtlZeroMemory(Damage, sizeof(Damage));
    RtlZeroMemory(Cancelled, sizeof(Cancelled));
    RtlZeroMemory(Completed, sizeof(Completed));
    RtlZeroMemory(Freed, sizeof(Freed));
    RtlZeroMemory(Retired, sizeof(Retired));
    RtlZeroMemory(Adapter.SourceScanStates, sizeof(Adapter.SourceScanStates));
    Adapter.SharedSurfaceGeneration = 5;
    Frames = 0;
    Request = Last = Calls = Retry = Yields = 0;
    Split = Refuse = CancelOnSubmit = Immediate = FALSE;
    HostSetInterruptTime(100);
    Provider.Signature = DXGMMS2_ADAPTER_SIGNATURE;
    Provider.State = Dxgmms2AdapterStarted;
    Dxgmms2TimelineInitialize(&Provider.Timeline);
    HOST_CHECK(Dxgmms2TimelineStart(&Provider.Timeline, 1) == STATUS_SUCCESS);
    Dxgmms2SchedulerInitializeContext(&Provider);
    HOST_CHECK(Dxgmms2SchedulerStartAdapter(&Provider, 1) == STATUS_SUCCESS);
    Interface->Size = sizeof(Extended);
    Interface->Version = DXGMMS2_SCHEDULER_VERSION_1;
    HOST_CHECK(Dxgmms2QuerySchedulerInterface((DXGMMS2_ADAPTER_HANDLE)&Provider, Interface) == STATUS_SUCCESS);
    Adapter.Mms2SchedulerInterface = *Interface;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2Timeline.Size = sizeof(Adapter.Mms2Timeline);
    Adapter.Mms2Timeline.Version = DXGMMS2_SCHEDULER_TIMELINE_VERSION_1;
    HOST_CHECK(Dxgmms2QuerySchedulerTimelineInterface((DXGMMS2_ADAPTER_HANDLE)&Provider, &Adapter.Mms2Timeline) == STATUS_SUCCESS);
    DxgkpPublishMms2TimelineCalls(&Adapter);
    Adapter.SubmittedFenceIdentityEpoch = 1;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Adapter;
    Adapter.NodeCount = 1;
    Adapter.VidSchContext = &Scheduler;
    Adapter.TdrCompletionNotificationsEnabled = 1;
    Adapter.SchedulingCaps.PreemptionAware = 1;
    Adapter.SchedulingCaps.MultiEngineAware = 1;
    Adapter.DriverCaps.Caps.PreemptionCaps.GraphicsPreemptionGranularity = D3DKMDT_GRAPHICS_PREEMPTION_PRIMITIVE_BOUNDARY;
    Adapter.DriverCaps.Caps.PreemptionCaps.ComputePreemptionGranularity = D3DKMDT_COMPUTE_PREEMPTION_DMA_BUFFER_BOUNDARY;
    Miniport.InitData.s.DxgkDdiSubmitCommandVirtual = Submit;
    Miniport.InitData.s.DxgkDdiSubmitCommand = SubmitPhysical;
    Miniport.InitData.s.DxgkDdiPresent = Present;
    Miniport.InitData.s.DxgkDdiPreemptCommand = Preempt;
    KeInitializeMutex(&Adapter.SubmissionOrderMutex, 0);
    KeInitializeEvent(&Adapter.SubmitDmaReservationsDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.FenceProgressEvent, NotificationEvent, FALSE);
    ExInitializeRundownProtection(&Adapter.SharedSurfaceRundown);
    ExInitializeFastMutex(&Adapter.RetiredBackingLock);
    InitializeListHead(&Adapter.RetiredBackingListHead);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    InitializeListHead(&Adapter.SubmitDmaRetireListHead);
    InitializeListHead(&Adapter.DmaBufferDestroyListHead);
    InitializeListHead(&Adapter.PagingBufferPoolList);
    ExInitializeWorkItem(&Adapter.SubmitDmaRetireWorkItem, DxgkpRetireSubmittedDmaBuffersWorker, &Adapter);
    Adapter.PresentQueues = &Queue;
    Adapter.PresentQueueCount = 1;
    Queue.Adapter = &Adapter;
    Queue.HiddenEpoch = 3;
    KeInitializeMutex(&Queue.ExecutionMutex, 0);
    Scheduler.PreemptionCaps = Adapter.DriverCaps.Caps.PreemptionCaps;
    Scheduler.BeginPreemption = Extended.BeginPreemption;
    Scheduler.Adapter = &Adapter;
    Scheduler.EngineCount = 1;
    Scheduler.Engines = &Engine;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    Engine.Adapter = &Adapter;
    Engine.Scheduler = &Scheduler;
    InitializeListHead(&Engine.ActivePacketList);
    KeInitializeTimer(&Engine.TdrTimer);
    KeInitializeEvent(&Engine.PreemptionCompletedEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Engine.CompletionEvent, SynchronizationEvent, FALSE);
    for (ULONG Id = 1; Id < RTL_NUMBER_OF(Devices); ++Id)
    {
        PDXGKRNL_DEVICE D = &Devices[Id];
        PDXGKRNL_CONTEXT C = &Contexts[Id];
        PDXGKVMM_ALLOCATION A;
        D->Adapter = &Adapter;
        D->ProcessRecord = &Process;
        D->hMiniportDevice = D;
        D->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
        D->PriorityClass = D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL;
        ExInitializeFastMutex(&D->DeviceMutex);
        InitializeListHead(&D->ContextListHead);
        InsertTailList(&D->ContextListHead, &C->ContextListEntry);
        DxgkDeviceWorkCoreInitializeLedger(&D->WorkLedger, NULL);
        DxgkDevicePresentLimitInitialize(&D->PresentLimit, 1);
        C->Device = D;
        C->VirtualAddressing = TRUE;
        C->hMiniportContext = C;
        C->ContextInfo.DmaBufferSize = sizeof(ULONG);
        ExInitializeRundownProtection(&C->StreamAdmissionRundown);
        for (ULONG Slot = 0; Slot < 2; ++Slot)
        {
            A = Slot ? &Sources[Id] : &Surfaces[Id];
            A->Adapter = &Adapter;
            A->MiniportHandle = A;
            A->SubmissionResidencyPinCount = 1;
            KeInitializeMutex(&A->ResidencyLock, 0);
            InitializeListHead(&A->TrackedSubmissions);
        }
    }
}

static NTSTATUS Drain(ULONG Id, BOOLEAN Flip)
{
    PDXGKRNL_PRESENT_ENTRY Entry = &Queue.Entries[0];
    PDXGKVMM_ALLOCATION Surface = &Surfaces[Id];

    HOST_CHECK(!Queue.Count);
    Queue.Head = 0;
    Queue.Tail = Queue.Count = 1;
    Entry->Device = &Devices[Id];
    Entry->Context = &Contexts[Id];
    DxgkReferenceDevice(Entry->Device);
    DxgkReferenceContext(Entry->Context);
    Entry->PresentId = Id;
    Entry->Type = Flip ? DxgkPresentTypeFlip : DxgkPresentTypeBlt;
    Entry->PresentLimitReservationOwned = DxgkPresentLimitCoreTryReserve(DxgkDevicePresentLimitForSource(&Devices[Id].PresentLimit, 0));
    HOST_CHECK(Entry->PresentLimitReservationOwned);
    Entry->SourceGpuOnly = TRUE;
    ++Surface->ReferenceCount;
    Surface->LogicalReferenceCount = 1;
    if (Flip)
    {
        Entry->SourceAllocation = Entry->SourceOpenBindingReference = Surface;
        Entry->SourceOpenBindingHandle = Surface;
        if (JobOpens[Id][0])
        {
            Surface->LogicalReferenceCount = 0;
            Entry->SourceOpenBindingReference = JobOpens[Id][0];
            HOST_CHECK(DxgkVidMmDuplicateLogicalReference(JobOpens[Id][0]));
        }
        Entry->hSource = Id;
        Entry->UsesSharedSurface = TRUE;
        Entry->SharedSurface.Generation = Adapter.SharedSurfaceGeneration;
    }
    else
    {
        Sources[Id].ReferenceCount = Sources[Id].LogicalReferenceCount = 1;
        Entry->SourceAllocation = Entry->SourceOpenBindingReference = &Sources[Id];
        Entry->SourceOpenBindingHandle = &Sources[Id];
        Entry->hSource = Id + 8;
        Surface->RedirectionSurfaceHandle = (ULONG_PTR)Surface;
        Entry->DestinationAllocation = Entry->DestinationOpenBindingReference = Surface;
        Entry->DestinationOpenBindingHandle = Surface;
        Entry->hDestination = Id;
        Entry->RedirectedBltPresentAdmitted = TRUE;
        Entry->RedirectedBltWork = Surface;
        Entry->DstSubRects = ExAllocatePoolZero(NonPagedPool, sizeof(RECT), TAG_DXGK_PRESENT);
        HOST_CHECK(Entry->DstSubRects != NULL);
        Entry->DstSubRectCount = 1;
        Entry->DstSubRects[0].right = Id + 20;
    }
    HOST_CHECK(DxgkDeviceWorkCreate(Entry->Device, FALSE, &Entry->DeviceWork) == STATUS_SUCCESS);
    HOST_CHECK(DxgkDeviceWorkActivate(Entry->DeviceWork) == STATUS_SUCCESS);
    return DxgkpProcessPresentQueue(&Adapter, 0, Id);
}

static VOID Client(ULONG Id, LONG Priority)
{
    PVIDSCH_DMA_PACKET Packet = &Clients[Id];
    ULONG Fence;
    Jobs[Id] = Packet;
    Packet->Device = &Devices[Id];
    Packet->Device->PriorityClass = Priority;
    Packet->Context = &Contexts[Id];
    Packet->ContextOrderOperation = (PVOID)Packet;
    Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    Packet->ContextOrderAbortStatus = STATUS_PENDING;
    Packet->ReferenceCount = 2;
    Packet->OwnerEngine = &Engine;
    InitializeListHead(&Packet->ActiveEngineEntry);
    Packet->UnboundFence = TRUE;
    Packet->VirtualAddressing = TRUE;
    Packet->DmaBufferGpuVa = Id;
    Packet->SubmissionFenceId = DxgkAllocateSubmissionFenceId(&Adapter);
    Packet->FenceIdentityReserved = TRUE;
    HOST_CHECK(DxgkReserveSubmissionFenceIdentity(&Adapter, 0, Packet->SubmissionFenceId, &Packet->FenceIdentityEpoch));
    HOST_CHECK(VidSchpAdmitPacket(&Adapter, Packet, 0, &Fence) == STATUS_SUCCESS);
}

static VOID Dispatch(ULONG Id)
{
    PVIDSCH_DMA_PACKET Packet = Jobs[Id];
    HOST_CHECK(Packet != NULL);
    if (!Packet)
        return;
    if (Packet->ContextOrderState == VIDSCH_CONTEXT_ORDER_SUBMITTED)
        HOST_CHECK(VidSchDispatchContextOrderPacketResubmission(Packet));
    else
    {
        if (Packet->ContextOrderState == VIDSCH_CONTEXT_ORDER_ADMITTED)
        {
            HOST_CHECK(VidSchIsContextOrderPacketDispatchable(Packet));
            Packet->ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
        }
        VidSchDispatchClaimedContextOrderPacket(Packet);
    }
    HOST_CHECK(Submitted[Id] || Refuse);
}

static VOID Interrupt(ULONG Fence, ULONG Preemption)
{
    DXGKARGCB_NOTIFY_INTERRUPT_DATA Data = { .InterruptType = DXGK_INTERRUPT_DMA_COMPLETED };
    KIRQL Old;
    if (Preemption)
    {
        Data.InterruptType = DXGK_INTERRUPT_DMA_PREEMPTED;
        Data.DmaPreempted.PreemptionFenceId = Preemption;
        Data.DmaPreempted.LastCompletedFenceId = Fence;
    }
    else
        Data.DmaCompleted.SubmissionFenceId = Fence;
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    VidSchNotifyInterrupt(&Adapter, &Data);
    VidSchNotifyDpc(&Adapter);
    KeLowerIrql(Old);
    DxgkRetireCompletedDmaBuffers(&Adapter);
    HostRunWorkItems();
}

static VOID CheckWaiting(ULONG Id)
{
    PDXGKVMM_ALLOCATION Surface = &Surfaces[Id];
    HOST_CHECK(Jobs[Id] && !Jobs[Id]->SubmissionFenceId && !Jobs[Id]->TrackerReservation->SubmissionFenceId);
    HOST_CHECK(DxgkPresentLimitCoreGetReserved(DxgkDevicePresentLimitForSource(&Devices[Id].PresentLimit, 0)) == 1);
    HOST_CHECK(!DxgkDeviceWorkCoreIsEmpty(&Devices[Id].WorkLedger));
    HOST_CHECK(!Surface->RedirectionSubmittedFenceId[0]);
    if (Sources[Id].ReferenceCount)
    {
        HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Sources[Id], TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
        HOST_CHECK(DxgkVidMmWaitForTrackedSubmissionsEx(&Sources[Id], TRUE, TRUE) == STATUS_SUCCESS);
        HOST_CHECK(DxgkVidMmWaitForTrackedSubmissionsEx(Surface, TRUE, TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    }
    HOST_CHECK(!Published[Id] && !Damage[Id] && !Devices[Id].PresentStatsCount[0]);
    HOST_CHECK(!Surface->LastRefFenceId[0] && !Surface->LastWriteFenceId[0]);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(Surface, TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, Surface, 0, NULL) == STATUS_IO_TIMEOUT);
}

static VOID End(VOID)
{
    HostRunWorkItems();
    while (!IsListEmpty(&Adapter.PagingBufferPoolList))
    {
        PDXGKRNL_DMA_BUFFER Buffer = CONTAINING_RECORD(RemoveHeadList(&Adapter.PagingBufferPoolList), DXGKRNL_DMA_BUFFER, CacheListEntry);
        ++Freed[Buffer - Buffers];
    }
    for (ULONG Id = 1; Id < RTL_NUMBER_OF(Devices); ++Id)
    {
        HOST_CHECK(!Jobs[Id]);
        HOST_CHECK(!Devices[Id].ReferenceCount && !Contexts[Id].ReferenceCount);
        HOST_CHECK(!Surfaces[Id].ReferenceCount && !Surfaces[Id].LogicalReferenceCount);
        HOST_CHECK(Surfaces[Id].SubmissionResidencyPinCount == 1);
        HOST_CHECK(!Sources[Id].ReferenceCount && !Sources[Id].LogicalReferenceCount);
        HOST_CHECK(Sources[Id].SubmissionResidencyPinCount == 1);
        HOST_CHECK(!DxgkPresentLimitCoreGetReserved(DxgkDevicePresentLimitForSource(&Devices[Id].PresentLimit, 0)));
        HOST_CHECK(Freed[Id] == !!Buffers[Id].VirtualAddress);
        HOST_CHECK(DxgkDeviceWorkCoreIsEmpty(&Devices[Id].WorkLedger));
    }
    HOST_CHECK(!Provider.SchedulerCore.TotalPackets && !Provider.Timeline.LiveIdentityCount);
    HOST_CHECK(!Adapter.SubmitDmaActiveReservations && !Adapter.PresentQueueActiveCalls);
    HOST_CHECK(!Calls && !Adapter.VidSchActiveCalls && !Process.InFlightSubmissions);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Baseline);
}

static VOID CheckPriority(VOID)
{
    Start();
    Client(1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    CheckWaiting(2);
    Client(3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Client(4, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    HOST_CHECK(!VidSchIsContextOrderPacketDispatchable(Jobs[4]));
    HOST_CHECK(Request != 0);
    if (Request)
    {
        Interrupt(0, Request);
        Dispatch(4);
        HOST_CHECK(Request == 2 && Submitted[4] == 3);
        Dispatch(1);
        Interrupt(Submitted[4], 0);
        Dispatch(2);
        if (!Request)
            Interrupt(Submitted[2], 0);
        else
            Interrupt(Submitted[1], 0);
        Dispatch(3);
        HOST_CHECK(Published[2] == 5 && Submitted[2] == 5);
        HOST_CHECK(DxgkVidMmWaitForTrackedSubmissionsEx(&Surfaces[2], TRUE, TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
        Interrupt(Last, 0);
    }
    else
    {
        Interrupt(1, 0);
        Dispatch(2);
        Dispatch(4);
        if (!Request)
            Interrupt(Submitted[2], 0);
        else
            Interrupt(Submitted[1], 0);
        Dispatch(3);
        Interrupt(Last, 0);
    }
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    End();
}

static VOID CheckCancellation(BOOLEAN Destroy)
{
    Start();
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Drain(3, FALSE) == STATUS_SUCCESS);
    CheckWaiting(2);
    CheckWaiting(3);
    PVIDSCH_DMA_PACKET Held = Jobs[2];
    VidSchReferenceContextOrderPacket(Held);
    if (Destroy)
    {
        Devices[2].Destroying = 1;
        Devices[2].ExecutionState = D3DKMT_DEVICEEXECUTION_STOPPED;
        VidSchCancelDevicePackets(&Adapter, &Devices[2], STATUS_DEVICE_REMOVED);
    }
    else
        VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
    HOST_CHECK(Cancelled[2] == 1 && !Damage[2] && !Published[2]);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    HOST_CHECK(DxgkDeviceWorkCoreIsEmpty(&Devices[2].WorkLedger));
    VidSchDereferenceContextOrderPacket(Held);
    CheckWaiting(3);
    CancelOnSubmit = TRUE;
    Dispatch(3);
    HOST_CHECK(Submitted[3] == 1 && Published[3] == 1);
    HOST_CHECK(!Completed[3] && !Cancelled[3]);
    HOST_CHECK(Queue.PresentedFrameCount == 1);
    Interrupt(Last, 0);
    End();
}

static VOID CheckReset(VOID)
{
    Start();
    HOST_CHECK(Drain(2, TRUE) == STATUS_SUCCESS);
    CheckWaiting(2);
    HOST_CHECK(!Queue.DmaFlipActive && !Queue.FlipPresentId && !Queue.PresentedFrameCount);
    Dispatch(2);
    HOST_CHECK(Drain(3, FALSE) == STATUS_SUCCESS);
    CheckWaiting(3);
    Client(4, D3DKMT_SCHEDULINGPRIORITYCLASS_REALTIME);
    (VOID)VidSchIsContextOrderPacketDispatchable(Jobs[4]);
    HOST_CHECK(!Request && Published[2] == 0 && Submitted[2] == 1);
    PVIDSCH_DMA_PACKET Held = Jobs[3];
    VidSchReferenceContextOrderPacket(Held);
    VidSchAbortAllPackets(&Adapter, STATUS_DEVICE_REMOVED);
    DxgkReleaseTrackedDmaBuffers(&Adapter, FALSE);
    HOST_CHECK(Provider.Timeline.LiveIdentityCount == 0);
    VidSchDereferenceContextOrderPacket(Held);
    DxgkResetSubmittedFenceIdentities(&Adapter);
    HOST_CHECK(Cancelled[3] == 1 && !Published[3] && !Damage[3]);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[3], TRUE) == STATUS_SUCCESS);
    End();
}

static VOID CheckDependency(VOID)
{
    DXGMMS2_CREATE_CONTEXT_STREAM_INFO_V1 Info = {0};
    DXGMMS2_ADMIT_CONTEXT_WAIT_V1 Wait = {sizeof(Wait), DXGMMS2_CONTEXT_STREAM_VERSION_1, 0, 0, 7, 1, 1};
    DXGMMS2_CONTEXT_ACTION_V1 Action = {0};
    DXGMMS2_CONTEXT_RETIREMENT_V1 Records[2];
    ULONGLONG Sequence;
    ULONG Count;

    Start();
    Dxgmms2ContextStreamManagerInitialize(&Manager);
    HOST_CHECK(Dxgmms2ContextStreamManagerStart(&Manager, 1) == STATUS_SUCCESS);
    Info.Size = sizeof(Info);
    Info.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Info.QueueDepth = 4;
    HOST_CHECK(Dxgmms2ContextStreamCreate(&Manager, &Info, &Stream) == STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2ContextStreamAdmitWait(&Manager, Stream, &Wait, &Sequence) == STATUS_SUCCESS);
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    Action.Size = sizeof(Action);
    Action.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    HOST_CHECK(Dxgmms2ContextStreamClaimNextAction(&Manager, Stream, &Action) == STATUS_SUCCESS);
    HOST_CHECK(Action.Type == Dxgmms2ContextActionWait && Action.Sequence == Sequence);
    HOST_CHECK(Dxgmms2ContextStreamCommitAction(&Manager, Stream, Sequence, Action.ClaimToken, STATUS_PENDING) == STATUS_PENDING);
    Client(3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    if (VidSchIsContextOrderPacketDispatchable(Jobs[3]))
    {
        Dispatch(3);
        Interrupt(Last, 0);
    }
    HOST_CHECK(Submitted[3] == 1);
    CheckWaiting(2);
    HOST_CHECK(Dxgmms2ContextStreamResolveWait(&Manager, Stream, Sequence, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2ContextStreamClaimNextAction(&Manager, Stream, &Action) == STATUS_SUCCESS);
    HOST_CHECK(Action.Type == Dxgmms2ContextActionWork && Action.ClientTag == 2);
    Dispatch(2);
    HOST_CHECK(Submitted[2] == 2);
    HOST_CHECK(Dxgmms2ContextStreamCommitAction(&Manager, Stream, Action.Sequence, Action.ClaimToken, STATUS_SUCCESS) == STATUS_SUCCESS);
    Interrupt(Last, 0);
    if (!Submitted[3])
    {
        Dispatch(3);
        Interrupt(Last, 0);
    }
    HOST_CHECK(Dxgmms2ContextStreamCompleteWork(&Manager, Stream, Action.Sequence, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(Dxgmms2ContextStreamDrainRetirements(&Manager, Stream, Records, 2, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == 2 && Records[1].ClientTag == 2);
    HOST_CHECK(Dxgmms2ContextStreamDestroy(&Manager, Stream) == STATUS_SUCCESS);
    Stream = NULL;
    End();
}

static VOID CheckRetry(VOID)
{
    Start();
    Retry = 1;
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Yields == 1);
    Refuse = TRUE;
    Dispatch(2);
    Refuse = FALSE;
    CheckWaiting(2);
    Dispatch(2);
    HOST_CHECK(Published[2] == 1 && Submitted[2] == 1 && Damage[2] == 1);
    Interrupt(Last, 0);
    End();
}

static VOID CheckSplit(VOID)
{
    Start();
    Split = TRUE;
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    CheckWaiting(2);
    HOST_CHECK(Jobs[6] && !Jobs[6]->TrackerReservation->SubmissionFenceId);
    Dispatch(2);
    Interrupt(Last, 0);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissionsEx(&Surfaces[2], TRUE, TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    Dispatch(6);
    HOST_CHECK(Published[2] == 2 && Damage[2] == 1);
    Interrupt(Last, 0);
    End();
}

static VOID CheckFull(VOID)
{
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched;
    Start();
    Sched = &Adapter.Mms2SchedulerInterface;
    for (ULONG Index = 0; Index < DXGMMS2_SCHED_MAX_PACKETS; ++Index)
        HOST_CHECK(Sched->ReserveSlot(Sched->SchedulerHandle, 0) == STATUS_SUCCESS);
    HOST_CHECK(Drain(2, FALSE) == STATUS_DEVICE_BUSY);
    HOST_CHECK(!Published[2] && Cancelled[2] == 1);
    HOST_CHECK(!Provider.Timeline.NextFenceId);
    for (ULONG Index = 0; Index < DXGMMS2_SCHED_MAX_PACKETS; ++Index)
        Sched->ReleaseSlot(Sched->SchedulerHandle, 0);
    HOST_CHECK(Drain(3, FALSE) == STATUS_SUCCESS);
    Dispatch(3);
    HOST_CHECK(Submitted[3] == 1);
    Interrupt(Last, 0);
    End();
}

static VOID CheckFailures(VOID)
{
    for (LONG Fail = 0; Fail < 12; ++Fail)
    {
        NTSTATUS Status;
        Start();
        HostPoolFailAfter = Fail + 2;
        Status = Drain(2, FALSE);
        HostPoolFailAfter = -1;
        if (NT_SUCCESS(Status))
        {
            VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
            End();
            HOST_CHECK(Fail >= 4);
            return;
        }
        HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(!Damage[2] && Cancelled[2] == 1 && !Published[2]);
        HOST_CHECK(!Provider.Timeline.NextFenceId);
        End();
    }
    HOST_CHECK(FALSE);
}

static VOID CheckFlipRotation(VOID)
{
    Start();
    HOST_CHECK(Drain(2, TRUE) == STATUS_SUCCESS);
    CheckWaiting(2);
    Client(3, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    if (VidSchIsContextOrderPacketDispatchable(Jobs[3]))
    {
        Dispatch(3);
        Interrupt(Last, 0);
    }
    HOST_CHECK(Submitted[3] == 1 && !Queue.DmaFlipActive && !Queue.PresentedFrameCount);
    Dispatch(2);
    HOST_CHECK(Submitted[2] == 2 && Surfaces[2].LastRefFenceId[0] == 2);
    HOST_CHECK(Queue.PresentedFrameCount == 1 && Queue.FlipPresentId == 2);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    Interrupt(Last, 0);
    if (!Submitted[3])
    {
        Dispatch(3);
        Interrupt(Last, 0);
    }
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    End();
}

static VOID CheckReservationFailure(BOOLEAN Close)
{
    Start();
    HoldMarker = TRUE;
    CloseAdmission = Close;
    InterlockedExchange(&Adapter.SubmittedFenceIdentityResetting, !Close);
    HOST_CHECK(Drain(2, FALSE) == (Close ? STATUS_DEVICE_NOT_READY : STATUS_DEVICE_BUSY));
    InterlockedExchange(&Adapter.SubmittedFenceIdentityResetting, 0);
    CloseAdmission = FALSE;
    if (Close)
        HOST_CHECK(Dxgmms2SchedulerSetAdmission((DXGMMS2_SCHEDULER_HANDLE)&Provider, TRUE) == STATUS_SUCCESS);
    HoldMarker = FALSE;
    HOST_CHECK(!Adapter.SubmitDmaActiveReservations && !Provider.Timeline.NextFenceId);
    HOST_CHECK(!Published[2] && Cancelled[2] == 1 && !Damage[2]);
    HOST_CHECK(Surfaces[2].SubmissionResidencyPinCount == 1);
    if (Marker)
    {
        VidSchDereferenceContextOrderPacket(Marker);
        Marker = NULL;
    }
    HOST_CHECK(Drain(3, FALSE) == STATUS_SUCCESS);
    Dispatch(3);
    HOST_CHECK(Submitted[3] == 1);
    Interrupt(Last, 0);
    End();
}

static VOID CheckReturnedClaim(VOID)
{
    KIRQL Old;
    PDXGMMS2_SCHEDULER_INTERFACE_V1 Sched;
    PVIDSCH_DMA_PACKET Held;

    Start();
    Sched = &Adapter.Mms2SchedulerInterface;
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    Held = Jobs[2];
    VidSchReferenceContextOrderPacket(Held);
    HOST_CHECK(VidSchIsContextOrderPacketDispatchable(Held));
    HOST_CHECK(!VidSchpKickEngine(&Engine, NULL));
    HOST_CHECK(!Held->SchedulerClaimToken && !Submitted[2]);
    CheckWaiting(2);
    HOST_CHECK(Sched->CancelOwnerPackets(Sched->SchedulerHandle, (ULONG_PTR)&Contexts[2], STATUS_CANCELLED) == STATUS_SUCCESS);
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    HOST_CHECK(VidSchpDrainRetirements(&Adapter) == 1);
    KeLowerIrql(Old);
    HostRunWorkItems();
    HOST_CHECK(Cancelled[2] == 1 && !Published[2] && !Damage[2]);
    HOST_CHECK(DxgkDeviceWorkCoreIsEmpty(&Devices[2].WorkLedger));
    VidSchDereferenceContextOrderPacket(Held);
    End();
}

static VOID CheckStop(VOID)
{
    Start();
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 1);
    HOST_CHECK(KeReadStateEvent(&Adapter.SubmitDmaReservationsDrainedEvent));
    if (KeReadStateEvent(&Adapter.SubmitDmaReservationsDrainedEvent))
        DxgkWaitForSubmitDmaReservations(&Adapter);
    VidSchAbortAllPackets(&Adapter, STATUS_DEVICE_REMOVED);
    HOST_CHECK(!Published[2] && Cancelled[2] == 1);
    End();
}

/* Rendering that waits for its context's signal holds up neither a stop nor a sleep */
static VOID CheckStopRendering(VOID)
{
    DXGKRNL_TRACK_DMA_ARGS Args = {0};
    ULONG Fence = 0;

    Start();
    HOST_CHECK(DxgkAllocateVirtualDmaBufferWithPrivateData(&Devices[2], sizeof(ULONG), 0, 0, &Args.DmaBuffer) == STATUS_SUCCESS);
    Args.DmaBuffer->SubmissionEndOffset = sizeof(ULONG);
    Args.Device = &Devices[2];
    Args.Context = &Contexts[2];
    Rendering = TRUE;
    HOST_CHECK(VidSchSubmitCommandTracked(&Adapter, 0, 0, &Buffers[2], NULL, 0, NULL, 0, NULL, 0, &Devices[2], &Contexts[2], 0, &Args, 0, 0, &Fence) == STATUS_SUCCESS);
    Rendering = FALSE;
    HOST_CHECK(Fence != 0 && Jobs[2] != NULL && !Submitted[2]);
    InterlockedExchange(&Adapter.SubmitDmaStopping, 1);
    HOST_CHECK_MSG(KeReadStateEvent(&Adapter.SubmitDmaReservationsDrainedEvent), "a stop waits for rendering that waits for a signal");
    if (KeReadStateEvent(&Adapter.SubmitDmaReservationsDrainedEvent))
        DxgkWaitForSubmitDmaReservations(&Adapter);
    VidSchAbortAllPackets(&Adapter, STATUS_DEVICE_REMOVED);
    HOST_CHECK(!Adapter.SubmitDmaActiveReservations && Completed[2] == 1);
    End();
}

/* After a power loss a source waits for its first new frame, although it showed one before */
static VOID CheckWakeVisibility(VOID)
{
    LONG Epoch;

    Start();
    KeInitializeMutex(&Queue.MmioPresentMutex, 0);
    KeInitializeEvent(&Adapter.PresentStopEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter.PresentQueueCallsDrainedEvent, NotificationEvent, TRUE);
    InitializeListHead(&Queue.MmioUnconfirmedList);
    Epoch = DxgkPresentGetSourceEpoch(&Adapter, 0);
    DxgkPresentAccountFrame(&Adapter, 0, Epoch);
    HOST_CHECK(!DxgkPresentDeferVisibility(&Adapter, 0));
    InterlockedOr(&Adapter.DeferredVisibleSourceMask, 1);
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    InterlockedExchange(&Adapter.PresentQueueStopping, 1);
    DxgkPresentStopScanout(&Adapter);
    HOST_CHECK(Adapter.DeferredVisibleSourceMask == 0);
    DxgkPresentResume(&Adapter);
    Adapter.KmdExclusiveOwnerThread = NULL;
    HOST_CHECK_MSG(DxgkPresentDeferVisibility(&Adapter, 0), "a source becomes visible before it has a frame");
    DxgkPresentAccountFrame(&Adapter, 0, Epoch);
    HOST_CHECK_MSG(DxgkPresentDeferVisibility(&Adapter, 0), "a frame from before the power loss makes it visible");
    DxgkPresentAccountFrame(&Adapter, 0, DxgkPresentGetSourceEpoch(&Adapter, 0));
    HOST_CHECK(!DxgkPresentDeferVisibility(&Adapter, 0) && Adapter.DeferredVisibleSourceMask == 0);
    End();
}

static VOID CheckImmediate(VOID)
{
    Start();
    Immediate = TRUE;
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Submitted[2] == 1 && Published[2] == 1 && Damage[2] == 1);
    HOST_CHECK(!DxgkPresentLimitCoreGetReserved(DxgkDevicePresentLimitForSource(&Devices[2].PresentLimit, 0)));
    Interrupt(Last, 0);
    End();
}

static VOID CheckWaitingReplay(VOID)
{
    ULONG RequestId;

    Start();
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    Dispatch(2);
    Client(1, D3DKMT_SCHEDULINGPRIORITYCLASS_NORMAL);
    Dispatch(1);
    HOST_CHECK(VidSchPreemptTimedOutEngine(&Adapter, 0, 0, 1, &RequestId) == STATUS_SUCCESS);
    HOST_CHECK(RequestId == 3 && Request == RequestId);
    Interrupt(0, Request);
    HOST_CHECK(Jobs[2]->TrackerReservation->SubmissionFenceId == 5);
    if (Jobs[2]->TrackerReservation->SubmissionFenceId != 5)
        return;
    Dispatch(1);
    HOST_CHECK(Submitted[1] == 4);
    Request = 0;
    HOST_CHECK(VidSchPreemptTimedOutEngine(&Adapter, 0, 0, 4, &RequestId) == STATUS_SUCCESS);
    HOST_CHECK(RequestId == 6 && Request == RequestId);
    PDXGMMS2_SCHED_PACKET Waiting = CONTAINING_RECORD(Provider.SchedulerCore.Engines[0].RunQueue.Blink, DXGMMS2_SCHED_PACKET, Entry);
    HOST_CHECK(Waiting->PacketCookie == (ULONG_PTR)Jobs[2] && !Waiting->Dispatched);
    HOST_CHECK(Waiting->SubmissionFenceId == Jobs[2]->TrackerReservation->SubmissionFenceId);
    HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, 5));
    if (Waiting->SubmissionFenceId != 5)
        return;
    Interrupt(0, Request);
    HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, 5));
    HOST_CHECK(Jobs[2]->TrackerReservation->SubmissionFenceId == 7);
    Dispatch(2);
    HOST_CHECK(Submitted[2] == 7 && Damage[2] == 1);
    Interrupt(Last, 0);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    Dispatch(1);
    Interrupt(Last, 0);
    End();
}

static VOID CheckBoundReplay(BOOLEAN Cancel)
{
    ULONG RequestId;

    Start();
    HOST_CHECK(Drain(2, FALSE) == STATUS_SUCCESS);
    Dispatch(2);
    HOST_CHECK(Published[2] == 1 && Submitted[2] == 1);
    HOST_CHECK(VidSchPreemptTimedOutEngine(&Adapter, 0, 0, 1, &RequestId) == STATUS_SUCCESS);
    HOST_CHECK(RequestId == 2 && Request == RequestId);
    Interrupt(0, Request);
    HOST_CHECK(!DxgkIsSubmittedFenceIdentity(&Adapter, 0, 1));
    HOST_CHECK(Jobs[2]->TrackerReservation->SubmissionFenceId == 3);
    HOST_CHECK(Surfaces[2].LastRefFenceId[0] == 3 && Surfaces[2].LastWriteFenceId[0] == 3);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    if (Cancel)
    {
        VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
        HostRunWorkItems();
        HOST_CHECK(IsListEmpty(&Adapter.SubmitDmaListHead));
    }
    else
    {
        Dispatch(2);
        HOST_CHECK(Submitted[2] == 3 && Damage[2] == 1);
        HOST_CHECK(Surfaces[2].RedirectionSubmittedFenceId[0] == Submitted[2]);
        Interrupt(Last, 0);
        HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    }
    End();
}

static VOID ChangeScreens(BOOLEAN Altered, BOOLEAN PathLost)
{
    ExWaitForRundownProtectionRelease(&Adapter.SharedSurfaceRundown);
    ++Adapter.SharedSurfaceGeneration;
    if (Altered)
        Adapter.SourceScanStates[0].Generation = Adapter.SharedSurfaceGeneration;
    Adapter.SourceScanStates[0].PathLost = PathLost;
    ExReInitializeRundownProtection(&Adapter.SharedSurfaceRundown);
}

typedef enum { NoChange, ChangeOfNothing, AlteredSource, LostPath, RunningChange, DestroyedSurface,
               WithoutPath, FromPrimary, FromShadow, KeptPrimary, ReplacedPrimary, MovedPrimary, DestroyedPrimary } SURFACE_CHANGE;

static VOID CheckSurface(SURFACE_CHANGE Kind, const char *Name)
{
    const BOOLEAN Refused = Kind == AlteredSource || Kind == LostPath || Kind == RunningChange;
    BOOLEAN Running = FALSE;

    Start();
    HOST_CHECK(Drain(2, TRUE) == STATUS_SUCCESS);
    CheckWaiting(2);
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: a flip that waits for its turn holds the shared surface", Name);
    if (Adapter.SharedSurfaceRundown.Count == 0)
    {
        if (Kind == ChangeOfNothing || Kind == AlteredSource || Kind == LostPath)
            ChangeScreens(Kind != ChangeOfNothing, Kind == LostPath);
        else if (Kind == RunningChange)
        {
            Running = TRUE;
            ExWaitForRundownProtectionRelease(&Adapter.SharedSurfaceRundown);
        }
    }
    if (Kind == DestroyedSurface)
    {
        ++Surfaces[2].ReferenceCount;
        InterlockedExchange(&Surfaces[2].Destroying, 1);
    }
    CheckWaiting(2);
    Dropped = Refused;
    Dispatch(2);
    Dropped = FALSE;
    HOST_CHECK_MSG(Submitted[2] == 1, "%s: the job does not go to the card", Name);
    if (Running)
        ExReInitializeRundownProtection(&Adapter.SharedSurfaceRundown);
    HOST_CHECK_MSG((Adapter.SharedSurfaceRundown.Count != 0) == !Refused, "%s: the job on the card holds the shared surface: %u", Name,
                   Adapter.SharedSurfaceRundown.Count != 0);
    HOST_CHECK_MSG(Queue.PresentedFrameCount == !Refused && !!Queue.DmaFlipActive == !Refused, "%s: %u flips count as shown", Name,
                   (ULONG)Queue.PresentedFrameCount);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_GRAPHICS_ALLOCATION_BUSY);
    HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, &Surfaces[2], 0, NULL) == STATUS_IO_TIMEOUT);
    Interrupt(Last, 0);
    HOST_CHECK_MSG(Retired[2] == (Refused ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_NOT_SUPPORTED), "%s: the flip ends with 0x%08X", Name, Retired[2]);
    HOST_CHECK_MSG(Frames == Refused, "%s: the desktop is asked for %u new frames", Name, Frames);
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: a finished flip still holds the shared surface", Name);
    HOST_CHECK(DxgkVidMmWaitForTrackedSubmissions(&Surfaces[2], TRUE) == STATUS_SUCCESS);
    if (Kind == DestroyedSurface)
    {
        HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, &Surfaces[2], 0, NULL) == STATUS_SUCCESS);
        HOST_CHECK(Surfaces[2].ReferenceCount == 1 && Surfaces[2].LogicalReferenceCount == 0);
        --Surfaces[2].ReferenceCount;
        Surfaces[2].Destroying = 0;
    }
    End();
}

static VOID CheckPhysicalSurface(BOOLEAN Direct, SURFACE_CHANGE Kind, const char *Name)
{
    const BOOLEAN Refused = Kind == AlteredSource || Kind == LostPath || Kind == RunningChange || (Kind >= WithoutPath && Kind != KeptPrimary);
    const BOOLEAN Copy = Kind >= KeptPrimary;
    DXGKRNL_TRACK_DMA_ARGS Args;
    DXGK_SUBMITCOMMANDFLAGS Flags;
    PDXGKRNL_DMA_BUFFER Buffer;
    BOOLEAN Running = FALSE;
    ULONG Fence;
    NTSTATUS Status;

    Start();
    Contexts[5].VirtualAddressing = FALSE;
    HOST_CHECK(DxgkAllocateVirtualDmaBufferWithPrivateData(&Devices[5], sizeof(ULONG), 0, 0, &Buffer) == STATUS_SUCCESS);
    Buffer->VirtualBacking = NULL;
    Buffer->SubmissionEndOffset = sizeof(ULONG);
    Surfaces[5].ReferenceCount = Surfaces[5].LogicalReferenceCount = 1;
    RtlZeroMemory(&Args, sizeof(Args));
    Args.PresentId = 5;
    Args.DmaBuffer = Buffer;
    Args.Device = &Devices[5];
    Args.Context = &Contexts[5];
    if (Copy)
    {
        Args.RefreshAllocation = &Surfaces[5];
        Args.RefreshAllocationHandle = &Surfaces[5];
        Args.RefreshIsSharedPrimary = TRUE;
        Adapter.SharedPrimaryAllocationHandle = &Surfaces[5];
        Adapter.SharedPrimaryVidPnSourceId = 0;
    }
    else
    {
        Args.SourceAllocation = &Surfaces[5];
        Args.SourceAllocationHandle = &Surfaces[5];
    }
    Args.SharedSurfaceGeneration = Adapter.SharedSurfaceGeneration;
    Args.ProgramSourceScanoutOnRetire = !Copy;
    Args.SourceIsSharedPrimary = Kind == FromPrimary;
    Args.SourceIsSharedShadow = Kind == FromShadow;
    Args.HoldSharedSurfaceRundown = TRUE;
    if (!Direct)
    {
        Status = VidSchSubmitCommandTracked(&Adapter, 0, 0, Buffer, NULL, 0, NULL, 0, NULL, 0, &Devices[5], &Contexts[5], 0, &Args,
                                            VIDSCH_SUBMITFLAG_PRESENT, 0, &Fence);
        HOST_CHECK(Status == STATUS_SUCCESS && Fence != 0 && Jobs[5] && !Submitted[5]);
        HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: a physical job that waits holds the shared surface", Name);
    }
    if (Adapter.SharedSurfaceRundown.Count == 0)
    {
        if (Kind == ChangeOfNothing || Kind == AlteredSource || Kind == LostPath || Kind >= WithoutPath)
            ChangeScreens(Kind == AlteredSource || Kind == LostPath, Kind == LostPath || Kind == WithoutPath);
        else if (Kind == RunningChange)
        {
            Running = TRUE;
            ExWaitForRundownProtectionRelease(&Adapter.SharedSurfaceRundown);
        }
    }
    if (Kind == ReplacedPrimary)
        Adapter.SharedPrimaryAllocationHandle = &Surfaces[6];
    else if (Kind == MovedPrimary)
        Adapter.SharedPrimaryVidPnSourceId = 1;
    else if (Kind == DestroyedPrimary)
        Surfaces[5].Destroying = 1;
    if (Direct)
    {
        Flags.Value = VIDSCH_SUBMITFLAG_PRESENT;
        Status = DxgkpPresentSubmitDirect(&Adapter, Buffer, NULL, 0, NULL, NULL, 0, &Devices[5], &Contexts[5], 0, 0, Flags, 0,
                                          D3DDDI_FLIPINTERVAL_ONE, &Args, &Fence);
        HOST_CHECK(Status == STATUS_SUCCESS && Fence != 0);
    }
    else if (Jobs[5])
        Dispatch(5);
    HOST_CHECK_MSG(Submitted[5] != 0 && Submitted[5] == Fence, "%s: the physical job does not go to the card", Name);
    HOST_CHECK_MSG(HeldOnCard == !Refused || Running, "%s: the physical job goes to the card with the shared surface: %u", Name, HeldOnCard);
    if (Running)
        ExReInitializeRundownProtection(&Adapter.SharedSurfaceRundown);
    HOST_CHECK_MSG((Adapter.SharedSurfaceRundown.Count != 0) == !Refused, "%s: the physical job holds the shared surface: %u", Name,
                   Adapter.SharedSurfaceRundown.Count != 0);
    if (Last != 0)
        Interrupt(Last, 0);
    HOST_CHECK_MSG(Retired[5] == (Refused ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_NOT_SUPPORTED), "%s: the physical flip ends with 0x%08X", Name, Retired[5]);
    HOST_CHECK_MSG(Frames == Refused, "%s: the desktop is asked for %u new frames", Name, Frames);
    HOST_CHECK_MSG(Adapter.SharedSurfaceRundown.Count == 0, "%s: a finished physical flip still holds the shared surface", Name);
    Surfaces[5].Destroying = 0;
    Adapter.SharedPrimaryAllocationHandle = NULL;
    Adapter.SharedPrimaryVidPnSourceId = 0;
    DxgkVidMmDereferenceLogicalAllocation(&Surfaces[5]);
    DxgkVidMmDereferenceAllocation(&Surfaces[5]);
    Contexts[5].VirtualAddressing = TRUE;
    End();
}

static VOID CheckSurfaceOnCancel(VOID)
{
    Start();
    HOST_CHECK(Drain(2, TRUE) == STATUS_SUCCESS);
    VidSchCancelContextPackets(&Adapter, &Contexts[2], STATUS_CANCELLED);
    HOST_CHECK(Adapter.SharedSurfaceRundown.Count == 0 && Frames == 0 && !Submitted[2]);
    End();
}

static VOID SubmitFixedFence(ULONG Id, PDXGKVMM_ALLOCATION *Memory)
{
    DXGKRNL_TRACK_DMA_ARGS Args = {0};
    PDXGKRNL_DMA_BUFFER Buffer;
    BOOLEAN CpuDirty = FALSE;
    ULONG Fence;

    Contexts[Id].VirtualAddressing = FALSE;
    HOST_CHECK(DxgkAllocateVirtualDmaBufferWithPrivateData(&Devices[Id], sizeof(ULONG), 0, 0, &Buffer) == STATUS_SUCCESS);
    Buffer->VirtualBacking = NULL;
    Buffer->SubmissionEndOffset = sizeof(ULONG);
    Args.PresentId = Id;
    Args.DmaBuffer = Buffer;
    Args.Device = &Devices[Id];
    Args.Context = &Contexts[Id];
    Args.AllocationReferences = Memory;
    Args.AllocationReferenceCount = 1;
    Args.AllocationCpuDirty = &CpuDirty;
    Args.OpenBindingReferences = JobOpens[Id];
    Args.OpenBindingReferenceCount = !!JobOpens[Id][0] + !!JobOpens[Id][1];
    HOST_CHECK(VidSchSubmitCommandTracked(&Adapter, 0, 0, Buffer, NULL, 0, NULL, 0, NULL, 0, &Devices[Id], &Contexts[Id], 0, &Args,
                                          VIDSCH_SUBMITFLAG_PRESENT, 0, &Fence) == STATUS_SUCCESS);
    HOST_CHECK(Fence != 0 && Jobs[Id] && !Submitted[Id]);
}

static VOID EndQueuedWork(VOID)
{
    PLIST_ENTRY Entry;

    while ((Entry = ExInterlockedRemoveHeadList(&DxgkVidMmWorkEndedQueue, &DxgkVidMmWorkEndedLock)) != NULL)
    {
        InitializeListHead(Entry);
        ExAcquireFastMutex(&DxgkVidMmDestroyBatchListLock);
        DxgkpVidMmAdmitRetirementLocked(CONTAINING_RECORD(Entry, DXGKVMM_DESTROY_BATCH, RetirementEntry));
        ExReleaseFastMutex(&DxgkVidMmDestroyBatchListLock);
    }
}

typedef enum { OneJob, TwoJobs, CancelledJob, JobOfProgram, PausedAdapter, NoJob } RETIREMENT;

static VOID CheckRetirement(BOOLEAN Physical, RETIREMENT Kind, const char *Name)
{
    const ULONG First = Physical ? 5 : 2, JobCount = Kind == NoJob ? 0 : Kind == TwoJobs ? 2 : 1;
    const DXGKVMM_RETIREMENT_STATE Ended = Kind == PausedAdapter ? DxgkVmmRetirementDeferred : DxgkVmmRetirementCounted;
    PDXGKVMM_ALLOCATION Memory = &Surfaces[First], Other = &Surfaces[First + 1], List[3];
    DXGKVMM_ALLOCATION Opens[2] = {{0}};
    DXGKVMM_DESTROY_BATCH Batch = {0};
    ULONG Index;

    Start();
    DxgkpVidMmEnsureGlobalsInitialized();
    DxgkVidMmRetirementThreadState = 2;
    if (Kind == JobOfProgram)
        Memory->Device = &Devices[7];
    if (Physical)
    {
        Memory->ReferenceCount = Memory->LogicalReferenceCount = 1;
        for (Index = 0; Index < JobCount; ++Index)
            SubmitFixedFence(First + Index, &Memory);
    }
    else if (JobCount != 0)
        HOST_CHECK(Drain(First, TRUE) == STATUS_SUCCESS);
    List[0] = Memory;
    Memory->DestroyBatch = &Batch;
    for (Index = 0; Index < RTL_NUMBER_OF(Opens); ++Index)
    {
        List[Index + 1] = &Opens[Index];
        Opens[Index].Adapter = &Adapter;
        Opens[Index].Device = Memory->Device;
        Opens[Index].BackingAllocation = Memory;
        Opens[Index].DestroyBatch = &Batch;
    }
    Batch.Adapter = &Adapter;
    Batch.Allocations = List;
    Batch.AllocationCount = RTL_NUMBER_OF(List);
    Batch.MiniportDeviceHandle = Memory->Device != NULL ? Memory->Device->hMiniportDevice : NULL;
    Batch.Listed = Batch.LifetimeReferenceCount = 1;
    InitializeListHead(&Batch.RetirementEntry);
    HOST_CHECK(DxgkpVidMmQueueRetirement(&Batch, NULL));
    for (Index = 0; Index < JobCount; ++Index)
    {
        EndQueuedWork();
        HOST_CHECK_MSG((Batch.RetirementState == DxgkVmmRetirementHeld) == (Kind != JobOfProgram), "%s, %s: job %u of %u waits and the old memory is in state %d",
                       Physical ? "fixed fence" : "late fence", Name, Index + 1, JobCount, Batch.RetirementState);
        if (Kind == JobOfProgram)
        {
            HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, Memory, 0, &Batch.RetirementSnapshot) == STATUS_IO_TIMEOUT);
            HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, &Opens[0], 0, &Batch.RetirementSnapshot) == STATUS_IO_TIMEOUT);
        }
        if (Kind == PausedAdapter)
            InterlockedExchange(&Adapter.VidMmDestroyQueuesBlocked, 1);
        if (Kind == CancelledJob)
            VidSchCancelContextPackets(&Adapter, &Contexts[First + Index], STATUS_CANCELLED);
        else if (Jobs[First + Index])
        {
            Dispatch(First + Index);
            Interrupt(Last, 0);
        }
        HostRunWorkItems();
    }
    EndQueuedWork();
    HOST_CHECK_MSG(Batch.RetirementState == Ended, "%s, %s: the jobs ended and the old memory is in state %d", Physical ? "fixed fence" : "late fence", Name,
                   Batch.RetirementState);
    HOST_CHECK(Batch.PendingWorkMarkers == 0);
    if (Physical && Kind == CancelledJob)
    {
        Other->ReferenceCount = Other->LogicalReferenceCount = 1;
        SubmitFixedFence(First + 1, &Other);
        Dispatch(First + 1);
        Interrupt(Last, 0);
        DxgkVidMmDereferenceLogicalAllocation(Other);
        DxgkVidMmDereferenceAllocation(Other);
    }
    HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, Memory, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Batch.LifetimeReferenceCount == 2);
    HOST_CHECK(AdapterReferences == (Kind != PausedAdapter));
    AdapterReferences = 0;
    if (!IsListEmpty(&Batch.RetirementEntry))
        RemoveEntryList(&Batch.RetirementEntry);
    Adapter.VidMmDestroyQueuesBlocked = 0;
    Memory->DestroyBatch = NULL;
    Memory->Device = NULL;
    if (Physical)
    {
        DxgkVidMmDereferenceLogicalAllocation(Memory);
        DxgkVidMmDereferenceAllocation(Memory);
        Contexts[First].VirtualAddressing = Contexts[First + 1].VirtualAddressing = TRUE;
    }
    End();
}

static NTSTATUS APIENTRY OpenSurface(CONST HANDLE Device, CONST DXGKARG_OPENALLOCATION *Args)
{
    HOST_CHECK(Args->NumAllocations == 1);
    Args->pOpenAllocation->hDeviceSpecificAllocation = Device;
    ++Opened[(PDXGKRNL_DEVICE)Device - Devices];
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY CloseSurface(CONST HANDLE Device, CONST DXGKARG_CLOSEALLOCATION *Args)
{
    HOST_CHECK(Args->NumAllocations == 1 && Args->pOpenHandleList[0] == Device);
    ++Closed[(PDXGKRNL_DEVICE)Device - Devices];
    return STATUS_SUCCESS;
}

BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER A, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }
BOOLEAN DxgkBeginDeviceLifecycleOperation(PDXGKRNL_ADAPTER A) { return TRUE; }
BOOLEAN DxgkPagingAllocationReadyForSubmission(PDXGKVMM_ALLOCATION A) { return TRUE; }
BOOLEAN DxgkPagingSyncPlacement(PDXGKVMM_ALLOCATION A) { return FALSE; }
VOID DxgkQueueDeviceFinisher(PDXGKRNL_DEVICE Device)
{
    HOST_CHECK(Device == &Devices[7]);
    HOST_CHECK(Closed[7] == Opened[7]);
    ++Finished;
}

static VOID Retire(VOID)
{
    EndQueuedWork();
    while (!IsListEmpty(&DxgkVidMmRetirementQueue))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&DxgkVidMmRetirementQueue);

        InitializeListHead(Entry);
        DxgkpVidMmRetireBatch(CONTAINING_RECORD(Entry, DXGKVMM_DESTROY_BATCH, RetirementEntry));
    }
    HostRunWorkItems();
}

static VOID EndJob(ULONG Id)
{
    Dispatch(Id);
    Interrupt(Last, 0);
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->SignalState <= 0 && Timeout && Timeout->QuadPart == 0)
        return STATUS_TIMEOUT;
    if (Header->SignalState <= 0 && Object == &Devices[7].RetirementEvent)
    {
        Retire();
        if (Header->SignalState <= 0)
        {
            ++LongWaits;
            HOST_CHECK(Jobs[WaitingJob] != NULL);
            EndJob(WaitingJob);
            Retire();
        }
    }
    if (Header->SignalState <= 0)
        HostFail("wait on unsignalled object %p would block", Object);
    if (Header->Type == SynchronizationEvent || Header->Type == 2 || Header->Type == 5)
        Header->SignalState--;
    return STATUS_SUCCESS;
}

typedef enum { JobOfOther, OwnJob, OwnCancelledJob, StoppedAdapter } CLOSE;

static VOID CheckClose(BOOLEAN Physical, CLOSE Kind, BOOLEAN MayFinishLater, const char *Name)
{
    const ULONG First = Physical ? 5 : 2, Owner = Kind == JobOfOther ? First : 7;
    const char *Fence = Physical ? "fixed fence" : "late fence";
    PDXGKRNL_DEVICE Device = &Devices[7];
    PDXGKVMM_ALLOCATION Memory = &Surfaces[First], Open[8] = {0}, Second = NULL;
    DXGKVMM_RETIRE_SNAPSHOT Snapshot;
    HANDLE Handle;
    ULONGLONG Began;
    BOOLEAN Left = FALSE;

    Start();
    DxgkpVidMmEnsureGlobalsInitialized();
    DxgkVidMmRetirementThreadState = 2;
    RtlZeroMemory(&Snapshot, sizeof(Snapshot));
    RtlZeroMemory(Opened, sizeof(Opened));
    RtlZeroMemory(Closed, sizeof(Closed));
    LongWaits = Finished = 0;
    WaitingJob = First;
    Miniport.InitData.s.DxgkDdiOpenAllocation = OpenSurface;
    Miniport.InitData.s.DxgkDdiCloseAllocation = CloseSurface;
    KeInitializeMutex(&Adapter.AdapterMutex, 0);
    KeInitializeMutex(&Adapter.MiniportCallbackMutex, 0);
    InitializeListHead(&Adapter.DeviceListHead);
    InitializeListHead(&Device->DeviceListEntry);
    KeInitializeEvent(&Device->RetirementEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter.VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&Adapter.DeviceLifecycleOperationsDrainedEvent, NotificationEvent, TRUE);
    Memory->ReferenceCount = Memory->LogicalReferenceCount = 1;
    HOST_CHECK(DxgkVidMmCreatePresentBinding(Device, Memory, TRUE, FALSE, &Handle, &Open[7]) == STATUS_SUCCESS);
    if (Owner != 7)
        HOST_CHECK(DxgkVidMmCreatePresentBinding(&Devices[Owner], Memory, TRUE, FALSE, &Handle, &Open[Owner]) == STATUS_SUCCESS);
    JobOpens[First][0] = Open[Owner];
    if (Physical)
    {
        JobOpens[First][1] = Open[Owner];
        SubmitFixedFence(First, &Memory);
    }
    else
        HOST_CHECK(Drain(First, TRUE) == STATUS_SUCCESS);
    if (Kind == OwnJob || Kind == StoppedAdapter)
    {
        HOST_CHECK(DxgkVidMmCreatePresentBinding(Device, Memory, TRUE, FALSE, &Handle, &Second) == STATUS_SUCCESS);
        HOST_CHECK(DxgkVidMmDestroyPresentBinding(Device, Second) == STATUS_SUCCESS);
        Retire();
        HOST_CHECK_MSG(Closed[7] == 1, "%s, %s: %u unused opens closed", Fence, Name, Closed[7]);
    }
    HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, Open[Owner], 0, &Snapshot) == STATUS_IO_TIMEOUT);
    if (Owner != 7)
        HOST_CHECK(DxgkpVidMmWaitForAllocationReferences(&Adapter, Open[7], 0, &Snapshot) == STATUS_SUCCESS);
    if (Kind == OwnCancelledJob)
    {
        VidSchCancelContextPackets(&Adapter, &Contexts[First], STATUS_CANCELLED);
        HostRunWorkItems();
        HOST_CHECK(Jobs[First] == NULL);
    }
    if (Kind == OwnJob || Kind == StoppedAdapter)
    {
        HOST_CHECK(DxgkVidMmDestroyPresentBinding(Device, Open[7]) == STATUS_SUCCESS);
        Retire();
        HOST_CHECK_MSG(Closed[7] == 1 && Device->RetirementCounts[DxgkVmmRetirementHeld] == 1, "%s, %s: the open that a job uses is closed", Fence, Name);
    }
    else
        DxgkVidMmDereferenceLogicalAllocation(Open[7]);
    Began = HostGetInterruptTime();
    if (MayFinishLater)
        Left = DxgkVidMmLeaveDeviceToBatches(Device);
    if (!Left)
        HOST_CHECK(DxgkVidMmCleanupDeviceAllocations(Device) == STATUS_SUCCESS);
    HOST_CHECK_MSG(LongWaits == 0, "%s, %s: the device waited for the job", Fence, Name);
    HOST_CHECK_MSG(HostGetInterruptTime() - Began < 10000000, "%s, %s: the device waited %llu ms", Fence, Name, (HostGetInterruptTime() - Began) / 10000);
    HOST_CHECK_MSG(Left == (Kind == OwnJob || Kind == StoppedAdapter), "%s, %s: device left to its memory %u", Fence, Name, Left);
    if (Left)
    {
        HOST_CHECK(Device->LeftToDestroyBatches && Adapter.DeviceListHead.Flink == &Device->DeviceListEntry);
        HOST_CHECK(Device->RetirementCounts[DxgkVmmRetirementHeld] == 1);
        HOST_CHECK(Closed[7] == 1 && Finished == 0);
    }
    else
    {
        HOST_CHECK_MSG(Closed[7] == Opened[7], "%s, %s: %u of %u opens closed", Fence, Name, Closed[7], Opened[7]);
        HOST_CHECK(Device->RetirementCounts[DxgkVmmRetirementHeld] == 0 && Device->RetirementCounts[DxgkVmmRetirementCounted] == 0);
    }
    if (Kind == JobOfOther)
    {
        HOST_CHECK(Closed[Owner] == 0);
        HOST_CHECK(Jobs[First] != NULL);
        HOST_CHECK(Memory->TrackedWorkReferences != 0);
        RtlFillMemory(&Device->RetirementCounts, sizeof(Device->RetirementCounts), 0xCC);
    }
    if (Kind == StoppedAdapter && Left)
    {
        InterlockedExchange(&Adapter.VidMmDestroyQueuesBlocked, 1);
        RemoveEntryList(&Device->DeviceListEntry);
        InitializeListHead(&Device->DeviceListEntry);
        Device->LeftToDestroyBatches = FALSE;
        VidSchCancelContextPackets(&Adapter, &Contexts[First], STATUS_CANCELLED);
        HostRunWorkItems();
        EndQueuedWork();
        HOST_CHECK(Device->RetirementCounts[DxgkVmmRetirementHeld] == 0 && Device->RetirementCounts[DxgkVmmRetirementDeferred] == 1);
        Adapter.MiniportDeviceStopped = Adapter.MiniportRemoveDeviceComplete = TRUE;
        Adapter.MiniportCallbacksValid = 0;
        HOST_CHECK(DxgkVidMmCleanupDeviceAllocations(Device) == STATUS_SUCCESS);
        HOST_CHECK(Device->RetirementCounts[DxgkVmmRetirementDeferred] == 0);
        HOST_CHECK(Finished == 0);
    }
    else if (Jobs[First])
        EndJob(First);
    if (Kind == OwnJob)
    {
        HOST_CHECK(Closed[7] == 1 && Finished == 0);
        Retire();
        HOST_CHECK_MSG(Closed[7] == 2 && Finished == 1, "%s, %s: %u opens closed, device finished %u times", Fence, Name, Closed[7], Finished);
        HOST_CHECK(IsListEmpty(&Adapter.DeviceListHead) && !Device->LeftToDestroyBatches);
    }
    HOST_CHECK(Memory->TrackedWorkReferences == 0);
    if (Owner != 7)
    {
        HOST_CHECK(Open[Owner]->TrackedWorkReferences == 0);
        HOST_CHECK(DxgkVidMmDestroyPresentBinding(&Devices[Owner], Open[Owner]) == STATUS_SUCCESS);
        Retire();
        HOST_CHECK(Closed[Owner] == 1);
        RtlZeroMemory(&Device->RetirementCounts, sizeof(Device->RetirementCounts));
    }
    if (Kind == StoppedAdapter)
        while (DxgkpVidMmForceQuarantinedDestroyBatches(&Adapter) != 0)
            HostRunWorkItems();
    HOST_CHECK(IsListEmpty(&DxgkVidMmDestroyBatchListHead) && IsListEmpty(&DxgkVidMmAllocationListHead));
    if (!IsListEmpty(&DxgkVidMmDestroyBatchListHead))
    {
        Adapter.MiniportDeviceStopped = TRUE;
        while (DxgkpVidMmForceQuarantinedDestroyBatches(&Adapter) != 0)
            HostRunWorkItems();
    }
    RtlZeroMemory(JobOpens, sizeof(JobOpens));
    HOST_CHECK(Memory->ReferenceCount == 1 && AdapterReferences == 0);
    Memory->ReferenceCount = Memory->LogicalReferenceCount = 0;
    if (Physical)
        Contexts[First].VirtualAddressing = TRUE;
    End();
}

static VOID CheckCounts(BOOLEAN FailPin)
{
    PDXGKVMM_ALLOCATION Memory[2] = {&Surfaces[5], &Surfaces[6]};
    DXGKVMM_ALLOCATION Open[5] = {{0}};
    PDXGKVMM_ALLOCATION PresentOpens[2] = {&Open[2], &Open[3]}, Opens[2] = {&Open[4], &Open[4]};
    BOOLEAN CpuDirty[2] = {FALSE, FALSE};
    PDXGKRNL_SUBMIT_DMA_BUFFER Entry = NULL;
    PDXGKRNL_DMA_BUFFER Buffer;
    DXGKRNL_TRACK_DMA_ARGS Args = {0};
    ULONG Index;

    Start();
    for (Index = 0; Index < RTL_NUMBER_OF(Open); ++Index)
    {
        Open[Index].Adapter = &Adapter;
        Open[Index].BackingAllocation = Memory[0];
        Open[Index].ReferenceCount = Open[Index].LogicalReferenceCount = 1;
    }
    Memory[0]->ReferenceCount = Memory[1]->ReferenceCount = 1;
    if (FailPin)
        Memory[1]->SubmissionResidencyPinCount = 0;
    HOST_CHECK(DxgkAllocateVirtualDmaBufferWithPrivateData(&Devices[5], sizeof(ULONG), 0, 0, &Buffer) == STATUS_SUCCESS);
    Buffer->SubmissionEndOffset = sizeof(ULONG);
    Args.DmaBuffer = Buffer;
    Args.Device = &Devices[5];
    Args.Context = &Contexts[5];
    Args.AllocationReferences = Memory;
    Args.AllocationReferenceCount = RTL_NUMBER_OF(Memory);
    Args.AllocationCpuDirty = CpuDirty;
    Args.SourceOpenBindingReference = &Open[0];
    Args.DestinationOpenBindingReference = &Open[1];
    Args.PresentBindingReferences = PresentOpens;
    Args.PresentBindingReferenceCount = RTL_NUMBER_OF(PresentOpens);
    Args.OpenBindingReferences = Opens;
    Args.OpenBindingReferenceCount = RTL_NUMBER_OF(Opens);
    HOST_CHECK(NT_SUCCESS(DxgkPrepareTrackedDmaBuffer(&Adapter, &Args, &Entry)) == !FailPin);
    HOST_CHECK((Entry == NULL) == FailPin);
    if (!FailPin)
    {
        HOST_CHECK(Memory[0]->TrackedWorkReferences == 1 && Memory[1]->TrackedWorkReferences == 1);
        for (Index = 0; Index < RTL_NUMBER_OF(Open); ++Index)
            HOST_CHECK_MSG(Open[Index].TrackedWorkReferences == (Index == 4 ? 2 : 1), "open %u has %d jobs", Index, Open[Index].TrackedWorkReferences);
        DxgkCancelTrackedDmaBuffer(Entry);
    }
    HostRunWorkItems();
    for (Index = 0; Index < RTL_NUMBER_OF(Memory); ++Index)
    {
        HOST_CHECK_MSG(Memory[Index]->TrackedWorkReferences == 0, "failed pin %u: surface %u still has %d jobs", FailPin, Index, Memory[Index]->TrackedWorkReferences);
        HOST_CHECK(Memory[Index]->ReferenceCount == 1);
        HOST_CHECK(Memory[Index]->SubmissionResidencyPinCount == !(FailPin && Index == 1));
        Memory[Index]->SubmissionResidencyPinCount = 1;
        Memory[Index]->ReferenceCount = 0;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Open); ++Index)
    {
        HOST_CHECK_MSG(Open[Index].TrackedWorkReferences == 0, "failed pin %u: open %u still has %d jobs", FailPin, Index, Open[Index].TrackedWorkReferences);
        HOST_CHECK(Open[Index].LogicalReferenceCount == 1);
    }
    if (!Freed[5])
        Buffer->VirtualAddress = NULL;
    End();
}

int main(void)
{
    CheckFlipRotation();
    CheckReservationFailure(TRUE);
    CheckReservationFailure(FALSE);
    CheckStop();
    CheckStopRendering();
    CheckWakeVisibility();
    CheckImmediate();
    CheckPriority();
    CheckCancellation(FALSE);
    CheckCancellation(TRUE);
    CheckReset();
    CheckDependency();
    CheckRetry();
    CheckSplit();
    CheckFull();
    CheckFailures();
    CheckReturnedClaim();
    CheckBoundReplay(FALSE);
    CheckBoundReplay(TRUE);
    CheckWaitingReplay();
    CheckSurface(NoChange, "no change");
    CheckSurface(ChangeOfNothing, "change of nothing");
    CheckSurface(AlteredSource, "altered source");
    CheckSurface(LostPath, "lost path");
    CheckSurface(RunningChange, "running change");
    CheckSurface(DestroyedSurface, "destroyed surface");
    CheckSurfaceOnCancel();
    CheckPhysicalSurface(FALSE, NoChange, "no change");
    CheckPhysicalSurface(FALSE, ChangeOfNothing, "change of nothing");
    CheckPhysicalSurface(FALSE, AlteredSource, "altered source");
    CheckPhysicalSurface(FALSE, LostPath, "lost path");
    CheckPhysicalSurface(FALSE, RunningChange, "running change");
    CheckPhysicalSurface(FALSE, WithoutPath, "source without a path");
    CheckPhysicalSurface(FALSE, FromPrimary, "flip of the shared primary");
    CheckPhysicalSurface(FALSE, FromShadow, "flip of the shadow surface");
    CheckPhysicalSurface(FALSE, KeptPrimary, "copy into the same primary");
    CheckPhysicalSurface(FALSE, ReplacedPrimary, "copy into a replaced primary");
    CheckPhysicalSurface(FALSE, MovedPrimary, "copy into the primary of another source");
    CheckPhysicalSurface(FALSE, DestroyedPrimary, "copy into a destroyed primary");
    CheckPhysicalSurface(TRUE, NoChange, "direct, no change");
    CheckPhysicalSurface(TRUE, RunningChange, "direct, running change");
    for (ULONG Physical = 0; Physical < 2; ++Physical)
    {
        CheckRetirement(Physical, OneJob, "one job");
        CheckRetirement(Physical, CancelledJob, "cancelled job");
        CheckRetirement(Physical, JobOfProgram, "memory of a program");
        CheckRetirement(Physical, PausedAdapter, "paused adapter");
        CheckRetirement(Physical, NoJob, "no job");
        CheckClose(Physical, JobOfOther, TRUE, "closed device, job of another device");
        CheckClose(Physical, JobOfOther, FALSE, "ended process, job of another device");
        CheckClose(Physical, OwnJob, TRUE, "closed device, own job");
        CheckClose(Physical, OwnCancelledJob, TRUE, "closed device, own cancelled job");
        CheckClose(Physical, OwnCancelledJob, FALSE, "ended process, own cancelled job");
        CheckClose(Physical, StoppedAdapter, TRUE, "stopped adapter");
    }
    CheckRetirement(TRUE, TwoJobs, "two jobs");
    CheckCounts(FALSE);
    CheckCounts(TRUE);
    return HOST_CHECK_DONE();
}
