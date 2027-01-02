/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Swap chain / present infrastructure
 * COPYRIGHT:   Copyright 2024-2026 LiberNT WDDM Team
 *
 * Overview
 * --------
 * Implements the per-VidPnSource present queue that sits between the
 * D3DKMTPresent user-mode entry point (dma.c) and the miniport DDI
 * present callbacks.
 *
 * Two present execution paths:
 *
 *   1. Display-only (DOD) adapters:
 *      Present = copy the shadow framebuffer to the GPU via
 *      DxgkDdiPresentDisplayOnly.  This is the same mechanism used by
 *      the existing periodic present timer in display.c, but driven
 *      on-demand by the present queue rather than (only) by a timer.
 *
 *   2. Full WDDM adapters:
 *      Present = call DxgkDdiPresent on the miniport with the
 *      appropriate blit/flip/colour-fill flags.  The miniport writes
 *      a DMA packet that the GPU scheduler submits to the hardware.
 *      MMIO flips instead validate on the producer thread without DMA,
 *      then retire when CRTC_VSYNC reports the requested scan address.
 *
 * VSync synchronisation:
 *   Each queue tracks a VBlankCount incremented by DxgkpNotifyVSync
 *   (called from the CRTC_VSYNC interrupt path).  Flip presents with
 *   FlipInterval > 0 wait until VBlankCount reaches the target before
 *   being dequeued.  Immediate presents bypass this check.
 *
 * x86/amd64 notes
 * ---------------
 * The queue spinlock is acquired at DISPATCH_LEVEL (via KeAcquireSpinLock)
 * because the VSync DPC path must safely increment VBlankCount.  On
 * x86/amd64, DISPATCH_LEVEL spin locks use CLI/STI for IRQL management,
 * which is architecturally standard and imposes no special constraints
 * beyond the usual "no paged access while holding a spinlock" rule.
 *
 * The 64-bit VBlankCount and NextPresentId fields use InterlockedIncrement64
 * for atomic updates.  On x86-32, InterlockedIncrement64 compiles to a
 * LOCK CMPXCHG8B loop which is slightly slower than the native 64-bit
 * LOCK INC on amd64, but both are correct.
 */

#include "dxgkrnl_private.h"
#include "presenttrace.h"
#include "vidmm.h"
#include "vidpn.h"
#include "vidsch.h"
#include "present.h"
#include "present_dispatch.h"
#include "present_queue_core.h"
#include "present_list_core.h"
#include "display_core.h"
#include <libernt/displayrotate.h>
#include <libernt/dwmframe.h>

#define DXGK_PRESENT_EXEC_LOG_LIMIT  32
#define DXGK_PRESENT_EXEC_SLOW_US    5000ULL
#define DXGK_PRESENT_TRACE_BURST     8
#define DXGK_PRESENT_TRACE_PERIOD    128
#define DXGK_MMIO_FLIP_TIMEOUT_100NS  (2000ULL * 10000ULL)
/* Longest a flip deadline is held while its link is being configured. */
#define DXGK_MMIO_LINK_CONFIG_GRACE_100NS  (10000ULL * 10000ULL)
/* Each lost flip keeps its buffer pinned, so only this many wait for a later one */
#define DXGKP_MMIO_RECLAIM_LIMIT  3

#include "independent.h"

typedef struct _DXGKP_UNCONFIRMED_FLIP
{
    PKEVENT Released;
    LIST_ENTRY ListEntry;
    PDXGKVMM_ALLOCATION Allocation;
    DXGKRNL_PRESENT_OVERLAY Overlays[RXGK_PRESENT_MAX_OVERLAYS];
} DXGKP_UNCONFIRMED_FLIP, *PDXGKP_UNCONFIRMED_FLIP;

static volatile LONG g_DodPresentTraceCount = 0;
static volatile LONG g_SharedPrimaryPresentTraceCount = 0;
static volatile LONG g_PresentOpenTraceCount = 0;
static volatile LONG g_SharedPrimaryScanoutTraceCount = 0;

typedef struct _DXGKP_PRESENT_QUEUE_RUN
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    ULONG64 PresentId;
    BOOLEAN Dropped;
} DXGKP_PRESENT_QUEUE_RUN, *PDXGKP_PRESENT_QUEUE_RUN;

typedef struct _DXGKRNL_VBLANK_WAITER
{
    LIST_ENTRY Entry;
    KEVENT Event;
    LONG64 TargetVBlank;
    LONG64 ResetGeneration;
} DXGKRNL_VBLANK_WAITER, *PDXGKRNL_VBLANK_WAITER;

static VOID NTAPI DxgkpVSyncWorker(_In_ PVOID Context);
static VOID DxgkpDeliverMpoPostPresent(_In_ PDXGKRNL_ADAPTER Adapter, _Inout_ PDXGKRNL_PRESENT_QUEUE Queue);
static NTSTATUS DxgkpExecuteFullPresent(_In_ PDXGKRNL_ADAPTER Adapter, _In_ PDXGKRNL_PRESENT_ENTRY Entry, _Inout_opt_ DXGK_PRESENT_DISPATCH *Dispatch);
static NTSTATUS DxgkpSelectPresentNode(_In_ PDXGKRNL_ADAPTER Adapter, _In_ DXGKRNL_PRESENT_TYPE PresentType, _Out_ PULONG OutNode);
static NTSTATUS DxgkpSelectCddPresentEngine(_In_ PDXGKRNL_ADAPTER Adapter, _Out_ PULONG OutNode, _Out_ PUINT OutEngineAffinity);
static VOID DxgkpRunPresentQueues(_In_ PDXGKRNL_ADAPTER Adapter);
static VOID DxgkpStartVSyncWorker(_In_ PDXGKRNL_PRESENT_QUEUE Queue);
static NTSTATUS DxgkpRetakeSharedSurface(_In_ PDXGKRNL_ADAPTER Adapter, _Inout_ PDXGKRNL_PRESENT_ENTRY Entry);
static VOID DxgkpLetGoOfSharedSurface(_Inout_ PDXGKRNL_PRESENT_ENTRY Entry);
static NTSTATUS NTAPI DxgkpExecuteOrderedMmioFlip(_Inout_ PVOID CallbackContext);
static VOID NTAPI DxgkpReleaseOrderedMmioFlip(_Inout_ PVOID CallbackContext, _In_ NTSTATUS CompletionStatus);

typedef struct _DXGKRNL_CDD_CAPTURE
{
    DXGK_REDIRECTION_SURFACE_CREATE Surface;
    D3DKMT_HANDLE BindingHandle;
} DXGKRNL_CDD_CAPTURE, *PDXGKRNL_CDD_CAPTURE;

VOID
DxgkpForgetCddCapture(_In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter->CddCapture != NULL)
    {
        ExFreePoolWithTag(Adapter->CddCapture, TAG_DXGK_PRESENT);
        Adapter->CddCapture = NULL;
    }
}

static NTSTATUS
DxgkpDestroyCddPresentBinding(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device,
    _Inout_ D3DKMT_HANDLE *BindingHandle)
{
    PDXGKVMM_ALLOCATION BindingReference = NULL;
    HANDLE OpenBindingHandle = NULL;
    D3DKMT_HANDLE Handle;
    NTSTATUS Status;

    Handle = *BindingHandle;
    *BindingHandle = 0;
    if (Handle == 0)
        return STATUS_SUCCESS;

    Status = DxgkVidMmReferenceOpenBinding(
                 (HANDLE)(ULONG_PTR)Handle,
                 Adapter,
                 Device,
                 &OpenBindingHandle,
                 &BindingReference);
    if (!NT_SUCCESS(Status))
        return Status;
    return DxgkVidMmDestroyPresentBinding(Device, BindingReference);
}

static NTSTATUS
DxgkpDestroyCddCapture(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device)
{
    PDXGKRNL_CDD_CAPTURE Capture = Adapter->CddCapture;
    DXGK_REDIRECTION_SURFACE_DESTROY Destroy;
    NTSTATUS BindingStatus, Status;

    if (Capture == NULL)
        return STATUS_SUCCESS;
    BindingStatus = DxgkpDestroyCddPresentBinding(Adapter, Device,
                                               &Capture->BindingHandle);
    RtlZeroMemory(&Destroy, sizeof(Destroy));
    Destroy.StructSize = sizeof(Destroy);
    Destroy.AllocationHandle = Capture->Surface.AllocationHandle;
    Destroy.ResourceHandle = Capture->Surface.ResourceHandle;
    Destroy.GlobalShare = Capture->Surface.GlobalShare;
    Status = DxgkDestroyRedirectionSurface(Adapter, &Destroy);
    DxgkpForgetCddCapture(Adapter);
    return !NT_SUCCESS(BindingStatus) ? BindingStatus : Status;
}

static NTSTATUS
DxgkpDestroyCddPresentBindings(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device)
{
    NTSTATUS PrimaryStatus;
    NTSTATUS ShadowStatus;
    NTSTATUS CaptureStatus;

    CaptureStatus = DxgkpDestroyCddCapture(Adapter, Device);
    PrimaryStatus = DxgkpDestroyCddPresentBinding(
                        Adapter,
                        Device,
                        &Adapter->CddPrimaryBindingHandle);
    ShadowStatus = DxgkpDestroyCddPresentBinding(
                       Adapter,
                       Device,
                       &Adapter->CddShadowBindingHandle);
    Adapter->CddBindingGeneration = 0;
    if (!NT_SUCCESS(CaptureStatus))
        return CaptureStatus;
    return !NT_SUCCESS(PrimaryStatus) ? PrimaryStatus : ShadowStatus;
}

static NTSTATUS
DxgkpCreateCddPresentBinding(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PDXGKVMM_ALLOCATION BackingAllocation,
    _In_ BOOLEAN ReadOnly,
    _Out_ D3DKMT_HANDLE *BindingHandle)
{
    PDXGKVMM_ALLOCATION BindingReference = NULL;
    HANDLE OpenBindingHandle = NULL;
    NTSTATUS Status;

    *BindingHandle = 0;
    Status = DxgkVidMmCreatePresentBinding(
                 Device,
                 BackingAllocation,
                 ReadOnly,
                 TRUE,
                 &OpenBindingHandle,
                 &BindingReference);
    if (!NT_SUCCESS(Status))
        return Status;

    *BindingHandle = BindingReference->Handle;
    DxgkVidMmDereferenceLogicalAllocation(BindingReference);
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpReferenceCddContext(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    D3DKMT_CREATEDEVICE CreateDevice;
    D3DKMT_CREATECONTEXT CreateContext;
    D3DKMT_DESTROYDEVICE DestroyDevice;
    PDXGKRNL_ADAPTER ContextAdapter;
    ULONG Node;
    NTSTATUS Status;

    /* Caller holds CddPresentMutex in the system process. */
    if (Adapter->CddContextHandle == 0)
    {
        RtlZeroMemory(&CreateDevice, sizeof(CreateDevice));
        CreateDevice.pAdapter = Adapter;
        Status = DxgkCreateCddDevice(&CreateDevice);
        if (!NT_SUCCESS(Status))
            return Status;
        Adapter->CddDeviceHandle = CreateDevice.hDevice;

        RtlZeroMemory(&CreateContext, sizeof(CreateContext));
        CreateContext.hDevice = CreateDevice.hDevice;
        Status = DxgkpSelectCddPresentEngine(Adapter, &Node,
                                           &CreateContext.EngineAffinity);
        if (NT_SUCCESS(Status))
        {
            CreateContext.NodeOrdinal = Node;
            Status = DxgkCreateCddContext(Adapter, &CreateContext);
        }
        if (!NT_SUCCESS(Status))
        {
            DestroyDevice.hDevice = Adapter->CddDeviceHandle;
            DxgkDestroyDevice(&DestroyDevice);
            Adapter->CddDeviceHandle = 0;
            return Status;
        }
        Adapter->CddContextHandle = CreateContext.hContext;
    }
    Status = DxgkReferenceContextByHandle(Adapter->CddContextHandle,
                                         PsInitialSystemProcess, &ContextAdapter,
                                         &Entry->Device, &Entry->Context);
    ASSERT(!NT_SUCCESS(Status) || ContextAdapter == Adapter);
    return Status;
}

static NTSTATUS
DxgkpEnsureCddPresentBindings(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device,
    _In_ const DXGKRNL_SHARED_SURFACE_SNAPSHOT *SharedSurface)
{
    NTSTATUS Status;

    if (InterlockedExchange(&Adapter->CddBindingsStale, 0) == 0 &&
        Adapter->CddBindingGeneration == SharedSurface->Generation &&
        Adapter->CddShadowBindingHandle != 0 &&
        Adapter->CddPrimaryBindingHandle != 0)
    {
        return STATUS_SUCCESS;
    }

    /* A teardown failure is not a reason to stop presenting: after an
     * adapter reset the miniport may refuse to close opens it no longer
     * knows, and the handles are dropped either way. */
    Status = DxgkpDestroyCddPresentBindings(Adapter, Device);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpEnsureCddPresentBindings: stale binding teardown failed 0x%08lX; recreating\n",
                     Status);
    }

    Status = DxgkpCreateCddPresentBinding(
                 Device,
                 SharedSurface->ShadowAllocation,
                 TRUE,
                 &Adapter->CddShadowBindingHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = DxgkpCreateCddPresentBinding(
                 Device,
                 SharedSurface->PrimaryAllocation,
                 FALSE,
                 &Adapter->CddPrimaryBindingHandle);
    if (!NT_SUCCESS(Status))
    {
        (VOID)DxgkpDestroyCddPresentBindings(Adapter, Device);
        return Status;
    }

    Adapter->CddBindingGeneration = SharedSurface->Generation;
    return STATUS_SUCCESS;
}

static BOOLEAN
DxgkpAcquirePresentQueues(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0)
        return FALSE;

    if (InterlockedIncrement(&Adapter->PresentQueueActiveCalls) == 1)
        KeClearEvent(&Adapter->PresentQueueCallsDrainedEvent);

    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) == 0)
        return TRUE;

    if (InterlockedDecrement(&Adapter->PresentQueueActiveCalls) == 0)
        KeSetEvent(&Adapter->PresentQueueCallsDrainedEvent, IO_NO_INCREMENT, FALSE);
    return FALSE;
}

static VOID
DxgkpReleasePresentQueues(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (InterlockedDecrement(&Adapter->PresentQueueActiveCalls) == 0)
        KeSetEvent(&Adapter->PresentQueueCallsDrainedEvent, IO_NO_INCREMENT, FALSE);
}

static VOID
DxgkpWaitForPresentQueues(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    while (InterlockedCompareExchange(&Adapter->PresentQueueActiveCalls, 0, 0) != 0)
        KeWaitForSingleObject(&Adapter->PresentQueueCallsDrainedEvent, Executive, KernelMode, FALSE, NULL);
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
static NTSTATUS
DxgkpCreateDwmVBlankEvent(
    _Outptr_ PKEVENT *Event)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE EventHandle = NULL;
    PKEVENT EventObject = NULL;
    NTSTATUS Status;

    if (Event == NULL)
        return STATUS_INVALID_PARAMETER;
    *Event = NULL;

    InitializeObjectAttributes(&ObjectAttributes,
                               NULL,
                               OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);
    Status = ZwCreateEvent(&EventHandle,
                           EVENT_MODIFY_STATE | SYNCHRONIZE,
                           &ObjectAttributes,
                           SynchronizationEvent,
                           FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(EventHandle,
                                       EVENT_MODIFY_STATE | SYNCHRONIZE,
                                       *ExEventObjectType,
                                       KernelMode,
                                       (PVOID *)&EventObject,
                                       NULL);
    ZwClose(EventHandle);
    if (!NT_SUCCESS(Status))
        return Status;

    *Event = EventObject;
    return STATUS_SUCCESS;
}
#endif

static VOID
DxgkpSignalQueueVBlankWaiters(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ BOOLEAN Force)
{
    LONG64 VBlankCount = InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0);
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (Force)
        KeSetEvent(&Queue->MmioVSyncEvent, IO_NO_INCREMENT, FALSE);
    KeAcquireSpinLock(&Queue->VBlankWaitLock, &OldIrql);
    for (Entry = Queue->VBlankWaiterList.Flink; Entry != &Queue->VBlankWaiterList; Entry = Entry->Flink)
    {
        PDXGKRNL_VBLANK_WAITER Waiter = CONTAINING_RECORD(Entry, DXGKRNL_VBLANK_WAITER, Entry);

        if (Force || VBlankCount >= Waiter->TargetVBlank)
            KeSetEvent(&Waiter->Event, IO_NO_INCREMENT, FALSE);
    }
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
    if (Queue->DwmVBlankEvent != NULL &&
        (Force ||
         (Queue->DwmVBlankTargetArmed &&
          DxgkPresentCoreRefreshTargetReached(
              (ULONG)VBlankCount,
              Queue->DwmVBlankTarget))))
    {
        Queue->DwmVBlankTargetArmed = FALSE;
        KeSetEvent(Queue->DwmVBlankEvent, IO_NO_INCREMENT, FALSE);
    }
#endif
    KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
}

static VOID
DxgkpSignalVBlankWaiters(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PRESENT_QUEUE Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    ULONG QueueCount = Adapter->PresentQueueCount;
    ULONG Index;

    if (Queues == NULL)
        return;
    for (Index = 0; Index < QueueCount; ++Index)
        DxgkpSignalQueueVBlankWaiters(&Queues[Index], TRUE);
}

/*
 * Frames presented on a source, and how many presents are still queued for it.
 * This is what D3DKMT_QUERYSTATISTICS_VIDPNSOURCE reports; the display-only
 * scan-out path accounts its own copies through DxgkPresentAccountFrame.
 */
NTSTATUS
DxgkPresentQueryVidPnSourceStats(
    _In_  PDXGKRNL_ADAPTER               Adapter,
    _In_  D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PULONG                         Frame,
    _Out_ PULONG                         QueuedPresent)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    if (Adapter == NULL || Frame == NULL || QueuedPresent == NULL)
        return STATUS_INVALID_PARAMETER;

    *Frame = 0;
    *QueuedPresent = 0;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;

    if (Adapter->PresentQueues == NULL || VidPnSourceId >= Adapter->PresentQueueCount)
    {
        Status = (Adapter->PresentQueues == NULL)
                     ? Adapter->PresentQueueInitializationStatus
                     : STATUS_INVALID_PARAMETER;
        DxgkpReleasePresentQueues(Adapter);
        return Status;
    }

    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];

    *Frame = (ULONG)InterlockedCompareExchange(&Queue->PresentedFrameCount, 0, 0);
    KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
    *QueuedPresent = Queue->Count;
    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);

    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

/* Records that a frame submitted in Epoch is on scanout. FALSE when the source was hidden since then */
static BOOLEAN
DxgkpRecordScanoutFrame(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ LONG Epoch)
{
    LONG Current;
    LONG Previous;

    ASSERT(Queue != NULL);
    Current = InterlockedCompareExchange(&Queue->FrameEpoch, 0, 0);
    while (Epoch - Current > 0)
    {
        Previous = InterlockedCompareExchange(&Queue->FrameEpoch, Epoch, Current);
        if (Previous == Current)
            break;
        Current = Previous;
    }
    return Epoch == InterlockedCompareExchange(&Queue->HiddenEpoch, 0, 0);
}

static VOID
DxgkpFrameReachedScanout(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ LONG Epoch)
{
    ASSERT(Adapter != NULL);
    ASSERT(Queue != NULL);
    if (DxgkpRecordScanoutFrame(Queue, Epoch))
        DxgkPresentSetVisibilityIfDeferred(Adapter, Queue->VidPnSourceId, Epoch);
}

/* The epoch of a frame that starts now, 0 without a present queue */
LONG
DxgkPresentGetSourceEpoch(
    _In_ PDXGKRNL_ADAPTER               Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queues;
    LONG Epoch = 0;

    ASSERT(Adapter != NULL);
    if (!DxgkpAcquirePresentQueues(Adapter))
        return 0;
    Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    if (Queues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
        Epoch = InterlockedCompareExchange(&Queues[VidPnSourceId].HiddenEpoch, 0, 0);
    DxgkpReleasePresentQueues(Adapter);
    return Epoch;
}

/* Account one presented frame on a source from outside the present queue (the
 * display-only path scans out directly, without queueing a present). */
VOID
DxgkPresentAccountFrame(
    _In_ PDXGKRNL_ADAPTER               Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ LONG                           Epoch)
{
    PDXGKRNL_PRESENT_QUEUE Queues;
    BOOLEAN Counted = FALSE;

    PAGED_CODE();

    if (Adapter == NULL)
        return;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return;

    Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    if (Queues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
    {
        InterlockedIncrement(&Queues[VidPnSourceId].PresentedFrameCount);
        Counted = DxgkpRecordScanoutFrame(&Queues[VidPnSourceId], Epoch);
    }

    DxgkpReleasePresentQueues(Adapter);

    if (Counted)
        DxgkPresentSetVisibilityIfDeferred(Adapter, VidPnSourceId, Epoch);
}

LONG
DxgkPresentGetFrameCount(
    _In_ PDXGKRNL_ADAPTER               Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queues;
    LONG Count = 0;

    if (Adapter == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return 0;

    Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    if (Queues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
        Count = InterlockedCompareExchange(&Queues[VidPnSourceId].PresentedFrameCount, 0, 0);

    DxgkpReleasePresentQueues(Adapter);
    return Count;
}

/* Follows a submitted DMA flip until it reaches scanout, unless an earlier one of the same epoch is followed */
static BOOLEAN
DxgkpTrackSubmittedFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ LONG Epoch,
    _In_ ULONG64 PresentId)
{
    BOOLEAN Demand = FALSE;
    KIRQL OldIrql;

    ASSERT(Adapter != NULL);
    ASSERT(Queue != NULL);
    ASSERT(PresentId != 0);
    KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
    if (Queue->VidPnSourceId < RTL_NUMBER_OF(Adapter->VsyncScanoutSequence) &&
        (!Queue->FlipPresentId || Queue->FlipEpoch != Epoch) &&
        Epoch == ReadAcquire(&Queue->HiddenEpoch))
    {
        Queue->FlipEpoch = Epoch;
        InterlockedExchange64(&Queue->FlipPresentId, (LONG64)PresentId);
        Demand = TRUE;
    }
    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    return Demand;
}

/* Copies what the latest v-sync reported. FALSE when another v-sync came in meanwhile */
static BOOLEAN
DxgkpReadVsyncSample(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SourceId,
    _Out_ PLONG64 Sequence,
    _Out_ PDXGKP_VSYNC_SAMPLE Sample)
{
    PDXGKP_VSYNC_SAMPLE Latest;

    ASSERT(Adapter != NULL);
    ASSERT(SourceId < RTL_NUMBER_OF(Adapter->VsyncSamples));
    *Sequence = InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[SourceId], 0, 0);
    Latest = &Adapter->VsyncSamples[SourceId][*Sequence & 1];
    Sample->Address = InterlockedCompareExchange64(&Latest->Address, 0, 0);
    Sample->PresentId = InterlockedCompareExchange64(&Latest->PresentId, 0, 0);
    Sample->ReportsAddress = InterlockedCompareExchange(&Latest->ReportsAddress, 0, 0);
    Sample->ReportsPresentId = InterlockedCompareExchange(&Latest->ReportsPresentId, 0, 0);
    return *Sequence == InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[SourceId], 0, 0);
}

/* A v-sync after the flip was programmed shows it, unless the v-sync names an earlier plane present or another address */
static VOID
DxgkpScanProgrammedFlipLocked(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue)
{
    ULONG SourceId = Queue->VidPnSourceId;
    DXGKP_VSYNC_SAMPLE Sample;
    LONG64 Sequence;

    ASSERT(SourceId < RTL_NUMBER_OF(Adapter->VsyncScanoutSequence));
    if (Queue->ProgrammedPresentId == 0)
        return;
    if (!DxgkpReadVsyncSample(Adapter, SourceId, &Sequence, &Sample) || Sequence == Queue->ProgrammedSequence)
        return;
    if (Queue->ProgrammedByPlane && Sample.ReportsPresentId)
    {
        if ((ULONG64)Sample.PresentId < Queue->ProgrammedPresentId)
            return;
    }
    else if (Sample.ReportsAddress && Queue->ProgrammedAddress != 0 && Sample.Address != Queue->ProgrammedAddress)
    {
        return;
    }
    Queue->ScannedPresentId = Queue->ProgrammedPresentId;
    Queue->ProgrammedPresentId = 0;
}

/* Retirement programs a flip with PresentId 0 before and with its id and address after the driver accepted it */
static VOID
DxgkpRecordProgrammedFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG64 PresentId,
    _In_ LONG64 Address,
    _In_ BOOLEAN ByPlane)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    KIRQL OldIrql;

    ASSERT(Adapter != NULL);
    if (VidPnSourceId >= RTL_NUMBER_OF(Adapter->VsyncScanoutSequence) || !DxgkpAcquirePresentQueues(Adapter))
        return;
    if (Adapter->PresentQueues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
    {
        Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
        KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
        if (PresentId == 0)
        {
            DxgkpScanProgrammedFlipLocked(Adapter, Queue);
        }
        else
        {
            Queue->ProgrammedSequence = InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[VidPnSourceId], 0, 0);
            Queue->ProgrammedAddress = Address;
            Queue->ProgrammedByPlane = ByPlane;
            Queue->ProgrammedPresentId = PresentId;
        }
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    }
    DxgkpReleasePresentQueues(Adapter);
}

static VOID
DxgkpCheckSubmittedFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue)
{
    ULONG64 PresentId;
    BOOLEAN Scanned;
    LONG Epoch;
    KIRQL OldIrql;

    ASSERT(Adapter != NULL);
    ASSERT(Queue != NULL);
    if (!InterlockedCompareExchange64(&Queue->FlipPresentId, 0, 0))
        return;
    KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
    PresentId = (ULONG64)Queue->FlipPresentId;
    Epoch = Queue->FlipEpoch;
    DxgkpScanProgrammedFlipLocked(Adapter, Queue);
    Scanned = PresentId && Queue->ScannedPresentId >= PresentId;
    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    if (!Scanned)
        return;
    DxgkpFrameReachedScanout(Adapter, Queue, Epoch);
    /* A refused call is made again at the next v-sync, unless the source was hidden since then */
    if (Queue->VidPnSourceId < 32 && Epoch == InterlockedCompareExchange(&Queue->HiddenEpoch, 0, 0) &&
        DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL &&
        (InterlockedCompareExchange(&Adapter->DeferredVisibleSourceMask, 0, 0) & (LONG)(1UL << Queue->VidPnSourceId)) != 0)
    {
        return;
    }
    InterlockedCompareExchange64(&Queue->FlipPresentId, 0, (LONG64)PresentId);
}

/* A source that waits for its first frame stays invisible until a v-sync shows the retired flip */
static BOOLEAN
DxgkpRetiredFlipStaysHidden(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ BOOLEAN RetiredFlip)
{
    ASSERT(Adapter != NULL);
    return RetiredFlip && VidPnSourceId < 32 &&
           (InterlockedCompareExchange(&Adapter->DeferredVisibleSourceMask, 0, 0) & (LONG)(1UL << VidPnSourceId)) != 0;
}

/* A frame that comes in while a commit defers its source either finds the bit or is seen here */
BOOLEAN
DxgkPresentDeferVisibility(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queues;
    BOOLEAN NoFrame = TRUE;
    LONG SourceBit;

    ASSERT(Adapter != NULL);
    ASSERT(VidPnSourceId < 32);
    SourceBit = (LONG)(1UL << VidPnSourceId);
    InterlockedOr(&Adapter->DeferredVisibleSourceMask, SourceBit);
    if (DxgkpAcquirePresentQueues(Adapter))
    {
        Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
        if (Queues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
        {
            NoFrame = InterlockedCompareExchange(&Queues[VidPnSourceId].FrameEpoch, 0, 0) !=
                      InterlockedCompareExchange(&Queues[VidPnSourceId].HiddenEpoch, 0, 0);
        }
        DxgkpReleasePresentQueues(Adapter);
    }
    if (NoFrame)
        return TRUE;
    return (InterlockedAnd(&Adapter->DeferredVisibleSourceMask, ~SourceBit) & SourceBit) == 0;
}

VOID
DxgkPresentHideSource(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queues;

    ASSERT(Adapter != NULL);
    ASSERT(VidPnSourceId < 32);
    InterlockedAnd(&Adapter->DeferredVisibleSourceMask, ~(LONG)(1UL << VidPnSourceId));
    if (!DxgkpAcquirePresentQueues(Adapter))
        return;
    Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    if (Queues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
        InterlockedIncrement(&Queues[VidPnSourceId].HiddenEpoch);
    DxgkpReleasePresentQueues(Adapter);
}

/* Commits hide and defer a source under the KMD transaction, so Epoch cannot become stale between its check and the DDI */
VOID
DxgkPresentSetVisibilityIfDeferred(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ LONG Epoch)
{
    DXGKARG_SETVIDPNSOURCEVISIBILITY Visibility;
    LONG SourceBit;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL || VidPnSourceId >= 32)
        return;
    SourceBit = (LONG)(1UL << VidPnSourceId);
    if ((InterlockedCompareExchange(&Adapter->DeferredVisibleSourceMask, 0, 0) & SourceBit) == 0)
        return;
    if (!DxgkBeginKmdTransaction(Adapter))
        return;
    if (DxgkPresentGetSourceEpoch(Adapter, VidPnSourceId) == Epoch &&
        (InterlockedAnd(&Adapter->DeferredVisibleSourceMask, ~SourceBit) & SourceBit) != 0 &&
        DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL &&
        DxgkAcquireKmdCall(Adapter))
    {
        RtlZeroMemory(&Visibility, sizeof(Visibility));
        Visibility.VidPnSourceId = VidPnSourceId;
        Visibility.Visible = TRUE;
        Status = DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility)(Adapter->MiniportDeviceContext, &Visibility);
        DxgkReleaseKmdCall(Adapter);
        DXGKRNL_TRACE("DxgkPresentSetVisibilityIfDeferred: source %u visible after its first flip -> 0x%08lX\n",
                      VidPnSourceId, Status);
    }
    DxgkEndKmdTransaction(Adapter);
}

BOOLEAN
DxgkPresentTryBeginStop(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter == NULL || InterlockedCompareExchange(&Adapter->PresentQueueStopping, 1, 0) != 0)
        return FALSE;
    KeMemoryBarrier();
    KeSetEvent(&Adapter->PresentStopEvent, IO_NO_INCREMENT, FALSE);
    DxgkpSignalVBlankWaiters(Adapter);
    return TRUE;
}

VOID
DxgkPresentBeginStop(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    (VOID)DxgkPresentTryBeginStop(Adapter);
}

VOID
DxgkPresentResume(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter == NULL)
        return;
    InterlockedExchange(&Adapter->VBlankResetActive, 0);
    KeClearEvent(&Adapter->PresentStopEvent);
    KeMemoryBarrier();
    InterlockedExchange(&Adapter->PresentQueueStopping, 0);
    DxgkpRunPresentQueues(Adapter);
}

VOID
DxgkPresentSubmissionsOpened(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ASSERT(Adapter != NULL);
    if (InterlockedCompareExchange(&Adapter->SubmitDmaStopping, 0, 0) == 0)
        DxgkpRunPresentQueues(Adapter);
}

VOID
DxgkPresentBeginReset(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter == NULL)
        return;
    InterlockedExchange(&Adapter->VBlankResetActive, 1);
    InterlockedIncrement64(&Adapter->VBlankResetGeneration);
    DxgkpFlipStop(Adapter, D3DDDI_ID_ALL);
    KeMemoryBarrier();
    if (!DxgkpAcquirePresentQueues(Adapter))
        return;
    DxgkpSignalVBlankWaiters(Adapter);
    DxgkpReleasePresentQueues(Adapter);
}

VOID
DxgkPresentCompleteReset(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter == NULL)
        return;
    KeMemoryBarrier();
    InterlockedExchange(&Adapter->VBlankResetActive, 0);
    /* The miniport reset invalidated its allocation opens; the persistent
     * CDD present bindings hold such opens and must be rebuilt. */
    InterlockedExchange(&Adapter->CddBindingsStale, 1);
}

VOID
DxgkPresentNotifyDeviceRemoved(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return;
    DxgkpSignalVBlankWaiters(Adapter);
    DxgkpReleasePresentQueues(Adapter);
}

static NTSTATUS
DxgkpValidateVBlankSource(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_opt_ PULONGLONG SynthesizedPeriod)
{
    D3DKMT_CURRENTDISPLAYMODE CurrentMode;
    D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId;
    BOOLEAN VsyncInterruptEnabled;
    BOOLEAN ModeKnown;
    BOOLEAN ScanoutPath;
    NTSTATUS Status;

    PAGED_CODE();

    if (SynthesizedPeriod != NULL)
        *SynthesizedPeriod = 0;
    VsyncInterruptEnabled = InterlockedCompareExchange(&Adapter->VsyncInterruptEnabled, 0, 0) != 0;
    RtlZeroMemory(&CurrentMode, sizeof(CurrentMode));
    CurrentMode.VidPnSourceId = VidPnSourceId;
    ModeKnown = NT_SUCCESS(DxgkVidPnQueryCurrentDisplayMode(Adapter, &CurrentMode));
    ScanoutPath = NT_SUCCESS(DxgkVidPnResolveTargetForSource(Adapter, VidPnSourceId, &TargetId));
    Status = DxgkPresentVBlankSourceStatus(VsyncInterruptEnabled, ModeKnown, ScanoutPath);
    if (NT_SUCCESS(Status) && SynthesizedPeriod != NULL &&
        DxgkPresentVBlankSourceSynthesized(VsyncInterruptEnabled, ModeKnown, ScanoutPath))
    {
        *SynthesizedPeriod = DxgkPresentVBlankSynthesizedPeriod(CurrentMode.DisplayMode.RefreshRate.Numerator,
                                                                CurrentMode.DisplayMode.RefreshRate.Denominator);
        ASSERT(*SynthesizedPeriod != 0);
        ASSERT(*SynthesizedPeriod <= DXGK_VBLANK_WAIT_TIMEOUT_100NS);
    }
    return Status;
}

static BOOLEAN
DxgkpVBlankWaitTargetGone(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ LONG64 ResetGeneration)
{
    return InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
           InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 ||
           InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0) != ResetGeneration ||
           (Device != NULL && InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE);
}

/*
 * A desktop source without hardware v-blank completes the wait at the next
 * boundary of its refresh period on the interrupt-time clock. Slot 0 of
 * WaitObjects is the caller's unlinked waiter event; the rest are the
 * caller's events, which end the wait as they do on a hardware source.
 */
static NTSTATUS
DxgkpWaitForSynthesizedVBlank(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ ULONGLONG Period,
    _In_ ULONG Count,
    _In_reads_(Count) PVOID *WaitObjects,
    _Out_writes_(Count) PKWAIT_BLOCK WaitBlocks)
{
    LARGE_INTEGER Timeout;
    ULONGLONG Now;
    LONG64 ResetGeneration;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Period != 0);
    ASSERT(Period <= DXGK_VBLANK_WAIT_TIMEOUT_100NS);
    ASSERT(Count >= 1);
    ASSERT(Count <= D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS + 1);
    ASSERT(WaitObjects[0] != NULL);

    ResetGeneration = InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0);
    if (DxgkpVBlankWaitTargetGone(Adapter, Device, ResetGeneration))
        return STATUS_DEVICE_REMOVED;
    Now = KeQueryInterruptTime();
    Timeout.QuadPart = -(LONGLONG)(Period - (Now % Period));
    ASSERT(Timeout.QuadPart < 0);
    ASSERT((ULONGLONG)-Timeout.QuadPart <= Period);
    Status = KeWaitForMultipleObjects(Count, WaitObjects, WaitAny, UserRequest, KernelMode, FALSE, &Timeout, WaitBlocks);
    if (DxgkpVBlankWaitTargetGone(Adapter, Device, ResetGeneration))
        return STATUS_DEVICE_REMOVED;
    ASSERT(Status != STATUS_WAIT_0);
    if (Status == STATUS_TIMEOUT)
        return DxgkPresentVBlankWaitResult(TRUE);
    return Status;
}

/*
 * Whether a v-blank wait that timed out should be held: the source's link is
 * configuring (scan-out stopped, v-blanks lost until it succeeds), or some
 * configuration began or ended since the wait last looked.
 */
static BOOLEAN
DxgkpVBlankHeldForLinkConfiguration(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Inout_ PLONG ObservedGeneration)
{
    LONG Generation = InterlockedCompareExchange(&Adapter->LinkConfigGeneration, 0, 0);
    BOOLEAN Held = Generation != *ObservedGeneration;

    if (VidPnSourceId < 32 &&
        (InterlockedCompareExchange(&Adapter->LinkConfiguringSources, 0, 0) & (LONG)(1UL << VidPnSourceId)) != 0)
    {
        Held = TRUE;
    }
    *ObservedGeneration = Generation;
    return Held;
}

NTSTATUS
DxgkpWaitForVerticalBlank(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ UINT NumObjects,
    _In_reads_opt_(NumObjects) CONST D3DKMT_PTR_TYPE *ObjectHandleArray)
{
    PVOID WaitObjects[D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS + 1];
    PVOID ReferencedObjects[D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS];
    KWAIT_BLOCK WaitBlocks[D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS + 1];
    PDXGKRNL_PRESENT_QUEUE Queue;
    DXGKRNL_VBLANK_WAITER Waiter;
    BOOLEAN WaiterLinked = FALSE;
    ULONGLONG SynthesizedPeriod = 0;
    ULONGLONG Began, Deadline, Now;
    LONG LinkGeneration;
    LARGE_INTEGER Timeout;
    KIRQL OldIrql;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();
    if (Adapter == NULL || NumObjects > D3DKMT_MAX_WAITFORVERTICALBLANK_OBJECTS || (NumObjects != 0 && ObjectHandleArray == NULL))
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(ReferencedObjects, sizeof(ReferencedObjects));
    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->PresentQueues == NULL || VidPnSourceId >= Adapter->PresentQueueCount)
    {
        Status = Adapter->PresentQueues == NULL ? Adapter->PresentQueueInitializationStatus : STATUS_INVALID_PARAMETER;
        goto Cleanup;
    }
    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
    for (Index = 0; Index < NumObjects; ++Index)
    {
        Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)ObjectHandleArray[Index], SYNCHRONIZE, *ExEventObjectType, UserMode, &ReferencedObjects[Index], NULL);
        if (!NT_SUCCESS(Status))
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }
        WaitObjects[Index + 1] = ReferencedObjects[Index];
    }
    Status = DxgkpValidateVBlankSource(Adapter, VidPnSourceId, &SynthesizedPeriod);
    RtlZeroMemory(&Waiter, sizeof(Waiter));
    KeInitializeEvent(&Waiter.Event, NotificationEvent, FALSE);
    WaitObjects[0] = &Waiter.Event;
    /* TODO: drive VBlankCount, flips and the DWM v-blank event from the synthesized cadence, and report its raster in GetScanLine */
    if (NT_SUCCESS(Status) && SynthesizedPeriod != 0)
        Status = DxgkpWaitForSynthesizedVBlank(Adapter, Device, SynthesizedPeriod, NumObjects + 1, WaitObjects, WaitBlocks);
    if (!NT_SUCCESS(Status) || SynthesizedPeriod != 0)
        goto Cleanup;
    KeAcquireSpinLock(&Queue->VBlankWaitLock, &OldIrql);
    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 || InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0)
    {
        KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
        Status = STATUS_DEVICE_REMOVED;
        goto Cleanup;
    }
    if (Device != NULL && InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
    {
        KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
        Status = STATUS_DEVICE_REMOVED;
        goto Cleanup;
    }
    Waiter.ResetGeneration = InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0);
    Waiter.TargetVBlank = InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0) + 1;
    InsertTailList(&Queue->VBlankWaiterList, &Waiter.Entry);
    WaiterLinked = TRUE;
    KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
    DxgkVsyncPowerDemand(Adapter);
    LinkGeneration = InterlockedCompareExchange(&Adapter->LinkConfigGeneration, 0, 0);
    Began = KeQueryInterruptTime();
    Deadline = Began + DXGK_VBLANK_WAIT_TIMEOUT_100NS;
    for (;;)
    {
        /* The source can disappear after validation, or its interrupts can
         * stop without an adapter reset. Bound the wait so it cannot pin a
         * syscall and its rundown references indefinitely. Spurious wakes
         * must not extend the deadline. */
        Now = KeQueryInterruptTime();
        Timeout.QuadPart = Now < Deadline ? -(LONGLONG)(Deadline - Now) : 0;
        Status = KeWaitForMultipleObjects(NumObjects + 1, WaitObjects, WaitAny, UserRequest, KernelMode, FALSE, &Timeout, WaitBlocks);
        if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 || InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 || InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0) != Waiter.ResetGeneration || (Device != NULL && InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE))
        {
            Status = STATUS_DEVICE_REMOVED;
            break;
        }
        if (Status >= STATUS_WAIT_1 && Status <= STATUS_WAIT_0 + NumObjects)
            break;
        if (Status != STATUS_WAIT_0 && Status != STATUS_TIMEOUT)
            break;
        KeAcquireSpinLock(&Queue->VBlankWaitLock, &OldIrql);
        if (InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0) >= Waiter.TargetVBlank)
        {
            KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
            Status = DxgkPresentVBlankWaitResult(TRUE);
            break;
        }
        if (Status == STATUS_TIMEOUT)
        {
            KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
            /* Across a link configuration the wait is held for the first
             * v-blank after scan-out resumes, within the same bounded grace
             * flips get, rather than failed for v-blanks the link lost. */
            if (DxgkpVBlankHeldForLinkConfiguration(Adapter, VidPnSourceId, &LinkGeneration) &&
                KeQueryInterruptTime() - Began < DXGK_MMIO_LINK_CONFIG_GRACE_100NS)
            {
                Deadline = KeQueryInterruptTime() + DXGK_VBLANK_WAIT_TIMEOUT_100NS;
                continue;
            }
            Status = DxgkpValidateVBlankSource(Adapter, VidPnSourceId, NULL);
            if (NT_SUCCESS(Status))
                Status = DxgkPresentVBlankWaitResult(FALSE);
            break;
        }
        KeClearEvent(&Waiter.Event);
        KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
    }

Cleanup:
    if (WaiterLinked)
    {
        KeAcquireSpinLock(&Queue->VBlankWaitLock, &OldIrql);
        RemoveEntryList(&Waiter.Entry);
        KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
    }
    for (Index = 0; Index < NumObjects; ++Index)
    {
        if (ReferencedObjects[Index] != NULL)
            ObDereferenceObject(ReferencedObjects[Index]);
    }
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
NTSTATUS
DxgkPresentOpenDwmVBlankEvent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PHANDLE EventHandle)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL || EventHandle == NULL)
        return STATUS_INVALID_PARAMETER;
    *EventHandle = NULL;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->PresentQueues == NULL ||
        VidPnSourceId >= Adapter->PresentQueueCount)
    {
        Status = Adapter->PresentQueues == NULL
                     ? Adapter->PresentQueueInitializationStatus
                     : STATUS_INVALID_PARAMETER;
        goto Cleanup;
    }
    if (InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0)
    {
        Status = STATUS_DEVICE_REMOVED;
        goto Cleanup;
    }

    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
    if (Queue->DwmVBlankEvent == NULL)
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Cleanup;
    }

    /*
     * HandleAttributes, rather than AccessMode, selects the handle table.
     * With attributes zero this creates a normal wait-only handle in the
     * requesting process; KernelMode authorizes the kernel-owned unnamed
     * event without letting user mode signal it.
     */
    Status = ObOpenObjectByPointer(Queue->DwmVBlankEvent,
                                   0,
                                   NULL,
                                   SYNCHRONIZE,
                                   *ExEventObjectType,
                                   KernelMode,
                                   EventHandle);

Cleanup:
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

NTSTATUS
DxgkPresentSetSyncRefreshCountWaitTarget(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG TargetSyncRefreshCount)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    LONG64 VBlankCount;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->PresentQueues == NULL ||
        VidPnSourceId >= Adapter->PresentQueueCount)
    {
        Status = Adapter->PresentQueues == NULL
                     ? Adapter->PresentQueueInitializationStatus
                     : STATUS_INVALID_PARAMETER;
        goto Cleanup;
    }

    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
    KeAcquireSpinLock(&Queue->VBlankWaitLock, &OldIrql);
    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
        InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0)
    {
        Status = STATUS_DEVICE_REMOVED;
    }
    else if (Queue->DwmVBlankEvent == NULL)
    {
        Status = STATUS_DEVICE_NOT_READY;
    }
    else
    {
        VBlankCount =
            InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0);
        KeClearEvent(Queue->DwmVBlankEvent);
        Queue->DwmVBlankTarget = TargetSyncRefreshCount;
        Queue->DwmVBlankTargetArmed = TRUE;
        if (DxgkPresentCoreRefreshTargetShouldSignalImmediately(
                (ULONG)VBlankCount,
                TargetSyncRefreshCount))
        {
            Queue->DwmVBlankTargetArmed = FALSE;
            KeSetEvent(Queue->DwmVBlankEvent, IO_NO_INCREMENT, FALSE);
        }
        Status = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
    if (NT_SUCCESS(Status))
        DxgkVsyncPowerDemand(Adapter);

Cleanup:
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}
#endif

static VOID
DxgkpEndScanoutRead(PKEVENT *Event)
{
    if (*Event)
    {
        KeSetEvent(*Event, IO_NO_INCREMENT, FALSE);
        ObDereferenceObject(*Event);
        *Event = NULL;
    }
}

VOID
DxgkPresentSourceGivenUp(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    PLIST_ENTRY Link;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    if (!DxgkpAcquirePresentQueues(Adapter))
        return;
    Queue = Adapter->PresentQueues;
    if (Queue != NULL && VidPnSourceId < Adapter->PresentQueueCount)
    {
        Queue += VidPnSourceId;
        KeWaitForSingleObject(&Queue->MmioPresentMutex, Executive, KernelMode, FALSE, NULL);
        if (DxgkVidPnGetCompositorGeneration(Adapter, VidPnSourceId) == 0)
        {
            DxgkpEndScanoutRead(&Queue->PendingReleased);
            DxgkpEndScanoutRead(&Queue->CurrentReleased);
            for (Link = Queue->MmioUnconfirmedList.Flink; Link != &Queue->MmioUnconfirmedList; Link = Link->Flink)
                DxgkpEndScanoutRead(&CONTAINING_RECORD(Link, DXGKP_UNCONFIRMED_FLIP, ListEntry)->Released);
        }
        KeReleaseMutex(&Queue->MmioPresentMutex, FALSE);
    }
    DxgkpReleasePresentQueues(Adapter);
}

VOID
DxgkPresentReturnGivenUpSources(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Adapter->KmdExclusiveOwnerThread != PsGetCurrentThread());
    ASSERT(Adapter->Level3TransitionOwnerThread != PsGetCurrentThread());
    for (SourceId = 0; SourceId < DXGKP_MAX_SOURCES; ++SourceId)
        DxgkPresentSourceGivenUp(Adapter, SourceId);
}

VOID
DxgkpReleasePresentEntry(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    if (Entry == NULL)
        return;
    if (Entry->RedirectedBltPresentAdmitted)
    {
        DxgkQueueRedirectedBltPresent(Entry->RedirectedBltWork, &Entry->RedirectedBltPresent, FALSE, NULL, 0, NULL);
        Entry->RedirectedBltWork = NULL;
        Entry->RedirectedBltPresentAdmitted = FALSE;
    }
    if (Entry->RedirectedBltWork != NULL)
    {
        DxgkFreeRedirectedBltWork(Entry->RedirectedBltWork);
        Entry->RedirectedBltWork = NULL;
    }
    if (Entry->PresentLimitReservationOwned)
    {
        ASSERT(Entry->Device != NULL);
        if (Entry->Device != NULL)
            DxgkPresentLimitCoreRelease(DxgkDevicePresentLimitForSource(&Entry->Device->PresentLimit, Entry->VidPnSourceId));
        Entry->PresentLimitReservationOwned = FALSE;
    }
    if (Entry->CrossAdapterQueue != NULL)
    {
        DxgkPresentLimitCoreRelease(&Entry->CrossAdapterQueue->CrossAdapterLimit);
        Entry->CrossAdapterQueue = NULL;
    }
    if (Entry->MmioFlipBinding != NULL)
    {
        (VOID)DxgkVidMmDestroyPresentBinding(Entry->Device, Entry->MmioFlipBinding);
        Entry->MmioFlipBinding = NULL;
    }
    if (Entry->DestinationOpenBindingReference != NULL)
        DxgkVidMmDereferenceLogicalAllocation(Entry->DestinationOpenBindingReference);
    if (Entry->SourceOpenBindingReference != NULL)
        DxgkVidMmDereferenceLogicalAllocation(Entry->SourceOpenBindingReference);
    if (Entry->DestinationAllocation != NULL)
        DxgkVidMmDereferenceAllocation(Entry->DestinationAllocation);
    if (Entry->SourceAllocation != NULL)
        DxgkVidMmDereferenceAllocation(Entry->SourceAllocation);
    while (Entry->OverlayCount != 0)
    {
        PDXGKVMM_ALLOCATION Overlay = Entry->Overlays[--Entry->OverlayCount].Allocation;

        if (Overlay != NULL)
            DxgkVidMmDereferenceAllocation(Overlay);
    }
    if (Entry->Context != NULL)
        DxgkDereferenceContext(Entry->Context);
    DxgkDeviceWorkDestroy(Entry->DeviceWork);
    Entry->DeviceWork = NULL;
    if (Entry->Device != NULL)
        DxgkDereferenceDevice(Entry->Device);
    if (Entry->DstSubRects != NULL)
        ExFreePoolWithTag(Entry->DstSubRects, TAG_DXGK_PRESENT);
    Entry->DestinationAllocation = NULL;
    Entry->SourceAllocation = NULL;
    Entry->DestinationOpenBindingReference = NULL;
    Entry->SourceOpenBindingReference = NULL;
    Entry->DestinationOpenBindingHandle = NULL;
    Entry->SourceOpenBindingHandle = NULL;
    Entry->Context = NULL;
    Entry->Device = NULL;
    Entry->DstSubRects = NULL;
    Entry->DstSubRectCount = 0;
    DxgkpReleaseSharedSurfaceSnapshot(&Entry->SharedSurface);
    Entry->SourceIsSharedPrimary = FALSE;
    Entry->SourceIsSharedShadow = FALSE;
    Entry->DestinationIsSharedPrimary = FALSE;
    Entry->DestinationIsSharedShadow = FALSE;
    DxgkpEndScanoutRead(&Entry->FlipReleased);
    if (Entry->FlipCompletion)
    {
        DXGK_FLIP_COMPLETION *Completion = Entry->FlipCompletion;
        Entry->FlipCompletion = NULL;
        KeSetEvent(&Completion->Done, IO_NO_INCREMENT, FALSE);
    }
}

static NTSTATUS
DxgkpCompleteRedirectedBltPresent(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry,
    _In_ NTSTATUS ExecutionStatus)
{
    const RECT *DirtyRects;
    UINT DirtyRectCount;

    if (!NT_SUCCESS(ExecutionStatus) ||
        !Entry->RedirectedBltPresentAdmitted)
    {
        return ExecutionStatus;
    }

    if (Entry->DestinationAllocation == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    if (Entry->DstSubRectCount != 0)
    {
        DirtyRects = Entry->DstSubRects;
        DirtyRectCount = Entry->DstSubRectCount;
    }
    else
    {
        DirtyRects = &Entry->DstRect;
        DirtyRectCount = 1;
    }

    DxgkPublishRedirectionPresent(Entry->DestinationAllocation,
                                  Entry->SubmissionNodeOrdinal,
                                  Entry->SubmissionFenceId);
    DxgkQueueRedirectedBltPresent(Entry->RedirectedBltWork,
                                  &Entry->RedirectedBltPresent,
                                  TRUE,
                                  DirtyRects,
                                  DirtyRectCount,
                                  Entry->Context);
    Entry->RedirectedBltWork = NULL;
    Entry->RedirectedBltPresentAdmitted = FALSE;
    return ExecutionStatus;
}

static VOID
DxgkpAccountPresent(
    PDXGKRNL_ADAPTER Adapter,
    PDXGKRNL_PRESENT_QUEUE Queue,
    PDXGKRNL_PRESENT_ENTRY Entry,
    LONG Epoch,
    DXGK_PRESENT_DISPATCH *Dispatch)
{
    BOOLEAN Show;
    BOOLEAN Demand = FALSE;
    ULONG Source = Queue->VidPnSourceId;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Entry->Device != NULL);
    ASSERT(!Dispatch || Entry->SubmissionFenceId);
    if (Entry->Type == DxgkPresentTypeFlip)
        InterlockedExchange(&Queue->DmaFlipActive, TRUE);
    else if (Entry->DestinationIsSharedPrimary)
        InterlockedExchange(&Queue->DmaFlipActive, FALSE);
    InterlockedIncrement(&Queue->PresentedFrameCount);
    if (Entry->Type == DxgkPresentTypeFlip && Entry->SubmissionFenceId)
    {
        Show = ReadAcquire(&Queue->FrameEpoch) == Epoch;
        if (!Show)
            Demand = DxgkpTrackSubmittedFlip(Adapter, Queue, Epoch, Entry->PresentId);
    }
    else
        Show = DxgkpRecordScanoutFrame(Queue, Epoch);
    if (Dispatch)
    {
        Dispatch->Show = Show;
        Dispatch->Demand = Demand;
    }
    else if (Demand)
        DxgkVsyncPowerDemand(Adapter);
    else if (Show)
        DxgkPresentSetVisibilityIfDeferred(Adapter, Source, Epoch);
    /* FIXME: a flip is counted when it is submitted, not when the flip reaches the screen */
    if (Source < DXGKP_PRESENT_STATS_SOURCES)
    {
        InterlockedExchange64(&Entry->Device->PresentStatsRefresh[Source], InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0));
        InterlockedExchange64(&Entry->Device->PresentStatsQpc[Source], KeQueryPerformanceCounter(NULL).QuadPart);
        InterlockedIncrement(&Entry->Device->PresentStatsCount[Source]);
    }
}

VOID
DxgkpPublishPresentDispatch(DXGK_PRESENT_DISPATCH *Dispatch, ULONG Node, ULONG Fence, BOOLEAN Shown)
{
    PDXGKRNL_PRESENT_ENTRY Entry = &Dispatch->Entry;
    PDXGKRNL_ADAPTER Adapter = Entry->Device->Adapter;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Fence != 0);
    ASSERT(!Entry->SubmissionFenceId);
    ASSERT(Node == Entry->Context->NodeOrdinal);
    Entry->SubmissionNodeOrdinal = Node;
    Entry->SubmissionFenceId = Fence;
    Status = DxgkpCompleteRedirectedBltPresent(Entry, STATUS_SUCCESS);
    ASSERT(NT_SUCCESS(Status));
    if (NT_SUCCESS(Status) && DxgkpAcquirePresentQueues(Adapter))
    {
        PDXGKRNL_PRESENT_QUEUE Queues = Adapter->PresentQueues;
        if (Shown && Queues && Entry->VidPnSourceId < Adapter->PresentQueueCount)
            DxgkpAccountPresent(Adapter, &Queues[Entry->VidPnSourceId], Entry, Dispatch->Epoch, Dispatch);
        DxgkpReleasePresentQueues(Adapter);
    }
}

NTSTATUS DxgkPresentSetQueuedLimit(_In_ PDXGKRNL_DEVICE Device, _In_ ULONG RequestedLimit)
{
    NTSTATUS Status;

    if (Device == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        return STATUS_DEVICE_REMOVED;
    if (Device->Adapter->NumberOfVideoPresentSources == 0)
        return DxgkDevicePresentLimitSet(&Device->PresentLimit, RequestedLimit, DXGKRNL_DEFAULT_QUEUED_PRESENT_LIMIT, DXGKRNL_PRESENT_QUEUE_DEPTH);
    if (!DxgkpAcquirePresentQueues(Device->Adapter))
        return STATUS_DEVICE_REMOVED;
    Status = DxgkDevicePresentLimitSet(&Device->PresentLimit, RequestedLimit, DXGKRNL_DEFAULT_QUEUED_PRESENT_LIMIT, DXGKRNL_PRESENT_QUEUE_DEPTH);
    DxgkpReleasePresentQueues(Device->Adapter);
    return Status;
}

NTSTATUS DxgkPresentGetQueuedLimit(_In_ PDXGKRNL_DEVICE Device, _Out_ PUINT QueuedPresentLimit)
{
    if (Device == NULL || QueuedPresentLimit == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        return STATUS_DEVICE_REMOVED;
    if (Device->Adapter->NumberOfVideoPresentSources == 0)
    {
        *QueuedPresentLimit = DxgkPresentLimitCoreGetLimit(DxgkDevicePresentLimitForSource(&Device->PresentLimit, 0));
        return STATUS_SUCCESS;
    }
    if (!DxgkpAcquirePresentQueues(Device->Adapter))
        return STATUS_DEVICE_REMOVED;
    *QueuedPresentLimit = DxgkPresentLimitCoreGetLimit(DxgkDevicePresentLimitForSource(&Device->PresentLimit, 0));
    DxgkpReleasePresentQueues(Device->Adapter);
    return STATUS_SUCCESS;
}

NTSTATUS DxgkPresentGetPendingFlipLimit(_In_ PDXGKRNL_DEVICE Device, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _Out_ PUINT QueuedPendingFlipLimit)
{
    PDXGKRNL_ADAPTER Adapter;
    NTSTATUS Status;

    if (Device == NULL || QueuedPendingFlipLimit == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        return STATUS_DEVICE_REMOVED;
    Adapter = Device->Adapter;
    if (Adapter == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->State != DxgkAdapterStateStarted || Adapter->PresentQueues == NULL || VidPnSourceId >= Adapter->PresentQueueCount)
        Status = Adapter->State != DxgkAdapterStateStarted ? STATUS_DEVICE_REMOVED : STATUS_INVALID_PARAMETER;
    else
    {
        *QueuedPendingFlipLimit = DXGKRNL_DEFAULT_PENDING_FLIP_LIMIT;
        Status = STATUS_SUCCESS;
    }
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

NTSTATUS
DxgkPresentGetDeviceStats(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ D3DKMT_PRESENT_STATS *Stats,
    _Out_opt_ D3DKMT_PRESENT_STATS_DWM *StatsDwm)
{
    PDXGKRNL_ADAPTER Adapter = Device->Adapter;
    PDXGKRNL_PRESENT_QUEUE Queue;

    RtlZeroMemory(Stats, sizeof(*Stats));
    if (StatsDwm != NULL)
        RtlZeroMemory(StatsDwm, sizeof(*StatsDwm));
    if (Adapter->State != DxgkAdapterStateStarted)
        return STATUS_DEVICE_REMOVED;
    if (VidPnSourceId >= Adapter->NumberOfVideoPresentSources)
        return STATUS_INVALID_PARAMETER;
    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->PresentQueues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
    {
        Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
        Stats->SyncRefreshCount = (UINT)InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0);
        Stats->SyncQPCTime.QuadPart = InterlockedCompareExchange64(&Queue->LastVBlankQpc, 0, 0);
    }
    DxgkpReleasePresentQueues(Adapter);
    if (VidPnSourceId < DXGKP_PRESENT_STATS_SOURCES)
    {
        Stats->PresentCount = (UINT)InterlockedCompareExchange(&Device->PresentStatsCount[VidPnSourceId], 0, 0);
        Stats->PresentRefreshCount =
            (UINT)InterlockedCompareExchange64(&Device->PresentStatsRefresh[VidPnSourceId], 0, 0);
        if (StatsDwm != NULL)
            StatsDwm->PresentQPCTime.QuadPart =
                InterlockedCompareExchange64(&Device->PresentStatsQpc[VidPnSourceId], 0, 0);
    }
    if (StatsDwm != NULL)
    {
        StatsDwm->PresentCount = Stats->PresentCount;
        StatsDwm->PresentRefreshCount = Stats->PresentRefreshCount;
        StatsDwm->SyncRefreshCount = Stats->SyncRefreshCount;
        StatsDwm->SyncQPCTime = Stats->SyncQPCTime;
    }
    return STATUS_SUCCESS;
}

NTSTATUS DxgkPresentGetQueueLimitState(_In_ PDXGKRNL_DEVICE Device, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _Out_ PBOOLEAN LimitReached)
{
    PDXGKRNL_ADAPTER Adapter;
    NTSTATUS Status;

    if (Device == NULL || LimitReached == NULL)
        return STATUS_INVALID_PARAMETER;
    if (InterlockedCompareExchange(&Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
        return STATUS_DEVICE_REMOVED;
    Adapter = Device->Adapter;
    if (Adapter == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DEVICE_REMOVED;
    if (Adapter->State != DxgkAdapterStateStarted || Adapter->PresentQueues == NULL || VidPnSourceId >= Adapter->PresentQueueCount)
        Status = Adapter->State != DxgkAdapterStateStarted ? STATUS_DEVICE_REMOVED : STATUS_INVALID_PARAMETER;
    else
    {
        *LimitReached = DxgkPresentLimitCoreIsReached(DxgkDevicePresentLimitForSource(&Device->PresentLimit, VidPnSourceId));
        Status = STATUS_SUCCESS;
    }
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

static NTSTATUS
DxgkpCaptureSharedSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Snapshot != NULL);
    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    Snapshot->RundownHeld = TRUE;
    Snapshot->Adapter = Adapter;
    Snapshot->Generation = Adapter->SharedSurfaceGeneration;
    Snapshot->PrimaryHandle = Adapter->SharedPrimaryAllocationHandle;
    Snapshot->ShadowHandle = Adapter->SharedShadowAllocationHandle;
    Snapshot->VidPnSourceId = Adapter->SharedPrimaryVidPnSourceId;
    Snapshot->PrimaryWidth = Adapter->SharedPrimaryWidth;
    Snapshot->PrimaryHeight = Adapter->SharedPrimaryHeight;
    Snapshot->PrimaryFormat = Adapter->SharedPrimaryFormat;
    Snapshot->ShadowWidth = Adapter->SharedShadowWidth;
    Snapshot->ShadowHeight = Adapter->SharedShadowHeight;
    Snapshot->ShadowPitch = Adapter->SharedShadowPitch;
    Snapshot->ShadowFormat = Adapter->SharedShadowFormat;
    Snapshot->ShadowFb = Adapter->ShadowFb;
    Snapshot->ShadowFbPitch = Adapter->ShadowFbPitch;
    Snapshot->ShadowFbSize = Adapter->ShadowFbSize;
    Snapshot->ShadowFbPoolOwned = Adapter->ShadowFbPoolOwned;
    Snapshot->CommittedWidth = Adapter->CommittedWidth;
    Snapshot->CommittedHeight = Adapter->CommittedHeight;
    Snapshot->Orientation = Adapter->VidPnCommitted ? DxgkVidPnGetSourceOrientation(Adapter, Adapter->SharedPrimaryVidPnSourceId) : 0;
    Snapshot->DesktopSize.cx = (LONG)Adapter->CommittedWidth;
    Snapshot->DesktopSize.cy = (LONG)Adapter->CommittedHeight;
    DisplayTurnSize(Snapshot->Orientation, &Snapshot->DesktopSize, &Snapshot->DesktopSize);
    Snapshot->PostDisplayVirtualAddress = Adapter->PostDisplayVirtualAddress;
    Snapshot->PostDisplayMappingSize = Adapter->PostDisplayMappingSize;
    Snapshot->PostDisplayPitch = Adapter->PostDisplayPitch;
    Snapshot->PostDisplayHeight = Adapter->PostDisplayHeight;
    Snapshot->VidPnCommitted = Adapter->VidPnCommitted;
    Snapshot->HeadlessDesktop = Adapter->HeadlessDesktop;

    if (Snapshot->PrimaryHandle != NULL)
    {
        Status = DxgkVidMmReferenceAllocation(Snapshot->PrimaryHandle, Adapter, NULL, &Snapshot->PrimaryAllocation);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Snapshot->ShadowHandle != NULL)
    {
        Status = DxgkVidMmReferenceAllocation(Snapshot->ShadowHandle, Adapter, NULL, &Snapshot->ShadowAllocation);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return Status;
}

NTSTATUS
DxgkpAcquireSharedSurfaceSnapshot(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (Adapter == NULL || Snapshot == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Snapshot, sizeof(*Snapshot));
    (VOID)KeWaitForSingleObject(&Adapter->SharedPrimaryMutex, Executive, KernelMode, FALSE, NULL);
    if (ExAcquireRundownProtection(&Adapter->SharedSurfaceRundown))
        Status = DxgkpCaptureSharedSurface(Adapter, Snapshot);
    else
        Status = STATUS_DELETE_PENDING;
    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
    if (!NT_SUCCESS(Status))
        DxgkpReleaseSharedSurfaceSnapshot(Snapshot);
    return Status;
}

VOID
DxgkpReleaseSharedSurfaceSnapshot(
    _Inout_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    PDXGKRNL_ADAPTER Adapter;

    if (Snapshot == NULL)
        return;
    Adapter = Snapshot->Adapter;
    if (Snapshot->ShadowAllocation != NULL)
        DxgkVidMmDereferenceAllocation(Snapshot->ShadowAllocation);
    if (Snapshot->PrimaryAllocation != NULL)
        DxgkVidMmDereferenceAllocation(Snapshot->PrimaryAllocation);
    if (Snapshot->RundownHeld)
    {
        ASSERT(Adapter != NULL);
        if (Adapter != NULL)
            ExReleaseRundownProtection(&Adapter->SharedSurfaceRundown);
    }
    Snapshot->Adapter = NULL;
    Snapshot->PrimaryAllocation = NULL;
    Snapshot->ShadowAllocation = NULL;
    Snapshot->RundownHeld = FALSE;
}

VOID
DxgkpBeginSharedSurfaceMutationLocked(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PAGED_CODE();

    ASSERT(Adapter != NULL);
    if (Adapter == NULL)
        return;
    Adapter->SharedSurfaceMutationDepth++;
    if (Adapter->SharedSurfaceMutationDepth == 1)
        ExWaitForRundownProtectionRelease(&Adapter->SharedSurfaceRundown);
}

static const DXGKP_SOURCE_SCAN_STATE *
DxgkpSourceScanState(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    static const DXGKP_SOURCE_SCAN_STATE Unknown;

    return VidPnSourceId < RTL_NUMBER_OF(Adapter->SourceScanStates) ? &Adapter->SourceScanStates[VidPnSourceId] : &Unknown;
}

static VOID
DxgkpRecordSourceScanStates(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Count = min(Adapter->NumberOfVideoPresentSources, RTL_NUMBER_OF(Adapter->SourceScanStates));
    ULONG SourceId;

    C_ASSERT(DXGKP_SCAN_STATE_SOURCES == DXGKP_MAX_SOURCES);
    PAGED_CODE();
    ASSERT(Adapter->SharedSurfaceMutationDepth == 0);
    for (SourceId = 0; SourceId < Count; ++SourceId)
    {
        PDXGKP_SOURCE_SCAN_STATE State = &Adapter->SourceScanStates[SourceId];
        DXGKP_SOURCE_SCAN_STATE New;
        D3DKMT_CURRENTDISPLAYMODE Current;
        D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId;

        RtlZeroMemory(&New, sizeof(New));
        RtlZeroMemory(&Current, sizeof(Current));
        Current.VidPnSourceId = SourceId;
        if (NT_SUCCESS(DxgkVidPnQueryCurrentDisplayMode(Adapter, &Current)))
        {
            New.Width = Current.DisplayMode.Width;
            New.Height = Current.DisplayMode.Height;
            New.Format = Current.DisplayMode.Format;
            New.Rotation = Current.DisplayMode.DisplayOrientation;
        }
        New.HasPath = NT_SUCCESS(DxgkVidPnResolveTargetForSource(Adapter, SourceId, &TargetId));
        New.PathLost = !New.HasPath && (Adapter->VidPnCommitted || Adapter->HeadlessDesktop) &&
                       (Adapter->MiniportContext == NULL || !Adapter->MiniportContext->IsDisplayOnlyDriver);
        if (New.Width == State->Width && New.Height == State->Height && New.Format == State->Format &&
            New.Rotation == State->Rotation && New.HasPath == State->HasPath && New.PathLost == State->PathLost)
            continue;
        New.Generation = Adapter->SharedSurfaceGeneration;
        ASSERT(New.Generation > State->Generation);
        *State = New;
    }
}

static VOID
DxgkpForgetStaleFlips(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG64 Generation)
{
    PDXGKRNL_PRESENT_QUEUE Queues;
    KIRQL OldIrql;
    ULONG Index;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return;
    Queues = Adapter->PresentQueues;
    for (Index = 0; Queues != NULL && Index < Adapter->PresentQueueCount; ++Index)
    {
        const DXGKP_SOURCE_SCAN_STATE *State = DxgkpSourceScanState(Adapter, Index);

        if (!State->PathLost && State->Generation != Generation)
            continue;
        KeAcquireSpinLock(&Queues[Index].QueueLock, &OldIrql);
        InterlockedExchange64(&Queues[Index].FlipPresentId, 0);
        Queues[Index].ProgrammedPresentId = 0;
        KeReleaseSpinLock(&Queues[Index].QueueLock, OldIrql);
        InterlockedExchange(&Queues[Index].DmaFlipActive, FALSE);
    }
    DxgkpReleasePresentQueues(Adapter);
}

VOID
DxgkpEndSharedSurfaceMutationLocked(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PAGED_CODE();

    ASSERT(Adapter != NULL);
    ASSERT(Adapter == NULL || Adapter->SharedSurfaceMutationDepth != 0);
    if (Adapter == NULL || Adapter->SharedSurfaceMutationDepth == 0)
        return;
    Adapter->SharedSurfaceMutationDepth--;
    if (Adapter->SharedSurfaceMutationDepth != 0)
        return;
    Adapter->SharedSurfaceGeneration++;
    InterlockedExchange(&Adapter->SharedSurfaceAvailable, Adapter->ShadowFb != NULL && Adapter->ShadowFbPitch != 0 ? 1 : 0);
    DxgkpRecordSourceScanStates(Adapter);
    DxgkpForgetStaleFlips(Adapter, Adapter->SharedSurfaceGeneration);
    ExReInitializeRundownProtection(&Adapter->SharedSurfaceRundown);
    DxgkpRunPresentQueues(Adapter);
}

FORCEINLINE ULONGLONG
DxgkpPresentTraceNow100ns(VOID)
{
    return KeQueryInterruptTime();
}

FORCEINLINE ULONGLONG
DxgkpPresentTraceElapsedUs(
    _In_ ULONGLONG Start100ns)
{
    ULONGLONG End100ns = KeQueryInterruptTime();

    if (End100ns <= Start100ns)
        return 0;

    return (End100ns - Start100ns) / 10ULL;
}

FORCEINLINE BOOLEAN
DxgkpShouldTraceOrdinal(
    _In_ LONG Ordinal)
{
    return (Ordinal <= DXGK_PRESENT_TRACE_BURST ||
            ((Ordinal % DXGK_PRESENT_TRACE_PERIOD) == 0));
}

static ULONG
DxgkpSurfaceCopyPitch(
    _In_opt_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG DefaultPitch)
{
    SIZE_T CandidatePitch;

    if (DefaultPitch != 0)
        return DefaultPitch;

    if (Allocation != NULL &&
        Height != 0 &&
        Allocation->Size >= (SIZE_T)Width * sizeof(ULONG) &&
        (Allocation->Size % Height) == 0)
    {
        CandidatePitch = Allocation->Size / Height;
        if (CandidatePitch >= (SIZE_T)Width * sizeof(ULONG) &&
            CandidatePitch <= MAXULONG)
        {
            return (ULONG)CandidatePitch;
        }
    }

    return Width * sizeof(ULONG);
}

static NTSTATUS
DxgkpCopyShadowToSharedPrimary(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION PrimaryAllocation,
    _In_ const DXGKRNL_SHARED_SURFACE_SNAPSHOT *SharedSurface)
{
    PBYTE DestinationVa = NULL;
    PBYTE SourceVa;
    ULONG Width;
    ULONG Height;
    ULONG SourcePitch;
    ULONG DestinationPitch;
    ULONG RowBytes;
    ULONG Row;
    NTSTATUS Status;

    if (Adapter == NULL || PrimaryAllocation == NULL || SharedSurface == NULL)
        return STATUS_INVALID_PARAMETER;

    if (SharedSurface->ShadowFb == NULL || SharedSurface->ShadowFbPitch == 0)
        return STATUS_INVALID_PARAMETER;

    Width = SharedSurface->PrimaryWidth;
    Height = SharedSurface->PrimaryHeight;

    if (SharedSurface->ShadowWidth != 0 && SharedSurface->ShadowWidth < Width)
        Width = SharedSurface->ShadowWidth;
    if (SharedSurface->ShadowHeight != 0 && SharedSurface->ShadowHeight < Height)
        Height = SharedSurface->ShadowHeight;

    if (SharedSurface->Orientation != 0)
    {
        Width = (ULONG)SharedSurface->DesktopSize.cx;
        Height = (ULONG)SharedSurface->DesktopSize.cy;
        if (SharedSurface->PrimaryWidth < SharedSurface->CommittedWidth || SharedSurface->PrimaryHeight < SharedSurface->CommittedHeight)
            return STATUS_INVALID_PARAMETER;
    }

    if (Width == 0 || Height == 0 || Width > (MAXULONG / sizeof(ULONG)))
        return STATUS_INVALID_PARAMETER;

    SourcePitch = SharedSurface->ShadowFbPitch;
    RowBytes = Width * sizeof(ULONG);
    if (SourcePitch < RowBytes || SharedSurface->ShadowFbSize < ((SIZE_T)(Height - 1) * SourcePitch) + RowBytes)
        return STATUS_INVALID_PARAMETER;

    Status = DxgkVidMmMapAllocationCpu(PrimaryAllocation, (PVOID *)&DestinationVa);
    if (!NT_SUCCESS(Status))
        return Status;

    DestinationPitch = DxgkpSurfaceCopyPitch(PrimaryAllocation, SharedSurface->PrimaryWidth, SharedSurface->PrimaryHeight, 0);
    SourceVa = (PBYTE)SharedSurface->ShadowFb;
    if (SharedSurface->Orientation != 0)
    {
        RECTL Desktop = {0, 0, SharedSurface->DesktopSize.cx, SharedSurface->DesktopSize.cy};

        if (DestinationPitch < SharedSurface->CommittedWidth * sizeof(ULONG) ||
            PrimaryAllocation->Size < ((SIZE_T)(SharedSurface->CommittedHeight - 1) * DestinationPitch) +
                                          SharedSurface->CommittedWidth * sizeof(ULONG))
        {
            return STATUS_INVALID_PARAMETER;
        }
        DisplayTurnBits(SharedSurface->Orientation, &SharedSurface->DesktopSize, SourceVa, (LONG)SourcePitch,
                        DestinationVa, (LONG)DestinationPitch, &Desktop);
        return STATUS_SUCCESS;
    }
    if (DestinationPitch < RowBytes || PrimaryAllocation->Size < ((SIZE_T)(Height - 1) * DestinationPitch) + RowBytes)
        return STATUS_INVALID_PARAMETER;

    for (Row = 0; Row < Height; ++Row)
        RtlCopyMemory(DestinationVa + ((SIZE_T)Row * DestinationPitch), SourceVa + ((SIZE_T)Row * SourcePitch), RowBytes);

    return STATUS_SUCCESS;
}

/*
 * Program the base-plane flip through the multi-plane overlay DDI when the
 * miniport implements it (documented Windows behavior: MPO-capable drivers
 * receive flips as one-plane MPO configurations).  Returns STATUS_NOT_-
 * SUPPORTED to let the caller fall back to the legacy SetVidPnSourceAddress.
 */
static BOOLEAN
DxgkpHasPrimaryScanout(_In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter->MiniportContext == NULL || Adapter->MiniportContext->IsDisplayOnlyDriver)
        return FALSE;
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    if (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3) != NULL)
        return TRUE;
#endif
    return DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay) != NULL ||
           DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) != NULL;
}

static NTSTATUS
DxgkpProgramScanoutViaMpo(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ LARGE_INTEGER PrimaryAddress,
    _In_ ULONG64 PresentId,
    _In_ D3DDDI_FLIPINTERVAL_TYPE FlipInterval,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY MpoArgs;
    DXGK_MULTIPLANE_OVERLAY_PLANE Plane;
    PDXGKDDI_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY PfnSetMpo;
    NTSTATUS Status;

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    if (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3) != NULL)
    {
        DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args3;
        DXGK_MULTIPLANE_OVERLAY_PLANE3 Plane3, *PlanePointer = &Plane3;
        DXGK_PRIMARYCONTEXTDATA Primary, *PrimaryPointer = &Primary;
        DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION PostComposition;

        RtlZeroMemory(&Primary, sizeof(Primary));
        Primary.hAllocation = Allocation->MiniportHandle;
        Primary.SegmentId = (WORD)Allocation->SegmentId;
        Primary.SegmentAddress = PrimaryAddress;
        RtlZeroMemory(&Plane3, sizeof(Plane3));
        Plane3.PresentId = PresentId;
        Plane3.InputFlags.Enabled = 1;
        Plane3.InputFlags.FlipImmediate = (FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE);
        Plane3.InputFlags.FlipOnNextVSync = !Plane3.InputFlags.FlipImmediate;
        Plane3.ContextCount = 1;
        Plane3.ppContextData = &PrimaryPointer;
        Plane3.PlaneAttributes.SrcRect.right = (LONG)Width;
        Plane3.PlaneAttributes.SrcRect.bottom = (LONG)Height;
        Plane3.PlaneAttributes.DstRect = Plane3.PlaneAttributes.SrcRect;
        Plane3.PlaneAttributes.ClipRect = Plane3.PlaneAttributes.SrcRect;
        Plane3.PlaneAttributes.Rotation = D3DDDI_ROTATION_IDENTITY;
        Plane3.PlaneAttributes.StretchQuality = DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY_BILINEAR;
        RtlZeroMemory(&Args3, sizeof(Args3));
        Args3.VidPnSourceId = VidPnSourceId;
        Args3.PlaneCount = 1;
        Args3.ppPlanes = &PlanePointer;
        RtlZeroMemory(&PostComposition, sizeof(PostComposition));
        if (DxgkPresentCorePostCompositionRects(Width, Height, &PostComposition.SrcRect, &PostComposition.DstRect))
        {
            PostComposition.Rotation = D3DDDI_ROTATION_IDENTITY;
            Args3.pPostComposition = &PostComposition;
        }

        if (!DxgkAcquireKmdCall(Adapter))
            return STATUS_DELETE_PENDING;
        Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3)(Adapter->MiniportDeviceContext, &Args3);
        if (Status == STATUS_RETRY && Args3.OutputFlags.PrePresentNeeded && KeGetCurrentIrql() == PASSIVE_LEVEL)
        {
            Args3.InputFlags.RetryAtLowerIrql = 1;
            Args3.OutputFlags.Value = 0;
            Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3)(Adapter->MiniportDeviceContext, &Args3);
        }
        DxgkReleaseKmdCall(Adapter);
        return Status;
    }
#endif

    PfnSetMpo = DXGK_CB_FULL(Adapter,
                             DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay);
    if (PfnSetMpo == NULL ||
        Width == 0 ||
        Height == 0)
    {
        return STATUS_NOT_SUPPORTED;
    }

    RtlZeroMemory(&Plane, sizeof(Plane));
    Plane.LayerIndex = 0;
    Plane.Enabled = TRUE;
    Plane.AllocationSegment = Allocation->SegmentId;
    Plane.AllocationAddress.QuadPart = PrimaryAddress.QuadPart;
    Plane.hAllocation = Allocation->MiniportHandle;
    Plane.PlaneAttributes.SrcRect.right = (LONG)Width;
    Plane.PlaneAttributes.SrcRect.bottom = (LONG)Height;
    Plane.PlaneAttributes.DstRect = Plane.PlaneAttributes.SrcRect;
    Plane.PlaneAttributes.ClipRect = Plane.PlaneAttributes.SrcRect;
    Plane.PlaneAttributes.Rotation = D3DDDI_ROTATION_IDENTITY;

    RtlZeroMemory(&MpoArgs, sizeof(MpoArgs));
    MpoArgs.VidPnSourceId = VidPnSourceId;
    MpoArgs.PlaneCount = 1;
    MpoArgs.pPlanes = &Plane;
    MpoArgs.Flags.FlipImmediate = (FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE);
    MpoArgs.Flags.FlipOnNextVSync = !MpoArgs.Flags.FlipImmediate;

    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;
    _SEH2_TRY
    {
        Status = PfnSetMpo(Adapter->MiniportDeviceContext, &MpoArgs);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    DxgkReleaseKmdCall(Adapter);

    return Status;
}

/* The first frame of a source outside any present: the DDI the present path would use for it, at the source's own size */
NTSTATUS
DxgkPresentScanOutSourcePrimary(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    DXGKARG_SETVIDPNSOURCEADDRESS *SetSourceAddress;
    PDXGKRNL_PRESENT_QUEUE Queues;
    LARGE_INTEGER PrimaryAddress;
    ULONG64 PresentId = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Allocation != NULL);
    ASSERT(Width != 0);
    ASSERT(Height != 0);
    if (VidPnSourceId >= Adapter->NumberOfVideoPresentSources || !DxgkpHasPrimaryScanout(Adapter))
        return STATUS_NOT_SUPPORTED;
    Status = DxgkVidMmEnsureAllocationApertureMapped(Allocation);
    if (!NT_SUCCESS(Status))
        return Status;
    PrimaryAddress = DxgkVidMmGetAllocationPrimaryAddress(Allocation);
    Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    if (Queues != NULL && VidPnSourceId < Adapter->PresentQueueCount)
        PresentId = (ULONG64)InterlockedIncrement64(&Queues[VidPnSourceId].NextPresentId);
    Status = DxgkpProgramScanoutViaMpo(Adapter, Allocation, VidPnSourceId, PrimaryAddress, PresentId,
                                       D3DDDI_FLIPINTERVAL_IMMEDIATE, Width, Height);
    if (Status != STATUS_NOT_SUPPORTED)
        return Status;
    if (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) == NULL)
        return STATUS_NOT_SUPPORTED;

    SetSourceAddress = ExAllocatePoolZero(NonPagedPool, sizeof(*SetSourceAddress), TAG_DXGK_PRESENT);
    if (SetSourceAddress == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    SetSourceAddress->VidPnSourceId = VidPnSourceId;
    SetSourceAddress->hAllocation = Allocation->MiniportHandle;
    SetSourceAddress->PrimaryAddress = PrimaryAddress;
    SetSourceAddress->PrimarySegment = Allocation->SegmentId;
    SetSourceAddress->Flags.ModeChange = 1;
    if (!DxgkAcquireKmdCall(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
    }
    else
    {
        Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress)(Adapter->MiniportDeviceContext, SetSourceAddress);
        DxgkReleaseKmdCall(Adapter);
    }
    ExFreePoolWithTag(SetSourceAddress, TAG_DXGK_PRESENT);
    return Status;
}

typedef struct _DXGKP_MMIO_FLIP_CALL
{
    PDXGKRNL_ADAPTER Adapter;
    DXGKARG_SETVIDPNSOURCEADDRESS Args;
    LONG64 ArmSequence;
    NTSTATUS Status;
} DXGKP_MMIO_FLIP_CALL;

static BOOLEAN NTAPI
DxgkpSetMmioSourceAddress(
    _In_ PVOID Context);

static NTSTATUS
DxgkpApplyPendingScanoutModeChange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ LARGE_INTEGER PrimaryAddress)
{
    PDXGKARG_SETVIDPNSOURCEADDRESS ModeChange;
    PDXGKVMM_ALLOCATION SharedPrimary;
    LONG SourceBit;
    NTSTATUS Status;

    PAGED_CODE();

    if (VidPnSourceId >= 32)
        return STATUS_INVALID_PARAMETER;
    SourceBit = (LONG)(1UL << VidPnSourceId);
    if ((InterlockedCompareExchange(&Adapter->ScanoutModeChangePending, 0, 0) & SourceBit) == 0)
        return STATUS_INVALID_DEVICE_STATE;
    if (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) == NULL ||
        Adapter->SharedPrimaryAllocationHandle == NULL ||
        Adapter->SharedPrimaryVidPnSourceId != VidPnSourceId ||
        Adapter->SharedPrimaryWidth != Adapter->ScanoutModeChangeWidth[VidPnSourceId] ||
        Adapter->SharedPrimaryHeight != Adapter->ScanoutModeChangeHeight[VidPnSourceId] ||
        !NT_SUCCESS(DxgkVidMmReferenceAllocation(Adapter->SharedPrimaryAllocationHandle,
                                                 Adapter, NULL, &SharedPrimary)))
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    DxgkVidMmDereferenceAllocation(SharedPrimary);
    if (SharedPrimary != Allocation)
        return STATUS_INVALID_DEVICE_STATE;

    ModeChange = ExAllocatePoolWithTag(NonPagedPool, sizeof(*ModeChange), TAG_DXGK_PRESENT);
    if (ModeChange == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(ModeChange, sizeof(*ModeChange));
    ModeChange->VidPnSourceId = VidPnSourceId;
    ModeChange->hAllocation = Allocation->MiniportHandle;
    ModeChange->PrimarySegment = Allocation->SegmentId;
    ModeChange->PrimaryAddress = PrimaryAddress;
    ModeChange->Flags.ModeChange = 1;
    if (!DxgkAcquireKmdCall(Adapter))
    {
        ExFreePoolWithTag(ModeChange, TAG_DXGK_PRESENT);
        return STATUS_DELETE_PENDING;
    }
    Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress)(Adapter->MiniportDeviceContext, ModeChange);
    DxgkReleaseKmdCall(Adapter);
    ExFreePoolWithTag(ModeChange, TAG_DXGK_PRESENT);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpApplyPendingScanoutModeChange: source %u %lux%lu allocation %p segment %u address 0x%I64x mode change failed 0x%08lX\n",
                     VidPnSourceId, Adapter->SharedPrimaryWidth, Adapter->SharedPrimaryHeight, Allocation->MiniportHandle,
                     Allocation->SegmentId, PrimaryAddress.QuadPart, Status);
    }
    InterlockedAnd(&Adapter->ScanoutModeChangePending, ~SourceBit);
    return Status;
}

NTSTATUS
DxgkPresentApplyPendingModeChange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    PDXGKVMM_ALLOCATION Allocation;
    NTSTATUS Status;

    PAGED_CODE();

    if (VidPnSourceId < 32 &&
        (InterlockedCompareExchange(&Adapter->ScanoutModeChangePending, 0, 0) & (LONG)(1UL << VidPnSourceId)) == 0)
    {
        return STATUS_SUCCESS;
    }
    if (Adapter->SharedPrimaryAllocationHandle == NULL ||
        Adapter->SharedPrimaryVidPnSourceId != VidPnSourceId)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    Status = DxgkVidMmReferenceAllocation(Adapter->SharedPrimaryAllocationHandle, Adapter, NULL, &Allocation);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DxgkVidMmEnsureAllocationApertureMapped(Allocation);
    if (NT_SUCCESS(Status))
    {
        Status = DxgkpApplyPendingScanoutModeChange(Adapter,
                                                    VidPnSourceId,
                                                    Allocation,
                                                    DxgkVidMmGetAllocationPrimaryAddress(Allocation));
    }
    DxgkVidMmDereferenceAllocation(Allocation);
    return Status;
}

NTSTATUS
DxgkpGetSourceScanoutSize(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG64 CompositorGeneration,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    D3DKMT_CURRENTDISPLAYMODE Current;
    BOOLEAN DesktopSource;
    BOOLEAN SourceSizeKnown = FALSE;
    ULONG SourceWidth = 0;
    ULONG SourceHeight = 0;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(Width != NULL);
    ASSERT(Height != NULL);
    DesktopSource = VidPnSourceId == Adapter->SharedPrimaryVidPnSourceId;
    if (!DesktopSource && CompositorGeneration != 0)
    {
        SourceSizeKnown = DxgkVidPnGetCompositorOutputSize(Adapter, VidPnSourceId, &SourceWidth, &SourceHeight);
    }
    else if (!DesktopSource)
    {
        RtlZeroMemory(&Current, sizeof(Current));
        Current.VidPnSourceId = VidPnSourceId;
        SourceSizeKnown = NT_SUCCESS(DxgkVidPnQueryCurrentDisplayMode(Adapter, &Current));
        SourceWidth = Current.DisplayMode.Width;
        SourceHeight = Current.DisplayMode.Height;
        if (SourceSizeKnown && DisplayTurnSwapsSize(Current.DisplayMode.DisplayOrientation - D3DDDI_ROTATION_IDENTITY))
        {
            SourceWidth = Current.DisplayMode.Height;
            SourceHeight = Current.DisplayMode.Width;
        }
    }
    return DxgkPresentCoreScanoutSize(DesktopSource, CompositorGeneration != 0, Adapter->CommittedWidth, Adapter->CommittedHeight,
                                      SourceSizeKnown, SourceWidth, SourceHeight, Width, Height);
}

NTSTATUS
DxgkpProgramSharedPrimaryScanout(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ D3DKMT_HANDLE AllocationHandle,
    _In_ ULONG64 PresentId,
    _In_ D3DDDI_FLIPINTERVAL_TYPE FlipInterval,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ ULONG_PTR Window,
    _In_ ULONG64 CompositorGeneration,
    _In_ BOOLEAN RetiredFlip)
{
    PDXGKARG_SETVIDPNSOURCEADDRESS SetSourceAddress = NULL;
    LARGE_INTEGER PrimaryAddress;
    LONG TraceSeq;
    NTSTATUS Status;
    ULONG PlaneWidth;
    ULONG PlaneHeight;
    BOOLEAN KmdTransaction = FALSE;
    BOOLEAN Program;
    BOOLEAN ProgramSource;

    if (Adapter == NULL ||
        Allocation == NULL ||
        Adapter->MiniportContext == NULL ||
        Adapter->MiniportContext->IsDisplayOnlyDriver ||
        !DxgkpHasPrimaryScanout(Adapter))
    {
        return STATUS_NOT_SUPPORTED;
    }

    Status = DxgkVidPnAcquireScanoutLease(Adapter, Device, VidPnSourceId, Window, CompositorGeneration, NULL, &Program);
    if (!NT_SUCCESS(Status) || !Program)
        return Status;
    if (!DxgkBeginKmdTransaction(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    KmdTransaction = TRUE;

    Status = DxgkVidMmEnsureAllocationApertureMapped(Allocation);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpProgramSharedPrimaryScanout: aperture map failed "
                     "0x%08lX for hAllocation=0x%X\n",
                     Status,
                     AllocationHandle);
        goto Cleanup;
    }

    PrimaryAddress = DxgkVidMmGetAllocationPrimaryAddress(Allocation);

    if (RetiredFlip)
        DxgkpRecordProgrammedFlip(Adapter, VidPnSourceId, 0, 0, FALSE);
    (VOID)DxgkpApplyPendingScanoutModeChange(Adapter, VidPnSourceId, Allocation, PrimaryAddress);
    /* A mode commit holds the transaction, so the mode read here is the one the source is scanned out at */
    Status = DxgkpGetSourceScanoutSize(Adapter, VidPnSourceId, CompositorGeneration, &PlaneWidth, &PlaneHeight);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    /* MPO-capable miniports get the flip as a one-plane configuration. */
    Status = DxgkpProgramScanoutViaMpo(Adapter, Allocation, VidPnSourceId, PrimaryAddress, PresentId, FlipInterval,
                                       PlaneWidth, PlaneHeight);

    if (NT_SUCCESS(Status))
    {
        if (RetiredFlip)
            DxgkpRecordProgrammedFlip(Adapter, VidPnSourceId, PresentId, PrimaryAddress.QuadPart, TRUE);
        if (!DxgkpRetiredFlipStaysHidden(Adapter, VidPnSourceId, RetiredFlip) &&
            DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL)
        {
            DXGKARG_SETVIDPNSOURCEVISIBILITY MpoVisibility;

            RtlZeroMemory(&MpoVisibility, sizeof(MpoVisibility));
            MpoVisibility.VidPnSourceId = VidPnSourceId;
            MpoVisibility.Visible = TRUE;

            if (!DxgkAcquireKmdCall(Adapter))
            {
                Status = STATUS_DELETE_PENDING;
                goto Cleanup;
            }
            Status = DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility)(Adapter->MiniportDeviceContext, &MpoVisibility);
            DxgkReleaseKmdCall(Adapter);
            if (NT_SUCCESS(Status) && VidPnSourceId < 32)
                InterlockedAnd(&Adapter->DeferredVisibleSourceMask, ~(LONG)(1UL << VidPnSourceId));
        }
        goto Cleanup;
    }

    if (Status != STATUS_NOT_SUPPORTED || DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) == NULL)
        goto Cleanup;

    ProgramSource = !RetiredFlip ||
                    DxgkPresentCoreRetiredFlipProgramsSource((BOOLEAN)Adapter->FlipCaps.FlipOnVSyncMmIo,
                                                             (BOOLEAN)Adapter->FlipCaps.FlipImmediateMmIo,
                                                             Adapter->DriverCapsWddmVersion);
    if (!ProgramSource)
    {
        Status = STATUS_SUCCESS;
        goto MakeVisible;
    }

    SetSourceAddress = ExAllocatePoolWithTag(NonPagedPool, sizeof(*SetSourceAddress), TAG_DXGK_PRESENT);
    if (SetSourceAddress == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Cleanup;
    }

    RtlZeroMemory(SetSourceAddress, sizeof(*SetSourceAddress));
    SetSourceAddress->VidPnSourceId = VidPnSourceId;
    SetSourceAddress->hAllocation = Allocation->MiniportHandle;
    SetSourceAddress->PrimaryAddress = PrimaryAddress;
    SetSourceAddress->PrimarySegment = Allocation->SegmentId;
    /* GPU completion need not coincide with a vertical blank. Keep the
     * caller's synchronization request when arming the retired surface. */
    SetSourceAddress->Flags.FlipImmediate = (FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE &&
                                             (Adapter->FlipCaps.FlipImmediateMmIo ||
                                              !Adapter->FlipCaps.FlipOnVSyncMmIo));
    SetSourceAddress->Flags.FlipOnNextVSync = !SetSourceAddress->Flags.FlipImmediate;

    TraceSeq = InterlockedIncrement(&g_SharedPrimaryScanoutTraceCount);
    if (DxgkpShouldTraceOrdinal(TraceSeq))
    {
        DXGKRNL_TRACE("DxgkpProgramSharedPrimaryScanout: seq=%ld PresentId=%llu "
                      "VidPnSrc=%u alloc=0x%X miniport=%p seg=%u addr=0x%I64x\n",
                      TraceSeq,
                      PresentId,
                      VidPnSourceId,
                      AllocationHandle,
                      Allocation->MiniportHandle,
                      Allocation->SegmentId,
                      PrimaryAddress.QuadPart);
    }

    if (!DxgkAcquireKmdCall(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    DPT_SCOPE Trace = DptBegin(&g_DxgPresentTrace, DPT_BLIT);
    if (SetSourceAddress->Flags.FlipImmediate ? Adapter->FlipCaps.FlipImmediateMmIo
                                              : Adapter->FlipCaps.FlipOnVSyncMmIo)
    {
        DXGKP_MMIO_FLIP_CALL MmioCall;
        BOOLEAN Synchronized;

        RtlZeroMemory(&MmioCall, sizeof(MmioCall));
        MmioCall.Adapter = Adapter;
        MmioCall.Args = *SetSourceAddress;
        Status = DxgkSynchronizeScanoutExecution(Adapter, DxgkpSetMmioSourceAddress, &MmioCall, &Synchronized);
        if (NT_SUCCESS(Status))
            Status = MmioCall.Status;
    }
    else
    {
        Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress)(Adapter->MiniportDeviceContext, SetSourceAddress);
    }
    DptEnd(&g_DxgPresentTrace, Trace, NT_SUCCESS(Status), 0);
    DxgkReleaseKmdCall(Adapter);

MakeVisible:
    if (NT_SUCCESS(Status) && RetiredFlip)
        DxgkpRecordProgrammedFlip(Adapter, VidPnSourceId, PresentId, PrimaryAddress.QuadPart, FALSE);
    if (NT_SUCCESS(Status) && !DxgkpRetiredFlipStaysHidden(Adapter, VidPnSourceId, RetiredFlip) &&
        DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL)
    {
        DXGKARG_SETVIDPNSOURCEVISIBILITY Visibility;

        RtlZeroMemory(&Visibility, sizeof(Visibility));
        Visibility.VidPnSourceId = VidPnSourceId;
        Visibility.Visible = TRUE;

        if (!DxgkAcquireKmdCall(Adapter))
            Status = STATUS_DELETE_PENDING;
        else
        {
            Status = DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility)(Adapter->MiniportDeviceContext, &Visibility);
            DxgkReleaseKmdCall(Adapter);
            if (NT_SUCCESS(Status) && VidPnSourceId < 32)
                InterlockedAnd(&Adapter->DeferredVisibleSourceMask, ~(LONG)(1UL << VidPnSourceId));
        }
    }

Cleanup:
    if (SetSourceAddress != NULL)
        ExFreePoolWithTag(SetSourceAddress, TAG_DXGK_PRESENT);
    if (KmdTransaction)
        DxgkEndKmdTransaction(Adapter);
    DxgkVidPnReleaseScanoutLease();
    return Status;
}

static NTSTATUS
DxgkpLockPresentSource(
    _In_ PBYTE Source,
    _In_ SIZE_T Length,
    _Out_ PMDL *Mdl,
    _Out_ PBYTE *SystemVa)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL SourceMdl;
    PBYTE MappedVa;

    *Mdl = NULL;
    *SystemVa = Source;
    if ((ULONG_PTR)Source >= (ULONG_PTR)MmSystemRangeStart)
        return STATUS_SUCCESS;
    if (Length > MAXULONG)
        return STATUS_INVALID_BUFFER_SIZE;

    SourceMdl = IoAllocateMdl(Source, (ULONG)Length, FALSE, FALSE, NULL);
    if (SourceMdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        MmProbeAndLockPages(SourceMdl, KernelMode, IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(SourceMdl);
        return Status;
    }
    MappedVa = MmGetSystemAddressForMdlSafe(SourceMdl, NormalPagePriority | MdlMappingNoExecute);
    if (MappedVa == NULL)
    {
        MmUnlockPages(SourceMdl);
        IoFreeMdl(SourceMdl);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    *Mdl = SourceMdl;
    *SystemVa = MappedVa;
    return STATUS_SUCCESS;
}

static VOID
DxgkpUnlockPresentSource(
    _In_opt_ PMDL Mdl)
{
    if (Mdl == NULL)
        return;
    MmUnlockPages(Mdl);
    IoFreeMdl(Mdl);
}

NTSTATUS
DxgkpPresentDisplayOnlyToSharedPrimary(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const DXGKRNL_SHARED_SURFACE_SNAPSHOT *SharedSurface,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly,
    _In_ ULONG64 CompositorGeneration)
{
    PDXGKVMM_ALLOCATION Allocation;
    DXGKRNL_PRESENT_ENTRY Entry;
    PDXGKRNL_DEVICE_WORK PresentWork = NULL;
    D3DKMT_DESTROYDEVICE DestroyDevice;
    KAPC_STATE ApcState;
    BOOLEAN Attached;
    BOOLEAN DestroyCdd;
    PBYTE DestinationVa;
    PBYTE SourceVa;
    PMDL SourceMdl = NULL;
    ULONG Width;
    ULONG Height;
    ULONG SourcePitch;
    ULONG DestinationPitch;
    ULONG Index;
    NTSTATUS Status;

    if (Adapter == NULL ||
        SharedSurface == NULL ||
        PresentDisplayOnly == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Adapter->MiniportContext == NULL ||
        Adapter->MiniportContext->IsDisplayOnlyDriver ||
        !DxgkpHasPrimaryScanout(Adapter) ||
        SharedSurface->PrimaryAllocation == NULL ||
        SharedSurface->PrimaryHandle == NULL ||
        SharedSurface->ShadowAllocation == NULL ||
        DXGK_CB_FULL(Adapter, DxgkDdiPresent) == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (PresentDisplayOnly->pSource == NULL ||
        PresentDisplayOnly->BytesPerPixel != sizeof(ULONG) ||
        PresentDisplayOnly->Pitch <= 0 ||
        PresentDisplayOnly->Flags.Value != 0 ||
        PresentDisplayOnly->NumMoves != 0 ||
        PresentDisplayOnly->NumDirtyRects == 0 ||
        PresentDisplayOnly->pDirtyRect == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    /* GPU composition owns publication of the desktop. GDI has already
     * updated its CPU drawing surface; presenting that background over the
     * compositor's output would erase the composed windows. */
    if (CompositorGeneration == 0)
    {
        if (DxgkVidPnGetCompositorGeneration(Adapter, SharedSurface->VidPnSourceId) != 0)
            return STATUS_SUCCESS;
    }
    else if (DxgkVidPnGetCompositorGeneration(Adapter, SharedSurface->VidPnSourceId) != CompositorGeneration)
    {
        return STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE;
    }

    Width = SharedSurface->CommittedWidth;
    Height = SharedSurface->CommittedHeight;
    Allocation = SharedSurface->ShadowAllocation;
    SourcePitch = (ULONG)PresentDisplayOnly->Pitch;
    if (Width == 0 || Height == 0 ||
        SharedSurface->PrimaryWidth < Width ||
        SharedSurface->PrimaryHeight < Height ||
        SharedSurface->ShadowWidth < Width ||
        SharedSurface->ShadowHeight < Height ||
        Width > MAXULONG / sizeof(ULONG) ||
        SourcePitch < Width * sizeof(ULONG) ||
        SharedSurface->ShadowFbSize <
            ((SIZE_T)(Height - 1) * SourcePitch) +
            ((SIZE_T)Width * sizeof(ULONG)))
    {
        return STATUS_INVALID_BUFFER_SIZE;
    }

    Status = DxgkpLockPresentSource((PBYTE)PresentDisplayOnly->pSource,
                                    ((SIZE_T)(Height - 1) * SourcePitch) +
                                        ((SIZE_T)Width * sizeof(ULONG)),
                                    &SourceMdl,
                                    &SourceVa);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!DxgkpAcquirePresentQueues(Adapter))
    {
        DxgkpUnlockPresentSource(SourceMdl);
        return STATUS_DELETE_PENDING;
    }
    KeWaitForSingleObject(&Adapter->CddPresentMutex, Executive, KernelMode, FALSE, NULL);
    RtlZeroMemory(&Entry, sizeof(Entry));
    DestroyCdd = FALSE;

    Attached = PsGetCurrentProcess() != PsInitialSystemProcess;
    if (Attached)
        KeStackAttachProcess((PKPROCESS)PsInitialSystemProcess, &ApcState);

    /* A compositor claim takes CddPresentMutex too, draining the previous
     * background copy before it gains desktop publication ownership. */
    if (CompositorGeneration == 0)
    {
        if (DxgkVidPnGetCompositorGeneration(Adapter, SharedSurface->VidPnSourceId) != 0)
        {
            Status = STATUS_SUCCESS;
            goto CleanupCdd;
        }
    }
    else if (DxgkVidPnGetCompositorGeneration(Adapter, SharedSurface->VidPnSourceId) != CompositorGeneration)
    {
        Status = STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE;
        goto CleanupCdd;
    }

    Status = DxgkpReferenceCddContext(Adapter, &Entry);
    if (NT_SUCCESS(Status) &&
        InterlockedCompareExchange(&Entry.Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE &&
        InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) == 0)
    {
        (VOID)DxgkpDestroyCddPresentBindings(Adapter, Entry.Device);
        DxgkDereferenceContext(Entry.Context);
        Entry.Context = NULL;
        Entry.Device = NULL;
        DestroyDevice.hDevice = Adapter->CddDeviceHandle;
        Adapter->CddContextHandle = 0;
        Adapter->CddDeviceHandle = 0;
        DxgkDestroyDevice(&DestroyDevice);
        Status = DxgkpReferenceCddContext(Adapter, &Entry);
    }
    if (!NT_SUCCESS(Status))
        goto CleanupCdd;
    Status = DxgkDeviceWaitForIdle(Entry.Device);
    if (!NT_SUCCESS(Status))
        goto CleanupCdd;

    /* Native CDD allocations belong to its persistent device, so Present
     * reuses their miniport opens until the mode/allocation generation
     * changes.  Our shared primary and shadow are adapter allocations; give
     * the CDD device the same persistent binding lifetime instead of opening,
     * GPUVA-invalidating, and closing both allocations after every frame. */
    Status = DxgkpEnsureCddPresentBindings(
                 Adapter,
                 Entry.Device,
                 SharedSurface);
    if (!NT_SUCCESS(Status))
        goto CleanupCdd;
    Status = DxgkVidMmReferenceOpenBinding(
                 (HANDLE)(ULONG_PTR)Adapter->CddShadowBindingHandle,
                 Adapter,
                 Entry.Device,
                 &Entry.SourceOpenBindingHandle,
                 &Entry.SourceOpenBindingReference);
    if (!NT_SUCCESS(Status))
        goto CleanupCdd;
    Status = DxgkVidMmReferenceOpenBinding(
                 (HANDLE)(ULONG_PTR)Adapter->CddPrimaryBindingHandle,
                 Adapter,
                 Entry.Device,
                 &Entry.DestinationOpenBindingHandle,
                 &Entry.DestinationOpenBindingReference);
    if (!NT_SUCCESS(Status))
        goto CleanupCdd;

    /* CPU writes belong in the linear shadow, never the swizzled primary. */
    Status = DxgkVidMmMapAllocationCpu(Allocation, (PVOID *)&DestinationVa);
    if (!NT_SUCCESS(Status))
        goto CleanupCdd;

    DestinationPitch = DxgkpSurfaceCopyPitch(
                           Allocation,
                           SharedSurface->ShadowWidth,
                           SharedSurface->ShadowHeight,
                           SharedSurface->ShadowPitch);
    if (DestinationPitch < Width * sizeof(ULONG) ||
        Allocation->Size <
            ((SIZE_T)(Height - 1) * DestinationPitch) +
            ((SIZE_T)Width * sizeof(ULONG)))
    {
        Status = STATUS_INVALID_BUFFER_SIZE;
        goto CleanupCdd;
    }

    for (Index = 0;
         (SourceVa != DestinationVa || SourcePitch != DestinationPitch) &&
         Index < PresentDisplayOnly->NumDirtyRects;
         ++Index)
    {
        RECT Rect = PresentDisplayOnly->pDirtyRect[Index];
        SIZE_T RowBytes;
        ULONG Row;

        if (Rect.left < 0)
            Rect.left = 0;
        if (Rect.top < 0)
            Rect.top = 0;
        if (Rect.right > (LONG)Width)
            Rect.right = (LONG)Width;
        if (Rect.bottom > (LONG)Height)
            Rect.bottom = (LONG)Height;
        if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
            continue;

        RowBytes = (SIZE_T)(Rect.right - Rect.left) * sizeof(ULONG);
        for (Row = (ULONG)Rect.top;
             Row < (ULONG)Rect.bottom;
             ++Row)
        {
            RtlCopyMemory(
                DestinationVa +
                    ((SIZE_T)Row * DestinationPitch) +
                    ((SIZE_T)Rect.left * sizeof(ULONG)),
                SourceVa +
                    ((SIZE_T)Row * SourcePitch) +
                    ((SIZE_T)Rect.left * sizeof(ULONG)),
                RowBytes);
        }
    }

    KeMemoryBarrier();
    Entry.Type = DxgkPresentTypeBlt;
    Entry.hSource = (D3DKMT_HANDLE)(ULONG_PTR)SharedSurface->ShadowHandle;
    Entry.hDestination = (D3DKMT_HANDLE)(ULONG_PTR)SharedSurface->PrimaryHandle;
    Entry.SourceAllocation = SharedSurface->ShadowAllocation;
    Entry.DestinationAllocation = SharedSurface->PrimaryAllocation;
    Entry.SourceIsSharedShadow = TRUE;
    Entry.DestinationIsSharedPrimary = TRUE;
    Entry.CddPresent = TRUE;
    Entry.SharedSurface = *SharedSurface;
    Entry.VidPnSourceId = SharedSurface->VidPnSourceId;
    Entry.SrcRect.right = Width;
    Entry.SrcRect.bottom = Height;
    Entry.DstRect = Entry.SrcRect;
    Entry.DstSubRects = (RECT *)PresentDisplayOnly->pDirtyRect;
    Entry.DstSubRectCount = PresentDisplayOnly->NumDirtyRects;
    Status = DxgkDeviceWorkCreate(Entry.Device, FALSE, &Entry.DeviceWork);
    if (NT_SUCCESS(Status))
        Status = DxgkDeviceWorkActivate(Entry.DeviceWork);
    if (NT_SUCCESS(Status))
    {
        PresentWork = Entry.DeviceWork;
        DxgkDeviceWorkReference(PresentWork);
        Status = DxgkpExecuteFullPresent(Adapter, &Entry, NULL);
        /* A synchronous present retains ownership in Entry. An asynchronous
         * present transfers it to the scheduler and publishes its result
         * after scanout, while this observer keeps the result alive. */
        DxgkDeviceCompletePresent(Entry.Device, Entry.DeviceWork, Status);
    }
    if (NT_SUCCESS(Status))
        Status = DxgkDeviceWaitForIdle(Entry.Device);
    if (NT_SUCCESS(Status))
    {
        Status = DxgkDeviceWorkGetStatus(PresentWork);
        if (Status == STATUS_PENDING)
            Status = STATUS_DEVICE_NOT_READY;
    }


CleanupCdd:
    DxgkDeviceWorkDestroy(Entry.DeviceWork);
    DxgkDeviceWorkDereference(PresentWork);
    if (Entry.DestinationOpenBindingReference != NULL)
        DxgkVidMmDereferenceLogicalAllocation(
            Entry.DestinationOpenBindingReference);
    if (Entry.SourceOpenBindingReference != NULL)
        DxgkVidMmDereferenceLogicalAllocation(Entry.SourceOpenBindingReference);
    /* Reset terminalizes client devices. Recreate CDD on the next update,
     * but do not enter device teardown while the reset is still active. */
    if (Status == STATUS_DEVICE_REMOVED &&
        InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) == 0 &&
        Entry.Device != NULL)
    {
        (VOID)DxgkpDestroyCddPresentBindings(Adapter, Entry.Device);
        DestroyCdd = TRUE;
    }
    if (Entry.Context != NULL)
        DxgkDereferenceContext(Entry.Context);
    if (DestroyCdd)
    {
        DestroyDevice.hDevice = Adapter->CddDeviceHandle;
        Adapter->CddContextHandle = 0;
        Adapter->CddDeviceHandle = 0;
        DxgkDestroyDevice(&DestroyDevice);
    }
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
    KeReleaseMutex(&Adapter->CddPresentMutex, FALSE);
    DxgkpReleasePresentQueues(Adapter);
    DxgkpUnlockPresentSource(SourceMdl);
    return Status;
}

static NTSTATUS
DxgkpWaitForCddCaptureIdle(_In_ PDXGKRNL_DEVICE Device)
{
    DXGK_DEVICE_WORK_SNAPSHOT Snapshot;
    LARGE_INTEGER Deadline;
    NTSTATUS Status;

    Status = DxgkDeviceWorkCoreCaptureSnapshot(&Device->WorkLedger, &Snapshot);
    if (!NT_SUCCESS(Status))
        return Status;
    KeQuerySystemTime(&Deadline);
    Deadline.QuadPart += 2000LL * 10000;
    Status = DxgkDeviceWorkCoreWaitForSnapshotUntil(&Device->WorkLedger,
                                                 &Snapshot, &Deadline);
    return Status == STATUS_TIMEOUT ? STATUS_IO_TIMEOUT : Status;
}

static NTSTATUS
DxgkpWaitForCaptureWork(_Inout_ PDXGKRNL_DEVICE_WORK Work)
{
    LARGE_INTEGER Deadline;
    NTSTATUS Status;

    KeQuerySystemTime(&Deadline);
    Deadline.QuadPart += 2000LL * 10000;
    Status = DxgkDeviceWorkWaitUntil(Work, &Deadline);
    return Status == STATUS_TIMEOUT ? STATUS_IO_TIMEOUT : Status;
}

static VOID
DxgkpReleaseScanoutOwner(
    _Inout_ PDXGKRNL_SCANOUT_OWNER Owner)
{
    if (Owner->Process != NULL)
        ObDereferenceObject(Owner->Process);
    Owner->Process = NULL;
    Owner->ContextHandle = 0;
}

static VOID
DxgkpAssignScanoutOwner(
    _Inout_ PDXGKRNL_SCANOUT_OWNER Owner,
    _In_opt_ PDXGKRNL_CONTEXT Context)
{
    DxgkpReleaseScanoutOwner(Owner);
    if (Context == NULL || Context->Device == NULL || Context->Device->OwnerProcess == NULL)
        return;
    ObReferenceObject(Context->Device->OwnerProcess);
    Owner->Process = Context->Device->OwnerProcess;
    Owner->ContextHandle = Context->Handle;
}

/* Copies Entry's source into the capture staging allocation on the CDD
 * device and waits until the copy has retired. */
static NTSTATUS
DxgkpCaptureBlit(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    PDXGKRNL_DEVICE_WORK PresentWork = NULL;
    NTSTATUS Status;

    Status = DxgkVidMmWaitForTrackedSubmissions(Entry->SourceAllocation, FALSE);
    if (NT_SUCCESS(Status))
        Status = DxgkDeviceWorkCreate(Entry->Device, FALSE, &Entry->DeviceWork);
    if (NT_SUCCESS(Status))
        Status = DxgkDeviceWorkActivate(Entry->DeviceWork);
    if (NT_SUCCESS(Status))
    {
        PresentWork = Entry->DeviceWork;
        DxgkDeviceWorkReference(PresentWork);
        Status = DxgkpExecuteFullPresent(Adapter, Entry, NULL);
        if (Entry->CddPresent)
            DxgkDeviceCompletePresent(Entry->Device, Entry->DeviceWork, Status);
        else
            DxgkDeviceWorkCompleteWithStatus(Entry->DeviceWork, Status);
    }
    if (NT_SUCCESS(Status))
        Status = Entry->CddPresent ? DxgkpWaitForCddCaptureIdle(Entry->Device) : DxgkpWaitForCaptureWork(PresentWork);
    if (NT_SUCCESS(Status))
    {
        Status = DxgkDeviceWorkGetStatus(PresentWork);
        if (Status == STATUS_PENDING)
            Status = STATUS_DEVICE_NOT_READY;
    }
    DxgkDeviceWorkDestroy(Entry->DeviceWork);
    Entry->DeviceWork = NULL;
    DxgkDeviceWorkDereference(PresentWork);
    return Status;
}

/* A pixel value no copy of the region is expected to leave behind: alpha 0 under an opaque desktop. */
#define DXGKP_CAPTURE_SENTINEL 0x00A5C35AUL

static NTSTATUS
DxgkpCaptureWriteSentinel(
    _In_ PDXGKVMM_ALLOCATION Staging,
    _In_ ULONG Offset)
{
    PVOID CpuAddress;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Offset + sizeof(ULONG) <= Staging->Size);

    Status = DxgkVidMmMapAllocationCpu(Staging, &CpuAddress);
    if (!NT_SUCCESS(Status))
        return Status;
    WriteULongNoFence((volatile ULONG *)((PUCHAR)CpuAddress + Offset), DXGKP_CAPTURE_SENTINEL);
    return DxgkVidMmInvalidateReferencedAllocationCache(Staging, Offset, sizeof(ULONG));
}

static BOOLEAN
DxgkpCaptureSentinelSurvived(
    _In_ PDXGKVMM_ALLOCATION Staging,
    _In_ ULONG Offset)
{
    PVOID CpuAddress;

    PAGED_CODE();
    ASSERT(Offset + sizeof(ULONG) <= Staging->Size);

    if (!NT_SUCCESS(DxgkVidMmInvalidateReferencedAllocationCache(Staging, Offset, sizeof(ULONG))) ||
        !NT_SUCCESS(DxgkVidMmMapAllocationCpu(Staging, &CpuAddress)))
        return FALSE;
    return ReadULongNoFence((volatile ULONG *)((PUCHAR)CpuAddress + Offset)) == DXGKP_CAPTURE_SENTINEL;
}

static NTSTATUS
DxgkpCaptureScanoutBlit(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    DXGKRNL_PRESENT_ENTRY OwnerEntry;
    PDXGKRNL_ADAPTER OwnerAdapter;
    PDXGKRNL_DEVICE OwnerDevice;
    PDXGKRNL_CONTEXT OwnerContext;
    KAPC_STATE ApcState;
    NTSTATUS Status;

    if (Queue->MmioCurrentOwner.Process == NULL ||
        !NT_SUCCESS(DxgkReferenceContextByHandle(Queue->MmioCurrentOwner.ContextHandle,
                                                 Queue->MmioCurrentOwner.Process,
                                                 &OwnerAdapter, &OwnerDevice, &OwnerContext)))
    {
        return DxgkpCaptureBlit(Adapter, Entry);
    }
    if (OwnerAdapter != Adapter || !OwnerContext->VirtualAddressing)
    {
        DxgkDereferenceContext(OwnerContext);
        return DxgkpCaptureBlit(Adapter, Entry);
    }

    OwnerEntry = *Entry;
    OwnerEntry.Device = OwnerDevice;
    OwnerEntry.Context = OwnerContext;
    OwnerEntry.CddPresent = FALSE;
    OwnerEntry.DeviceWork = NULL;
    OwnerEntry.DestinationOpenBindingHandle = NULL;
    OwnerEntry.DestinationOpenBindingReference = NULL;
    KeStackAttachProcess((PKPROCESS)Queue->MmioCurrentOwner.Process, &ApcState);
    Status = DxgkpCaptureBlit(Adapter, &OwnerEntry);
    KeUnstackDetachProcess(&ApcState);
    DxgkDereferenceContext(OwnerContext);
    return Status;
}

NTSTATUS
DxgkpCaptureDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGK_DESKTOP_CAPTURE Capture)
{
    DXGKRNL_SHARED_SURFACE_SNAPSHOT SharedSurface;
    DXGKRNL_PRESENT_ENTRY Entry;
    PDXGKRNL_CDD_CAPTURE Cached;
    PDXGKRNL_PRESENT_QUEUE Queue = NULL;
    PDXGKVMM_ALLOCATION Staging = NULL;
    D3DKMT_DESTROYDEVICE DestroyDevice;
    KAPC_STATE ApcState;
    BOOLEAN Attached = FALSE, CddLocked = FALSE, MmioLocked = FALSE;
    BOOLEAN Pinned = FALSE, DestroyCdd = FALSE, MmioScanoutBlit = FALSE;
    PVOID CpuAddress;
    ULONG Row;
    ULONGLONG RequiredBytes, RegionOffset, RegionBytes, Generation;
    ULONG SentinelOffset;
    BOOLEAN CopyMissing = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    C_ASSERT(sizeof(DXGK_DESKTOP_CAPTURE) == 48);
    if (Adapter == NULL || Capture == NULL ||
        Capture->StructSize != sizeof(*Capture) || Capture->Flags != 0 ||
        Capture->Width == 0 || Capture->Height == 0 ||
        Capture->Width > MAXLONG / sizeof(ULONG) || Capture->Height > MAXLONG ||
        Capture->Pitch < Capture->Width * sizeof(ULONG) ||
        Capture->Destination < (ULONG_PTR)MmSystemRangeStart ||
        Capture->Destination > MAXULONG_PTR ||
        Capture->Region.left < 0 || Capture->Region.top < 0 ||
        Capture->Region.left >= Capture->Region.right ||
        Capture->Region.top >= Capture->Region.bottom ||
        (ULONG)Capture->Region.right > Capture->Width ||
        (ULONG)Capture->Region.bottom > Capture->Height)
        return STATUS_INVALID_PARAMETER;
    RequiredBytes = (ULONGLONG)(Capture->Height - 1) * Capture->Pitch +
                    (ULONGLONG)Capture->Width * sizeof(ULONG);
    if (RequiredBytes > Capture->BufferSize ||
        Capture->Destination > MAXULONG_PTR - (RequiredBytes - 1))
        return STATUS_INVALID_BUFFER_SIZE;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DELETE_PENDING;
    RtlZeroMemory(&Entry, sizeof(Entry));
    RtlZeroMemory(&SharedSurface, sizeof(SharedSurface));
    Status = STATUS_SUCCESS;
    if (Adapter->MiniportContext == NULL)
        goto Cleanup;
    Status = DxgkpAcquireSharedSurfaceSnapshot(Adapter, &SharedSurface);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Generation = DxgkVidPnGetCompositorGeneration(Adapter, SharedSurface.VidPnSourceId);
    if (Generation == 0)
        goto Cleanup;
    if (SharedSurface.HeadlessDesktop)
    {
        ASSERT(!SharedSurface.VidPnCommitted);
        Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
        goto Cleanup;
    }
    if (Adapter->MiniportContext->IsDisplayOnlyDriver)
    {
        /* A display-only miniport has no engine to copy the presented frame back. */
        Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
        goto Cleanup;
    }
    if (SharedSurface.Orientation != 0)
    {
        /* The scanned-out frame is turned; the compositor has it the way the desktop is. */
        Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
        goto Cleanup;
    }
    if (SharedSurface.PrimaryAllocation == NULL ||
        SharedSurface.PrimaryWidth < Capture->Width ||
        SharedSurface.PrimaryHeight < Capture->Height ||
        SharedSurface.CommittedWidth != Capture->Width ||
        SharedSurface.CommittedHeight != Capture->Height ||
        Adapter->PresentQueues == NULL ||
        SharedSurface.VidPnSourceId >= Adapter->PresentQueueCount)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
        goto Cleanup;
    }

    KeWaitForSingleObject(&Adapter->CddPresentMutex, Executive, KernelMode, FALSE, NULL);
    CddLocked = TRUE;
    Attached = PsGetCurrentProcess() != PsInitialSystemProcess;
    if (Attached)
        KeStackAttachProcess((PKPROCESS)PsInitialSystemProcess, &ApcState);
    Status = DxgkpReferenceCddContext(Adapter, &Entry);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = DxgkpWaitForCddCaptureIdle(Entry.Device);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = DxgkpEnsureCddPresentBindings(Adapter, Entry.Device, &SharedSurface);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    if (Adapter->CddCaptureUnsupported)
    {
        Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
        Status = STATUS_SUCCESS;
        goto Cleanup;
    }

    /* The GPU primary may be tiled and non-CPU-visible. Ask the KMD for a
     * linear staging allocation and reuse it for this mode generation. The
     * GDI drawing shadow is never overwritten by composed screen reads. */
    Cached = Adapter->CddCapture;
    if (Cached == NULL)
    {
        Cached = ExAllocatePoolWithTag(PagedPool, sizeof(*Cached), TAG_DXGK_PRESENT);
        if (Cached == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Cleanup;
        }
        RtlZeroMemory(Cached, sizeof(*Cached));
        Cached->Surface.StructSize = sizeof(Cached->Surface);
        Cached->Surface.Width = Capture->Width;
        Cached->Surface.Height = Capture->Height;
        Cached->Surface.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
        Status = DxgkCreateCaptureSurface(Adapter, Entry.Device, &Cached->Surface);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Cached, TAG_DXGK_PRESENT);
            /* No blit to read through, and a blob's CPU view need not hold what the host renders: only the compositor can say. */
            Adapter->CddCaptureUnsupported = TRUE;
            Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
            Status = STATUS_SUCCESS;
            goto Cleanup;
        }
        Adapter->CddCapture = Cached;
    }
    Status = DxgkVidMmReferenceAllocation(
                 (HANDLE)(ULONG_PTR)Cached->Surface.AllocationHandle,
                 Adapter, Entry.Device, &Staging);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (Cached->BindingHandle == 0)
    {
        Status = DxgkpCreateCddPresentBinding(Entry.Device, Staging, FALSE,
                                            &Cached->BindingHandle);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }
    Status = DxgkVidMmReferenceOpenBinding(
                 (HANDLE)(ULONG_PTR)Adapter->CddPrimaryBindingHandle,
                 Adapter, Entry.Device, &Entry.SourceOpenBindingHandle,
                 &Entry.SourceOpenBindingReference);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = DxgkVidMmReferenceOpenBinding(
                 (HANDLE)(ULONG_PTR)Cached->BindingHandle,
                 Adapter, Entry.Device, &Entry.DestinationOpenBindingHandle,
                 &Entry.DestinationOpenBindingReference);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (!Staging->Resident)
    {
        Status = DxgkVidMmMakeResident(Staging, Adapter);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }
    Status = DxgkVidMmAcquireSubmissionResidencyPinEx(Staging, Adapter, NULL, FALSE);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Pinned = TRUE;

    /* Serialize against admission of another desktop blit until this copy
     * retires. Retirement itself never takes ExecutionMutex. CddPresentMutex
     * also excludes CPU/GDI presents on the same persistent device. Holding
     * MmioPresentMutex keeps the scanned planes from changing mid-copy. */
    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[SharedSurface.VidPnSourceId];
    KeWaitForSingleObject(&Queue->ExecutionMutex, Executive, KernelMode, FALSE, NULL);
    KeWaitForSingleObject(&Queue->MmioPresentMutex, Executive, KernelMode, FALSE, NULL);
    MmioLocked = TRUE;
    Entry.Type = DxgkPresentTypeBlt;
    Entry.hDestination = (D3DKMT_HANDLE)Cached->Surface.AllocationHandle;
    Entry.DestinationAllocation = Staging;
    Entry.CddPresent = TRUE;
    Entry.SourceGpuOnly = TRUE;
    Entry.SharedSurface = SharedSurface;
    Entry.VidPnSourceId = SharedSurface.VidPnSourceId;
    Entry.SrcRect.left = Capture->Region.left;
    Entry.SrcRect.top = Capture->Region.top;
    Entry.SrcRect.right = Capture->Region.right;
    Entry.SrcRect.bottom = Capture->Region.bottom;
    Entry.DstRect = Entry.SrcRect;
    if (Queue->MmioCurrentAllocation != NULL && Queue->MmioCurrentHandle != 0)
    {
        /* A flip-model compositor scans out its own buffer with overlay
         * planes above it; the shared primary is not what is displayed. */
        PDXGKVMM_ALLOCATION PrimaryBinding = Entry.SourceOpenBindingReference;
        HANDLE PrimaryBindingHandle = Entry.SourceOpenBindingHandle;
        ULONG Overlay;

        MmioScanoutBlit = TRUE;
        Entry.SourceOpenBindingReference = NULL;
        Entry.SourceOpenBindingHandle = NULL;
        Entry.hSource = Queue->MmioCurrentHandle;
        Entry.SourceAllocation = Queue->MmioCurrentAllocation;
        SentinelOffset = (ULONG)Capture->Region.top * Cached->Surface.Pitch +
                         (ULONG)Capture->Region.left * sizeof(ULONG);
        Status = DxgkpCaptureWriteSentinel(Staging, SentinelOffset);
        if (NT_SUCCESS(Status))
            Status = DxgkpCaptureScanoutBlit(Adapter, Queue, &Entry);
        CopyMissing = NT_SUCCESS(Status) && DxgkpCaptureSentinelSurvived(Staging, SentinelOffset);
        for (Overlay = 0; NT_SUCCESS(Status) && !CopyMissing && Overlay < RXGK_PRESENT_MAX_OVERLAYS; ++Overlay)
        {
            const DXGKRNL_PRESENT_OVERLAY *Plane = &Queue->MmioCurrentOverlays[Overlay];
            RECT Visible;

            if (Plane->Allocation == NULL)
                continue;
            Visible.left = max(Plane->DstRect.left, Capture->Region.left);
            Visible.top = max(Plane->DstRect.top, Capture->Region.top);
            Visible.right = min(Plane->DstRect.right, Capture->Region.right);
            Visible.bottom = min(Plane->DstRect.bottom, Capture->Region.bottom);
            if (Visible.left >= Visible.right || Visible.top >= Visible.bottom)
                continue;
            Entry.hSource = Plane->hAllocation;
            Entry.SourceAllocation = Plane->Allocation;
            Entry.SrcRect = Plane->SrcRect;
            Entry.DstRect = Plane->DstRect;
            if (Plane->SrcRect.right - Plane->SrcRect.left == Plane->DstRect.right - Plane->DstRect.left &&
                Plane->SrcRect.bottom - Plane->SrcRect.top == Plane->DstRect.bottom - Plane->DstRect.top)
            {
                /* An unscaled plane copies only the part that is read. */
                Entry.SrcRect.left += Visible.left - Plane->DstRect.left;
                Entry.SrcRect.top += Visible.top - Plane->DstRect.top;
                Entry.SrcRect.right -= Plane->DstRect.right - Visible.right;
                Entry.SrcRect.bottom -= Plane->DstRect.bottom - Visible.bottom;
                Entry.DstRect = Visible;
            }
            Status = DxgkpCaptureScanoutBlit(Adapter, Queue, &Entry);
        }
        Entry.SourceAllocation = NULL;
        Entry.SourceOpenBindingReference = PrimaryBinding;
        Entry.SourceOpenBindingHandle = PrimaryBindingHandle;
        if (Status == STATUS_INVALID_PARAMETER || CopyMissing)
        {
            /* FIXME: some miniports refuse, or complete without performing, a copy of the compositor's flip buffer into the capture surface; the compositor serves screen reads instead */
            DXGKRNL_WARN("DxgkpCaptureDesktop: the miniport %s the scanout copy; screen reads go to the compositor\n",
                         CopyMissing ? "skipped" : "refused");
            Adapter->CddCaptureUnsupported = TRUE;
            Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
            Status = STATUS_SUCCESS;
        }
    }
    else if (ReadAcquire(&Queue->DmaFlipActive))
    {
        Adapter->CddCaptureUnsupported = TRUE;
        Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
        Status = STATUS_SUCCESS;
    }
    else
    {
        Entry.hSource = (D3DKMT_HANDLE)(ULONG_PTR)SharedSurface.PrimaryHandle;
        Entry.SourceAllocation = SharedSurface.PrimaryAllocation;
        Entry.SourceIsSharedPrimary = TRUE;
        Status = DxgkpCaptureBlit(Adapter, &Entry);
    }
    if (!NT_SUCCESS(Status) || (Capture->Flags & DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR))
        goto Cleanup;
    RequiredBytes = (ULONGLONG)(Capture->Height - 1) * Cached->Surface.Pitch +
                    (ULONGLONG)Capture->Width * sizeof(ULONG);
    if (Cached->Surface.Pitch < Capture->Width * sizeof(ULONG) ||
        RequiredBytes > Staging->Size)
    {
        Status = STATUS_INVALID_BUFFER_SIZE;
        goto Cleanup;
    }
    RegionOffset = (ULONGLONG)Capture->Region.top * Cached->Surface.Pitch +
                   (ULONGLONG)Capture->Region.left * sizeof(ULONG);
    RegionBytes = (ULONGLONG)(Capture->Region.bottom - Capture->Region.top - 1) *
                      Cached->Surface.Pitch +
                  (ULONGLONG)(Capture->Region.right - Capture->Region.left) * sizeof(ULONG);
    Status = DxgkVidMmInvalidateReferencedAllocationCache(Staging, RegionOffset, RegionBytes);
    if (NT_SUCCESS(Status))
        Status = DxgkVidMmMapAllocationCpu(Staging, &CpuAddress);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    if (Generation != DxgkVidPnGetCompositorGeneration(Adapter, SharedSurface.VidPnSourceId))
    {
        Status = STATUS_RETRY;
        goto Cleanup;
    }
    if (MmioScanoutBlit)
    {
        BOOLEAN AnyPopulated = FALSE;

        for (Row = (ULONG)Capture->Region.top; !AnyPopulated && Row < (ULONG)Capture->Region.bottom; ++Row)
        {
            const ULONG *Pixels = (const ULONG *)((const UCHAR *)CpuAddress +
                                                  (SIZE_T)Row * Cached->Surface.Pitch +
                                                  (SIZE_T)Capture->Region.left * sizeof(ULONG));
            ULONG Width = (ULONG)(Capture->Region.right - Capture->Region.left);
            ULONG Col;

            for (Col = 0; Col < Width; ++Col)
            {
                if (Pixels[Col] != 0)
                {
                    AnyPopulated = TRUE;
                    break;
                }
            }
        }
        if (!AnyPopulated)
        {
            Adapter->CddCaptureUnsupported = TRUE;
            Capture->Flags = DXGK_DESKTOP_CAPTURE_NEEDS_COMPOSITOR;
            Status = STATUS_SUCCESS;
            goto Cleanup;
        }
    }
    for (Row = (ULONG)Capture->Region.top; Row < (ULONG)Capture->Region.bottom; ++Row)
    {
        SIZE_T Column = (SIZE_T)Capture->Region.left * sizeof(ULONG);

        RtlCopyMemory((PUCHAR)(ULONG_PTR)Capture->Destination + (SIZE_T)Row * Capture->Pitch + Column,
                      (PUCHAR)CpuAddress + (SIZE_T)Row * Cached->Surface.Pitch + Column,
                      (SIZE_T)(Capture->Region.right - Capture->Region.left) * sizeof(ULONG));
    }
    Capture->Flags = DXGK_DESKTOP_CAPTURE_HAS_IMAGE;

Cleanup:
    if (MmioLocked)
    {
        KeReleaseMutex(&Queue->MmioPresentMutex, FALSE);
        DxgkpDeliverMpoPostPresent(Adapter, Queue);
    }
    if (Queue != NULL)
        KeReleaseMutex(&Queue->ExecutionMutex, FALSE);
    if (Entry.DestinationOpenBindingReference != NULL)
        DxgkVidMmDereferenceLogicalAllocation(Entry.DestinationOpenBindingReference);
    if (Entry.SourceOpenBindingReference != NULL)
        DxgkVidMmDereferenceLogicalAllocation(Entry.SourceOpenBindingReference);
    if (Pinned)
        DxgkVidMmReleaseSubmissionResidencyPin(Staging);
    if (Staging != NULL)
        DxgkVidMmDereferenceAllocation(Staging);
    if (Status == STATUS_DEVICE_REMOVED && Entry.Device != NULL &&
        InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) == 0)
    {
        (VOID)DxgkpDestroyCddPresentBindings(Adapter, Entry.Device);
        DestroyCdd = TRUE;
    }
    if (Entry.Context != NULL)
        DxgkDereferenceContext(Entry.Context);
    if (DestroyCdd)
    {
        DestroyDevice.hDevice = Adapter->CddDeviceHandle;
        Adapter->CddContextHandle = 0;
        Adapter->CddDeviceHandle = 0;
        DxgkDestroyDevice(&DestroyDevice);
    }
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
    if (CddLocked)
        KeReleaseMutex(&Adapter->CddPresentMutex, FALSE);
    DxgkpReleaseSharedSurfaceSnapshot(&SharedSurface);
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

static NTSTATUS
DxgkpRefreshSharedPrimaryScanout(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry,
    _Out_ PBOOLEAN Handled)
{
    PDXGKVMM_ALLOCATION Allocation;
    NTSTATUS Status;

    if (Handled == NULL)
        return STATUS_INVALID_PARAMETER;

    *Handled = FALSE;

    if (Adapter == NULL ||
        Entry == NULL ||
        Adapter->MiniportContext == NULL ||
        Adapter->MiniportContext->IsDisplayOnlyDriver ||
        !DxgkpHasPrimaryScanout(Adapter) ||
        Entry->Type != DxgkPresentTypeBlt ||
        Entry->hSource == 0 ||
        Entry->SourceAllocation != Entry->DestinationAllocation ||
        !Entry->SourceIsSharedPrimary ||
        !Entry->DestinationIsSharedPrimary)
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (!DxgkPresentCoreIsFullDestinationRegion(
             &Entry->DstRect,
             Entry->DstSubRects,
             Entry->DstSubRectCount))
    {
        *Handled = TRUE;
        return STATUS_NOT_SUPPORTED;
    }

    Allocation = Entry->SourceAllocation;
    if (Allocation == NULL || Allocation->Adapter != Adapter)
        return STATUS_INVALID_HANDLE;
    *Handled = TRUE;

    Status = DxgkVidMmEnsureAllocationApertureMapped(Allocation);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpRefreshSharedPrimaryScanout: aperture map failed "
                     "0x%08lX for hAllocation=0x%X\n",
                     Status,
                     Entry->hSource);
        return Status;
    }

    Status = DxgkpCopyShadowToSharedPrimary(Adapter, Allocation, &Entry->SharedSurface);
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpRefreshSharedPrimaryScanout: shadow copy failed "
                     "0x%08lX for hAllocation=0x%X\n",
                     Status,
                     Entry->hSource);
        return Status;
    }

    Status = DxgkpProgramSharedPrimaryScanout(Adapter, Allocation, Entry->SharedSurface.VidPnSourceId, Entry->hSource, Entry->PresentId, Entry->FlipInterval,
                 Entry->CddPresent ? NULL : Entry->Device, Entry->Window, Entry->CompositorGeneration, FALSE);

    return Status;
}

/* ========================================================================
 * DxgkPresentInit
 *
 * Allocates and initialises the present queue array for the adapter.
 * One DXGKRNL_PRESENT_QUEUE per VidPn source.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
NTSTATUS
DxgkPresentInit(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG i;
    ULONG NumSources;
    PDXGKRNL_PRESENT_QUEUE Queues;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
    NTSTATUS Status;
#endif

    PAGED_CODE();

    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;

    NumSources = Adapter->NumberOfVideoPresentSources;
    if (NumSources == 0)
        NumSources = 1; /* At least one source for the primary display. */

    DXGKRNL_TRACE("DxgkPresentInit: allocating %lu present queue(s)\n",
                  NumSources);

    Queues = (PDXGKRNL_PRESENT_QUEUE)ExAllocatePoolWithTag(
                 NonPagedPool,
                 NumSources * sizeof(DXGKRNL_PRESENT_QUEUE),
                 TAG_DXGK_PRESENT);

    if (Queues == NULL)
    {
        DXGKRNL_ERR("DxgkPresentInit: pool alloc failed (%lu x %Iu bytes)\n",
                    NumSources, sizeof(DXGKRNL_PRESENT_QUEUE));
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Queues, NumSources * sizeof(DXGKRNL_PRESENT_QUEUE));

    for (i = 0; i < NumSources; i++)
    {
        Queues[i].VidPnSourceId = i;
        Queues[i].Head          = 0;
        Queues[i].Tail          = 0;
        Queues[i].Count         = 0;
        Queues[i].NextPresentId = 0; /* InterlockedIncrement returns ID 1 first. */
        Queues[i].PresentedFrameCount = 0;
        Queues[i].HiddenEpoch   = 1;
        Queues[i].VBlankCount   = 0;
        Queues[i].LastPresentVBlank = 0;
        Queues[i].Adapter       = Adapter;
        Queues[i].VSyncWorkQueued = 0;
        Queues[i].PendingVBlanks = 0;
        KeInitializeSpinLock(&Queues[i].QueueLock);
        KeInitializeMutex(&Queues[i].ExecutionMutex, 0);
        KeInitializeEvent(&Queues[i].SpaceAvailableEvent, NotificationEvent, TRUE);
        KeInitializeSpinLock(&Queues[i].VBlankWaitLock);
        KeInitializeMutex(&Queues[i].MmioPresentMutex, 0);
        InitializeListHead(&Queues[i].MmioUnconfirmedList);
        KeInitializeEvent(&Queues[i].MmioVSyncEvent, SynchronizationEvent, FALSE);
        KeInitializeSpinLock(&Queues[i].MmioFlipLock);
        InitializeListHead(&Queues[i].MmioFlipList);
        Queues[i].MmioFlipWorkQueued = 0;
        InitializeListHead(&Queues[i].VBlankWaiterList);
        DxgkPresentLimitCoreInitialize(&Queues[i].CrossAdapterLimit, DXGK_CROSS_PRESENT_QUEUE_LIMIT);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
        Status = DxgkpCreateDwmVBlankEvent(&Queues[i].DwmVBlankEvent);
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_ERR("DxgkPresentInit: DWM vblank event %lu failed "
                        "(0x%08lx)\n",
                        i,
                        Status);
            while (i != 0)
            {
                --i;
                ObDereferenceObject(Queues[i].DwmVBlankEvent);
                Queues[i].DwmVBlankEvent = NULL;
            }
            ExFreePoolWithTag(Queues, TAG_DXGK_PRESENT);
            return Status;
        }
#endif
    }

    Adapter->PresentQueues     = Queues;
    Adapter->PresentQueueCount = NumSources;

    DXGKRNL_TRACE("DxgkPresentInit: %lu queue(s) ready at %p\n",
                  NumSources, Queues);

    return STATUS_SUCCESS;
}

BOOLEAN
DxgkPresentHasScanoutPins(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PRESENT_QUEUE Queues = Adapter->PresentQueues;
    ULONG Index;

    /* Lifecycle callers have closed admission and drained present calls. */
    if (Queues == NULL)
        return FALSE;
    for (Index = 0; Index < Adapter->PresentQueueCount; ++Index)
    {
        if (Queues[Index].MmioCurrentAllocation != NULL ||
            Queues[Index].MmioPendingAllocation != NULL ||
            !IsListEmpty(&Queues[Index].MmioUnconfirmedList))
        {
            return TRUE;
        }
    }
    return FALSE;
}

ULONG
DxgkPresentGetScanoutPinCount(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION Allocation)
{
    PDXGKRNL_PRESENT_QUEUE Queues = Adapter->PresentQueues;
    PLIST_ENTRY Link;
    ULONG Index;
    ULONG Pins = 0;

    ASSERT(InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0);
    ASSERT(InterlockedCompareExchange(&Adapter->PresentQueueActiveCalls, 0, 0) == 0);
    if (Queues == NULL || Allocation == NULL)
        return 0;
    for (Index = 0; Index < Adapter->PresentQueueCount; ++Index)
    {
        Pins += Queues[Index].MmioCurrentAllocation == Allocation;
        Pins += Queues[Index].MmioPendingAllocation == Allocation;
        for (Link = Queues[Index].MmioUnconfirmedList.Flink; Link != &Queues[Index].MmioUnconfirmedList; Link = Link->Flink)
            Pins += CONTAINING_RECORD(Link, DXGKP_UNCONFIRMED_FLIP, ListEntry)->Allocation == Allocation;
    }
    return Pins;
}

static VOID
DxgkpReleaseScanoutAllocation(
    _In_opt_ PDXGKVMM_ALLOCATION Allocation)
{
    if (Allocation != NULL)
    {
        DxgkVidMmReleaseSubmissionResidencyPin(Allocation);
        DxgkVidMmDereferenceAllocation(Allocation);
    }
}

static VOID
DxgkpReleaseUnconfirmedFlipList(
    _Inout_ PLIST_ENTRY List)
{
    PDXGKP_UNCONFIRMED_FLIP Unconfirmed;
    ULONG Overlay;

    while (!IsListEmpty(List))
    {
        Unconfirmed = CONTAINING_RECORD(RemoveHeadList(List), DXGKP_UNCONFIRMED_FLIP, ListEntry);
        DxgkpReleaseScanoutAllocation(Unconfirmed->Allocation);
        DxgkpEndScanoutRead(&Unconfirmed->Released);
        for (Overlay = 0; Overlay < RXGK_PRESENT_MAX_OVERLAYS; ++Overlay)
            DxgkpReleaseScanoutAllocation(Unconfirmed->Overlays[Overlay].Allocation);
        ExFreePoolWithTag(Unconfirmed, TAG_DXGK_PRESENT);
    }
}

static VOID
DxgkpReleaseUnconfirmedFlips(
    _Inout_ PDXGKRNL_PRESENT_QUEUE Queue)
{
    DxgkpReleaseUnconfirmedFlipList(&Queue->MmioUnconfirmedList);
}

static BOOLEAN
DxgkpPrimaryFitsSource(
    _In_ const DXGKVMM_ALLOCATION *Allocation,
    _In_ const DXGKRNL_PRESENT_ENTRY *Entry)
{
    return Allocation->PrimaryVidPnSourceId == Entry->VidPnSourceId ||
           (Entry->FlipRevision != 0 && Allocation->PrimaryVidPnSourceId != D3DDDI_ID_UNINITIALIZED);
}

/* A window's flip the display refused or never showed costs the window its grant, not its device */
static NTSTATUS
DxgkpWindowFlipStatus(
    _In_ const DXGKRNL_PRESENT_ENTRY *Entry,
    _In_ NTSTATUS Status)
{
    if (Entry->FlipRevision != 0 && !NT_SUCCESS(Status) && Status != STATUS_DEVICE_REMOVED &&
        Status != STATUS_DELETE_PENDING && Status != STATUS_GRAPHICS_ADAPTER_WAS_RESET)
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    return Status;
}

/* A compositor that lost its device over the flip claims the source again; without this its source stays black until a mode set */
static BOOLEAN
DxgkpNewClaimEndsFault(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ ULONG64 Claim)
{
    PLIST_ENTRY Link;
    ULONG Unconfirmed = 0;

    ASSERT(Queue != NULL);
    if (NT_SUCCESS(Queue->MmioFault.Status) || Queue->MmioFaultClaim == 0 ||
        (Claim <= Queue->MmioFaultClaim && !Queue->MmioFaultFromWindow))
        return FALSE;
    for (Link = Queue->MmioUnconfirmedList.Flink; Link != &Queue->MmioUnconfirmedList; Link = Link->Flink)
        Unconfirmed++;
    return Unconfirmed < DXGKP_MMIO_RECLAIM_LIMIT;
}

/* The hardware may still latch the flip that closed the queue, so its storage
 * stays pinned; the slot is free for the first flip of the new mode. */
static NTSTATUS
DxgkpReopenMmioQueue(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ ULONG64 Claim)
{
    LONG64 ModeSetGeneration = InterlockedCompareExchange64(&Adapter->ScanoutModeSetGeneration[Queue->VidPnSourceId], 0, 0);
    PDXGKP_UNCONFIRMED_FLIP Unconfirmed;

    if (!DxgkFlipCoreFaultSuperseded(&Queue->MmioFault, ModeSetGeneration) &&
        !DxgkpNewClaimEndsFault(Queue, Claim))
    {
        return Queue->MmioFault.Status;
    }
    ASSERT(Queue->MmioPendingAllocation != NULL);
    Unconfirmed = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Unconfirmed), TAG_DXGK_PRESENT);
    if (Unconfirmed == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Unconfirmed->Allocation = Queue->MmioPendingAllocation;
    Unconfirmed->Released = Queue->PendingReleased;
    Queue->PendingReleased = NULL;
    RtlCopyMemory(Unconfirmed->Overlays, Queue->MmioPendingOverlays, sizeof(Unconfirmed->Overlays));
    InsertTailList(&Queue->MmioUnconfirmedList, &Unconfirmed->ListEntry);
    Queue->MmioPendingAllocation = NULL;
    Queue->MmioPendingHandle = 0;
    RtlZeroMemory(Queue->MmioPendingOverlays, sizeof(Queue->MmioPendingOverlays));
    DxgkpReleaseScanoutOwner(&Queue->MmioPendingOwner);
    DXGKRNL_INFO("DxgkpReopenMmioQueue: source %u continues after a mode set or a new claim, its last flip failed 0x%08lX\n",
                 Queue->VidPnSourceId, Queue->MmioFault.Status);
    RtlZeroMemory(&Queue->MmioFault, sizeof(Queue->MmioFault));
    return STATUS_SUCCESS;
}

VOID
DxgkPresentRetireScanout(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PRESENT_QUEUE Queues = Adapter->PresentQueues;
    ULONG Index;

    PAGED_CODE();
    DxgkpFlipStop(Adapter, D3DDDI_ID_ALL);
    /* The caller owns a successful reset/stop or final RemoveDevice
     * boundary. A timeout or failed SetVidPnSourceAddress is insufficient. */
    ASSERT(Adapter->MiniportDeviceStopped || Adapter->MiniportRemoveDeviceComplete ||
           InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 ||
           InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0);
    if (Queues == NULL)
        return;
    for (Index = 0; Index < Adapter->PresentQueueCount; ++Index)
    {
        PDXGKVMM_ALLOCATION Current;
        PDXGKVMM_ALLOCATION Pending;
        DXGKRNL_PRESENT_OVERLAY CurrentOverlays[RXGK_PRESENT_MAX_OVERLAYS];
        DXGKRNL_PRESENT_OVERLAY PendingOverlays[RXGK_PRESENT_MAX_OVERLAYS];
        ULONG Overlay;

        KeWaitForSingleObject(&Queues[Index].MmioPresentMutex, Executive, KernelMode, FALSE, NULL);
        Current = Queues[Index].MmioCurrentAllocation;
        Pending = Queues[Index].MmioPendingAllocation;
        RtlCopyMemory(CurrentOverlays, Queues[Index].MmioCurrentOverlays, sizeof(CurrentOverlays));
        RtlCopyMemory(PendingOverlays, Queues[Index].MmioPendingOverlays, sizeof(PendingOverlays));
        Queues[Index].MmioCurrentAllocation = NULL;
        Queues[Index].MmioPendingAllocation = NULL;
        DxgkpEndScanoutRead(&Queues[Index].PendingReleased);
        DxgkpEndScanoutRead(&Queues[Index].CurrentReleased);
        Queues[Index].MmioCurrentHandle = 0;
        Queues[Index].MmioPendingHandle = 0;
        InterlockedExchange(&Queues[Index].DmaFlipActive, FALSE);
        InterlockedExchange64(&Queues[Index].FlipPresentId, 0);
        DxgkpReleaseScanoutOwner(&Queues[Index].MmioCurrentOwner);
        DxgkpReleaseScanoutOwner(&Queues[Index].MmioPendingOwner);
        RtlZeroMemory(Queues[Index].MmioCurrentOverlays, sizeof(Queues[Index].MmioCurrentOverlays));
        RtlZeroMemory(Queues[Index].MmioPendingOverlays, sizeof(Queues[Index].MmioPendingOverlays));
        RtlZeroMemory(&Queues[Index].MmioFault, sizeof(Queues[Index].MmioFault));
        Queues[Index].MmioLastFlipSequence = 0;
        /* The reset discarded the configurations those notices were about. */
        if (Index < 32)
            InterlockedExchange(&Adapter->MpoPostPresentLayers[Index], 0);
        DxgkpReleaseUnconfirmedFlips(&Queues[Index]);
        KeReleaseMutex(&Queues[Index].MmioPresentMutex, FALSE);
        DxgkpReleaseScanoutAllocation(Pending);
        DxgkpReleaseScanoutAllocation(Current);
        for (Overlay = 0; Overlay < RXGK_PRESENT_MAX_OVERLAYS; ++Overlay)
        {
            DxgkpReleaseScanoutAllocation(PendingOverlays[Overlay].Allocation);
            DxgkpReleaseScanoutAllocation(CurrentOverlays[Overlay].Allocation);
        }
    }
}

/* Turns every source off before the adapter loses power, so that the hardware no longer reads their frames */
VOID
DxgkPresentStopScanout(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PRESENT_QUEUE Queues = Adapter->PresentQueues;
    DXGKARG_SETVIDPNSOURCEVISIBILITY Visibility;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Adapter->KmdExclusiveOwnerThread == PsGetCurrentThread());
    for (Index = 0; Queues != NULL && Index < Adapter->PresentQueueCount; ++Index)
        InterlockedIncrement(&Queues[Index].HiddenEpoch);
    InterlockedExchange(&Adapter->DeferredVisibleSourceMask, 0);
    if (DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility) != NULL && DxgkAcquireMiniportCallback(Adapter))
    {
        for (Index = 0; Index < Adapter->PresentQueueCount; ++Index)
        {
            RtlZeroMemory(&Visibility, sizeof(Visibility));
            Visibility.VidPnSourceId = Index;
            Status = DXGK_CB(Adapter, DxgkDdiSetVidPnSourceVisibility)(Adapter->MiniportDeviceContext, &Visibility);
            if (!NT_SUCCESS(Status))
                DXGKRNL_WARN("DxgkPresentStopScanout: source %lu stays visible 0x%08lX\n", Index, Status);
        }
        DxgkReleaseMiniportCallback(Adapter);
    }
    DxgkPresentRetireScanout(Adapter);
}

typedef struct _DXGKP_PRESENT_QUEUE_MATCH_CONTEXT
{
    PDXGKRNL_DEVICE Device;
    PDXGKRNL_CONTEXT Context;
} DXGKP_PRESENT_QUEUE_MATCH_CONTEXT, *PDXGKP_PRESENT_QUEUE_MATCH_CONTEXT;

static BOOLEAN NTAPI
DxgkpMatchQueuedPresent(
    _In_ const VOID *OpaqueEntry,
    _In_opt_ PVOID OpaqueContext)
{
    const DXGKRNL_PRESENT_ENTRY *Entry = OpaqueEntry;
    const DXGKP_PRESENT_QUEUE_MATCH_CONTEXT *MatchContext = OpaqueContext;

    return !((MatchContext->Device != NULL && Entry->Device != MatchContext->Device) || (MatchContext->Context != NULL && Entry->Context != MatchContext->Context));
}

static BOOLEAN
DxgkpRemoveQueuedPresent(
    _Inout_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_opt_ PDXGKRNL_CONTEXT Context,
    _Out_ PDXGKRNL_PRESENT_ENTRY RemovedEntry)
{
    DXGKP_PRESENT_QUEUE_MATCH_CONTEXT MatchContext;
    KIRQL OldIrql;
    BOOLEAN Removed;

    MatchContext.Device = Device;
    MatchContext.Context = Context;
    Removed = DxgkPresentQueueCoreRemove(&Queue->QueueLock, Queue->Entries, sizeof(Queue->Entries[0]), DXGKRNL_PRESENT_QUEUE_DEPTH, &Queue->Head, &Queue->Tail, &Queue->Count, DxgkpMatchQueuedPresent, &MatchContext, RemovedEntry);
    if (Removed)
    {
        KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
        if (Queue->Count < DXGKRNL_PRESENT_QUEUE_DEPTH)
            KeSetEvent(&Queue->SpaceAvailableEvent, IO_NO_INCREMENT, FALSE);
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    }
    return Removed;
}

static ULONG
DxgkpCancelQueuedPresents(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_opt_ PDXGKRNL_CONTEXT Context)
{
    PDXGKRNL_PRESENT_QUEUE Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    ULONG Canceled = 0;
    ULONG Index;

    if (Queues == NULL)
        return 0;
    for (Index = 0; Index < Adapter->PresentQueueCount; ++Index)
    {
        DXGKRNL_PRESENT_ENTRY Entry;

        while (DxgkpRemoveQueuedPresent(&Queues[Index], Device, Context, &Entry))
        {
            Canceled++;
            DxgkpReleasePresentEntry(&Entry);
        }
    }
    return Canceled;
}

/* A compositor device's frames wait in the queue of the adapter that displays them. */
static VOID
DxgkpCancelCrossAdapterPresents(
    _In_ PDXGKRNL_ADAPTER RenderAdapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_opt_ PDXGKRNL_CONTEXT Context)
{
    PDXGKRNL_ADAPTER Adapters[16];
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(Device != NULL || Context != NULL);
    Count = DxgkReferenceStartedAdapters(Adapters, RTL_NUMBER_OF(Adapters));
    for (Index = 0; Index < Count; ++Index)
    {
        if (Adapters[Index] != RenderAdapter && DxgkpAcquirePresentQueues(Adapters[Index]))
        {
            (VOID)DxgkpCancelQueuedPresents(Adapters[Index], Device, Context);
            DxgkpReleasePresentQueues(Adapters[Index]);
        }
        DxgkDereferenceAdapter(Adapters[Index]);
    }
}

VOID
DxgkPresentCancelDevice(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device)
{
    ULONG Canceled;

    PAGED_CODE();
    if (Adapter != NULL && Device != NULL)
        DxgkpCancelCrossAdapterPresents(Adapter, Device, NULL);
    if (Adapter == NULL || Device == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return;
    Canceled = DxgkpCancelQueuedPresents(Adapter, Device, NULL);
    DxgkpReleasePresentQueues(Adapter);
    if (Canceled != 0)
        DXGKRNL_TRACE("DxgkPresentCancelDevice: canceled %lu queued present(s) for device %p\n", Canceled, Device);
}

VOID
DxgkPresentCancelContext(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_CONTEXT Context)
{
    ULONG Canceled;

    PAGED_CODE();
    if (Adapter != NULL && Context != NULL)
        DxgkpCancelCrossAdapterPresents(Adapter, NULL, Context);
    if (Adapter == NULL || Context == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return;
    Canceled = DxgkpCancelQueuedPresents(Adapter, NULL, Context);
    DxgkpReleasePresentQueues(Adapter);
    if (Canceled != 0)
        DXGKRNL_TRACE("DxgkPresentCancelContext: canceled %lu queued present(s) for context %p\n", Canceled, Context);
}

VOID
DxgkPresentCancelAllStopped(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Canceled;

    PAGED_CODE();
    if (Adapter == NULL || InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) == 0)
        return;
    DxgkpWaitForPresentQueues(Adapter);
    Canceled = DxgkpCancelQueuedPresents(Adapter, NULL, NULL);
    if (Canceled != 0)
        DXGKRNL_TRACE("DxgkPresentCancelAllStopped: canceled %lu queued present(s)\n", Canceled);
}

/* ========================================================================
 * DxgkPresentTeardown
 *
 * Frees the present queue array.  Any queued presents are silently
 * discarded (the adapter is stopping, so there is no display to
 * present to).
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
VOID
DxgkPresentTeardown(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
    PDXGKRNL_PRESENT_QUEUE Queues;
    ULONG Index;
#endif

    PAGED_CODE();

    if (Adapter == NULL)
        return;

    DxgkPresentBeginStop(Adapter);
    DxgkpWaitForPresentQueues(Adapter);

    DxgkPresentCancelAllStopped(Adapter);

    /* Stop closes producers before the miniport releases scanout. Keep the
     * last confirmed and any unconfirmed primary resident across that gap. */
    if (DxgkPresentHasScanoutPins(Adapter))
        return;

    if (Adapter->PresentQueues != NULL)
    {
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
        Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
        for (Index = 0; Index < Adapter->PresentQueueCount; ++Index)
        {
            if (Queues[Index].DwmVBlankEvent != NULL)
            {
                ObDereferenceObject(Queues[Index].DwmVBlankEvent);
                Queues[Index].DwmVBlankEvent = NULL;
            }
        }
#endif
        ExFreePoolWithTag(Adapter->PresentQueues, TAG_DXGK_PRESENT);
        Adapter->PresentQueues     = NULL;
        Adapter->PresentQueueCount = 0;

        DXGKRNL_TRACE("DxgkPresentTeardown: present queues freed\n");
    }
}

/* ========================================================================
 * DxgkpExecuteDodPresent  (private)
 *
 * Executes a present on a display-only (DOD) adapter by calling
 * DxgkDdiPresentDisplayOnly.  This pushes the shadow framebuffer
 * contents to the GPU.
 *
 * The logic mirrors DxgkpPresentShadowFb in display.c but is driven
 * by the present queue rather than the periodic timer.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
static NTSTATUS
DxgkpExecuteDodPresent(
    _In_ PDXGKRNL_ADAPTER        Adapter,
    _In_ PDXGKRNL_PRESENT_ENTRY  Entry)
{
    typedef NTSTATUS (APIENTRY *PFN_PRESENT_DISPLAY_ONLY)(
        _In_ PVOID MiniportDeviceContext,
        _In_ CONST DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly);

    PFN_PRESENT_DISPLAY_ONLY PfnPresent;
    DXGKARG_PRESENT_DISPLAYONLY PresentArgs;
    RECT DirtyRect;
    ULONGLONG Start100ns;
    ULONGLONG ElapsedUs;
    LONG ShadowPitch;
    LONG TraceSeq;
    NTSTATUS Status;

    if (Entry->SharedSurface.ShadowFb == NULL || !Entry->SharedSurface.VidPnCommitted || !Entry->SharedSurface.RundownHeld)
    {
        DXGKRNL_TRACE("DxgkpExecuteDodPresent: no shadow FB or VidPn not "
                      "committed\n");
        return STATUS_DEVICE_NOT_READY;
    }

    /*
     * Retrieve the display-only miniport callback. Full WDDM miniports do
     * not contain this slot; their presentation path is DxgkDdiPresent.
     */
    if (Adapter->MiniportContext->UseDodLayout)
    {
        SIZE_T Offset = FIELD_OFFSET(KMDDOD_INITIALIZATION_DATA,
                                     DxgkDdiPresentDisplayOnly);
        if (Adapter->MiniportContext->InitDataSize >= Offset + sizeof(PVOID))
        {
            PfnPresent = *(PFN_PRESENT_DISPLAY_ONLY *)
                ((PUCHAR)&Adapter->MiniportContext->InitData + Offset);
        }
        else
        {
            PfnPresent = NULL;
        }
    }
    else
    {
        PfnPresent = NULL;
    }

    if (Entry->DstSubRectCount == 0)
    {
        DirtyRect = Entry->DstRect;
        if (!DxgkPresentCoreRectValid(&DirtyRect))
            return STATUS_INVALID_PARAMETER;
    }

    /*
     * A display-only miniport that exposes no DxgkDdiPresentDisplayOnly (a
     * software miniport such as softgpu) is not a failure: the display path
     * copies the shadow framebuffer straight to the firmware GOP, which is how
     * every other present on such an adapter already reaches the panel.
     * Refusing here made D3DKMTPresent fail on exactly those adapters.
     */
    if (Entry->SharedSurface.Orientation != 0)
        return DxgkDisplayPresentRect(Adapter, NULL);
    if (PfnPresent == NULL)
    {
        return DxgkDisplayPresentRect(Adapter,
                                      Entry->DstSubRectCount != 0
                                          ? &Entry->DstSubRects[0]
                                          : &DirtyRect);
    }

    ASSERT(Entry->SharedSurface.ShadowFbPitch != 0);
    ShadowPitch = (LONG)(Entry->SharedSurface.ShadowFbPitch != 0 ? Entry->SharedSurface.ShadowFbPitch : (Entry->SharedSurface.CommittedWidth * 4));
    if (Entry->SharedSurface.CommittedWidth == 0 || Entry->SharedSurface.CommittedHeight == 0 || ShadowPitch < (LONG)(Entry->SharedSurface.CommittedWidth * 4) || Entry->SharedSurface.ShadowFbSize < ((SIZE_T)(Entry->SharedSurface.CommittedHeight - 1) * (ULONG)ShadowPitch) + ((SIZE_T)Entry->SharedSurface.CommittedWidth * 4))
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(&PresentArgs, sizeof(PresentArgs));
    PresentArgs.VidPnSourceId = Entry->VidPnSourceId;
    PresentArgs.pSource       = Entry->SharedSurface.ShadowFb;
    PresentArgs.BytesPerPixel = 4;
    PresentArgs.Pitch         = ShadowPitch;
    PresentArgs.Flags.Value   = 0;
    PresentArgs.NumMoves      = 0;
    PresentArgs.pMoves        = NULL;
    PresentArgs.NumDirtyRects = Entry->DstSubRectCount != 0
                                    ? Entry->DstSubRectCount
                                    : 1;
    PresentArgs.pDirtyRect    = Entry->DstSubRectCount != 0
                                    ? Entry->DstSubRects
                                    : &DirtyRect;
    PresentArgs.pfnPresentDisplayOnlyProgress = NULL;

    if (!DxgkBeginKmdTransaction(Adapter))
        return STATUS_DELETE_PENDING;
    if (Entry->Device == NULL || InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
    {
        DxgkEndKmdTransaction(Adapter);
        return STATUS_DEVICE_REMOVED;
    }
    if (!DxgkAcquireKmdCall(Adapter))
    {
        DxgkEndKmdTransaction(Adapter);
        return STATUS_DELETE_PENDING;
    }
    Start100ns = DxgkpPresentTraceNow100ns();
    Status = PfnPresent(Adapter->MiniportDeviceContext, &PresentArgs);
    DxgkReleaseKmdCall(Adapter);
    DxgkEndKmdTransaction(Adapter);
    ElapsedUs = DxgkpPresentTraceElapsedUs(Start100ns);
    TraceSeq = InterlockedIncrement(&g_DodPresentTraceCount);

    if (TraceSeq <= DXGK_PRESENT_EXEC_LOG_LIMIT ||
        ElapsedUs >= DXGK_PRESENT_EXEC_SLOW_US)
    {
        DXGKRNL_TRACE("DxgkpExecuteDodPresent: seq=%ld PresentId=%llu "
                      "VidPnSrc=%u status=0x%08lX dur=%I64u us size=%ux%u\n",
                      TraceSeq,
                      Entry->PresentId,
                      Entry->VidPnSourceId,
                      Status,
                      ElapsedUs,
                      Entry->SharedSurface.CommittedWidth,
                      Entry->SharedSurface.CommittedHeight);
    }

    return Status;
}

/* ========================================================================
 * DxgkpExecuteCpuPresent  (private)
 *
 * Handles CPU-backed blit presents created by the compatibility D3DKMT path.
 * These allocations have dxgkrnl backing memory but no miniport allocation
 * handle, so calling the full miniport present DDI would fail before a real
 * scheduler submission can exist.
 * ====================================================================== */
static PVOID
DxgkpGetCpuAllocationAddress(
    _In_ PDXGKVMM_ALLOCATION Allocation)
{
    if (Allocation == NULL)
        return NULL;
    if (Allocation->CpuAddress != NULL)
        return Allocation->CpuAddress;
    if (Allocation->SystemMemory != NULL)
        return Allocation->SystemMemory;
    return NULL;
}

static VOID
DxgkpFillPresentAllocationListEntry(
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _Inout_ PDXGK_ALLOCATIONLIST ListEntry)
{
    if (Allocation == NULL || ListEntry == NULL)
        return;
    ListEntry->SegmentId = (Allocation->SegmentId <= 31) ? Allocation->SegmentId : 0;
    ListEntry->PhysicalAddress = Allocation->PhysicalAddress;
}

static NTSTATUS
DxgkpSelectPresentNode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGKRNL_PRESENT_TYPE PresentType,
    _Out_ PULONG OutNode)
{
    PDXGKDDI_GET_NODE_METADATA GetNodeMetadata;
    DXGK_ENGINE_TYPE DesiredType;
    DXGK_ENGINE_TYPE FallbackType;
    ULONG Pass;
    ULONG Node;

    if (Adapter == NULL || OutNode == NULL || Adapter->NodeCount == 0)
        return STATUS_NOT_SUPPORTED;
    *OutNode = 0;
    if (Adapter->NodeCount == 1)
        return STATUS_SUCCESS;

    GetNodeMetadata = DXGK_CB_FULL(Adapter, DxgkDdiGetNodeMetadata);
    if (GetNodeMetadata == NULL)
        return STATUS_NOT_SUPPORTED;
    if (!DxgkAcquireKmdCall(Adapter))
        return STATUS_DELETE_PENDING;

    DesiredType = (PresentType == DxgkPresentTypeFlip) ? DXGK_ENGINE_TYPE_3D : DXGK_ENGINE_TYPE_COPY;
    FallbackType = (DesiredType == DXGK_ENGINE_TYPE_COPY) ? DXGK_ENGINE_TYPE_3D : DXGK_ENGINE_TYPE_COPY;
    for (Pass = 0; Pass < 2; ++Pass)
    {
        DXGK_ENGINE_TYPE RequestedType = (Pass == 0) ? DesiredType : FallbackType;

        for (Node = 0; Node < Adapter->NodeCount; ++Node)
        {
            DXGKARG_GETNODEMETADATA Metadata;
            NTSTATUS Status = STATUS_UNSUCCESSFUL;

            RtlZeroMemory(&Metadata, sizeof(Metadata));
            _SEH2_TRY
            {
                Status = GetNodeMetadata(Adapter->MiniportDeviceContext, Node, &Metadata);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
            if (NT_SUCCESS(Status) && Metadata.EngineType == RequestedType)
            {
                *OutNode = Node;
                DxgkReleaseKmdCall(Adapter);
                return STATUS_SUCCESS;
            }
        }
    }

    DxgkReleaseKmdCall(Adapter);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS
DxgkpSelectCddPresentEngine(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PULONG OutNode,
    _Out_ PUINT OutEngineAffinity)
{
    NTSTATUS Status;

    /* CDD Presents can use rendering commands even for an unscaled copy, so
     * start on a render node.
     *
     * Native CreateCddDevice queries PREFERREDGPUNODE only for its WARP
     * adapter (Win11 ARM64 RVA 0x1a5274 tests DXGADAPTER+0x1bc bit 4;
     * the same bit gates SetWarpAdapter at RVA 0xe9c44). Its payload is a
     * 12-byte output buffer: zero, node ordinal, engine affinity. Querying
     * every MultiEngineAware hardware adapter was incorrect and this Intel
     * miniport rejected it. Keep the hardware path on its render node.
     */
    Status = DxgkpSelectPresentNode(Adapter, DxgkPresentTypeFlip, OutNode);
    if (!NT_SUCCESS(Status))
        return Status;
    *OutEngineAffinity = 1;

    return STATUS_SUCCESS;
}

static ULONG
DxgkpFirstEngineOrdinal(
    _In_ UINT EngineAffinity)
{
    ULONG EngineOrdinal;

    if (EngineAffinity == 0)
        return 0;
    for (EngineOrdinal = 0; EngineOrdinal < 32; ++EngineOrdinal)
    {
        if ((EngineAffinity & (1u << EngineOrdinal)) != 0)
            return EngineOrdinal;
    }
    return 0;
}

static NTSTATUS
DxgkpExecuteCpuPresent(
    _In_  PDXGKRNL_ADAPTER        Adapter,
    _In_  PDXGKRNL_PRESENT_ENTRY  Entry,
    _Out_ PBOOLEAN                Handled)
{
    PDXGKVMM_ALLOCATION SourceAllocation;
    PDXGKVMM_ALLOCATION DestinationAllocation = NULL;
    PVOID SourceAddress;
    PVOID DestinationAddress = NULL;
    SIZE_T BytesToCopy;
    NTSTATUS Status;

    if (Handled == NULL)
        return STATUS_INVALID_PARAMETER;

    *Handled = FALSE;

    if (Adapter == NULL ||
        Entry == NULL ||
        Entry->Type != DxgkPresentTypeBlt ||
        Entry->hSource == 0)
    {
        return STATUS_NOT_SUPPORTED;
    }

    SourceAllocation = Entry->SourceAllocation;
    if (SourceAllocation == NULL || SourceAllocation->Adapter != Adapter)
        return STATUS_INVALID_HANDLE;

    if (!DxgkPresentCoreIsFullDestinationRegion(
             &Entry->DstRect,
             Entry->DstSubRects,
             Entry->DstSubRectCount))
    {
        return STATUS_NOT_SUPPORTED;
    }

    SourceAddress = DxgkpGetCpuAllocationAddress(SourceAllocation);
    if (SourceAddress == NULL)
    {
        Status = DxgkVidMmMapAllocationCpu(SourceAllocation,
                                           &SourceAddress);
        if (!NT_SUCCESS(Status))
            return STATUS_NOT_SUPPORTED;
    }

    *Handled = TRUE;

    if (Entry->hDestination != 0)
    {
        DestinationAllocation = Entry->DestinationAllocation;
        if (DestinationAllocation == NULL || DestinationAllocation->Adapter != Adapter)
            return STATUS_INVALID_HANDLE;

        DestinationAddress =
            DxgkpGetCpuAllocationAddress(DestinationAllocation);
        if (DestinationAddress == NULL)
        {
            Status = DxgkVidMmMapAllocationCpu(DestinationAllocation,
                                               &DestinationAddress);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        BytesToCopy = (SourceAllocation->Size < DestinationAllocation->Size) ?
                      SourceAllocation->Size : DestinationAllocation->Size;
        if (BytesToCopy != 0 && SourceAddress != DestinationAddress)
            RtlCopyMemory(DestinationAddress, SourceAddress, BytesToCopy);

        if (Entry->DestinationIsSharedPrimary)
        {
            Status = DxgkpProgramSharedPrimaryScanout(Adapter, DestinationAllocation, Entry->SharedSurface.VidPnSourceId, Entry->hDestination, Entry->PresentId, Entry->FlipInterval,
                         Entry->CddPresent ? NULL : Entry->Device, Entry->Window, Entry->CompositorGeneration, FALSE);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkpExecuteCpuPresent: shared-primary scanout "
                             "refresh failed 0x%08lX dst=0x%X\n",
                             Status,
                             Entry->hDestination);
                return Status;
            }
        }
    }

    return STATUS_SUCCESS;
}

static VOID
DxgkpCapturePresentWrites(_Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    if (Entry->WriteDependenciesCaptured)
        return;
    if (Entry->SourceAllocation != NULL)
        Entry->SourceWriteSequence = DxgkVidMmSnapshotTrackedSubmissions(Entry->SourceAllocation);
    if (Entry->DestinationAllocation != NULL)
        Entry->DestinationWriteSequence = DxgkVidMmSnapshotTrackedSubmissions(Entry->DestinationAllocation);
    Entry->WriteDependenciesCaptured = TRUE;
}

static NTSTATUS
DxgkpWaitForPresentWrites(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry,
    _In_ BOOLEAN DoNotWait)
{
    NTSTATUS Status = STATUS_SUCCESS;

    DxgkpCapturePresentWrites(Entry);
    if (Entry->SourceAllocation != NULL)
        Status = DxgkVidMmWaitForSubmissionSequence(Entry->SourceAllocation,
                     Entry->SourceWriteSequence, DoNotWait);
    if (NT_SUCCESS(Status) && Entry->DestinationAllocation != NULL)
        Status = DxgkVidMmWaitForSubmissionSequence(Entry->DestinationAllocation,
                     Entry->DestinationWriteSequence, DoNotWait);
    return Status;
}

/*
 * DxgkpPresentSubmitDirect
 *
 * Submits one present DMA buffer straight to the miniport, for an adapter
 * whose scheduler is not running yet: fence, patch, flush and submit, tracked
 * the way a scheduled submission is.  Used for every pass of a multipass
 * present, the final one carrying the present's completion in TrackArgs.
 * On success the tracking owns the buffer, its private data and whatever
 * TrackArgs hands over; on failure the caller still owns them.
 */
static NTSTATUS
DxgkpPresentSubmitDirect(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer,
    _In_opt_ PVOID DmaBufferPrivateData,
    _In_ ULONG DmaBufferPrivateDataSize,
    _In_ PDXGK_ALLOCATIONLIST PresentAllocationList,
    _In_reads_(PatchEntries) D3DDDI_PATCHLOCATIONLIST *PatchLocationList,
    _In_ UINT PatchEntries,
    _In_opt_ HANDLE MiniportDeviceHandle,
    _In_opt_ HANDLE MiniportContextHandle,
    _In_ UINT PresentNode,
    _In_ UINT PresentEngine,
    _In_ DXGK_SUBMITCOMMANDFLAGS SubmitFlags,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ D3DDDI_FLIPINTERVAL_TYPE FlipInterval,
    _Inout_ PDXGKRNL_TRACK_DMA_ARGS TrackArgs,
    _Out_ PULONG OutSubmissionFenceId)
{
    PDXGKRNL_SUBMIT_DMA_BUFFER Reservation = NULL;
    DXGKARG_SUBMITCOMMAND SubmitArgs;
    DXGKARG_PATCH PatchArgs;
    ULONG SubmissionFenceId;
    NTSTATUS Status;

    *OutSubmissionFenceId = 0;

    SubmissionFenceId = DxgkAllocateSubmissionFenceId(Adapter);
    if (SubmissionFenceId == 0)
        return STATUS_INTEGER_OVERFLOW;
    TrackArgs->SubmissionFenceId = SubmissionFenceId;
    TrackArgs->NodeOrdinal = PresentNode;
    TrackArgs->EngineOrdinal = PresentEngine;
    TrackArgs->DmaBuffer = DmaBuffer;
    Status = DxgkPrepareTrackedDmaBuffer(Adapter, TrackArgs, &Reservation);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Reservation->UsesSharedSurface)
        DxgkTakeTrackedSurface(Adapter, Reservation);

    if (DXGK_CB_FULL(Adapter, DxgkDdiPatch) != NULL)
    {
        RtlZeroMemory(&PatchArgs, sizeof(PatchArgs));
        if (Adapter->SchedulingCaps.MultiEngineAware)
            PatchArgs.hContext = MiniportContextHandle;
        else
            PatchArgs.hDevice = MiniportDeviceHandle;
        PatchArgs.DmaBufferSegmentId = DmaBuffer->SegmentId;
        PatchArgs.DmaBufferPhysicalAddress = DmaBuffer->SegmentAddress;
        PatchArgs.pDmaBuffer = DmaBuffer->VirtualAddress;
        PatchArgs.DmaBufferSize = DmaBuffer->Capacity;
        PatchArgs.DmaBufferSubmissionStartOffset = DmaBuffer->SubmissionStartOffset;
        PatchArgs.DmaBufferSubmissionEndOffset = DmaBuffer->SubmissionEndOffset;
        PatchArgs.pDmaBufferPrivateData = DmaBufferPrivateData;
        PatchArgs.DmaBufferPrivateDataSize = DmaBufferPrivateDataSize;
        PatchArgs.DmaBufferPrivateDataSubmissionStartOffset = 0;
        PatchArgs.DmaBufferPrivateDataSubmissionEndOffset = min(DmaBuffer->PrivateDataUsed, DmaBufferPrivateDataSize);
        PatchArgs.pAllocationList = PresentAllocationList;
        PatchArgs.AllocationListSize = DXGK_PRESENT_MAX_INDEX + 1;
        PatchArgs.pPatchLocationList = PatchLocationList;
        PatchArgs.PatchLocationListSize = PatchEntries;
        PatchArgs.PatchLocationListSubmissionStart = 0;
        PatchArgs.PatchLocationListSubmissionLength = PatchEntries;
        PatchArgs.SubmissionFenceId = SubmissionFenceId;
        PatchArgs.Flags.Value = SubmitFlags.Value & 0x0fu;
        PatchArgs.EngineOrdinal = PresentEngine;

        if (!DxgkAcquireKmdCall(Adapter))
        {
            Status = STATUS_DELETE_PENDING;
            goto Failed;
        }
        DxgkEnterSchedulerClass(Adapter);
        Status = DXGK_CB_FULL(Adapter, DxgkDdiPatch)(Adapter->MiniportDeviceContext, &PatchArgs);
        DxgkLeaveSchedulerClass(Adapter);
        DxgkReleaseKmdCall(Adapter);
        if (!NT_SUCCESS(Status))
            goto Failed;
    }

    Status = DxgkFlushDmaBufferForSubmission(DmaBuffer);
    if (!NT_SUCCESS(Status))
        goto Failed;

    RtlZeroMemory(&SubmitArgs, sizeof(SubmitArgs));
    if (Adapter->SchedulingCaps.MultiEngineAware)
        SubmitArgs.hContext = MiniportContextHandle;
    else
        SubmitArgs.hDevice = MiniportDeviceHandle;
    SubmitArgs.DmaBufferSegmentId = DmaBuffer->SegmentId;
    SubmitArgs.DmaBufferPhysicalAddress = DmaBuffer->SegmentAddress;
    SubmitArgs.DmaBufferSize = DmaBuffer->Capacity;
    SubmitArgs.pDmaBufferPrivateData = DmaBufferPrivateData;
    SubmitArgs.DmaBufferPrivateDataSize = DmaBufferPrivateDataSize;
    SubmitArgs.DmaBufferPrivateDataSubmissionStartOffset = 0;
    SubmitArgs.DmaBufferPrivateDataSubmissionEndOffset = min(DmaBuffer->PrivateDataUsed, DmaBufferPrivateDataSize);
    SubmitArgs.DmaBufferSubmissionStartOffset = DmaBuffer->SubmissionStartOffset;
    SubmitArgs.DmaBufferSubmissionEndOffset = DmaBuffer->SubmissionEndOffset;
    SubmitArgs.SubmissionFenceId = SubmissionFenceId;
    SubmitArgs.VidPnSourceId = VidPnSourceId;
    SubmitArgs.FlipInterval = FlipInterval;
    SubmitArgs.NodeOrdinal = PresentNode;
    SubmitArgs.EngineOrdinal = PresentEngine;
    SubmitArgs.Flags = SubmitFlags;
    if (!DxgkAcquireKmdCall(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
        goto Failed;
    }
    if (!DxgkReserveSubmissionFenceIdentity(Adapter, PresentNode, SubmissionFenceId, &Reservation->FenceIdentityEpoch))
    {
        DxgkReleaseKmdCall(Adapter);
        Status = STATUS_DEVICE_BUSY;
        goto Failed;
    }
    Reservation->FenceIdentityOwned = TRUE;
    Status = DxgkActivateTrackedDmaBuffer(Reservation);
    if (!NT_SUCCESS(Status))
    {
        DxgkReleaseKmdCall(Adapter);
        goto Failed;
    }
    DxgkPublishSubmittedFence(Adapter, PresentNode, SubmissionFenceId);
    {
        DPT_SCOPE DdiTrace = DptBegin(&g_DxgPresentTrace, DPT_KMD_SUBMIT);
        DxgkEnterSchedulerClass(Adapter);
        Status = DXGK_CB_FULL(Adapter, DxgkDdiSubmitCommand)(Adapter->MiniportDeviceContext, &SubmitArgs);
        DxgkLeaveSchedulerClass(Adapter);
        DptEnd(&g_DxgPresentTrace, DdiTrace, NT_SUCCESS(Status), 0);
    }
    DxgkReleaseKmdCall(Adapter);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(0x119, 0x2, (ULONG_PTR)Status, (ULONG_PTR)&SubmitArgs, (ULONG_PTR)Adapter);

    DxgkCommitTrackedDmaBuffer(Adapter, Reservation);
    *OutSubmissionFenceId = SubmissionFenceId;
    return STATUS_SUCCESS;

Failed:
    DxgkCancelTrackedDmaBuffer(Reservation);
    return Status;
}

typedef struct _DXGKP_RENDERKM_BITBLT
{
    DXGK_RENDERKM_COMMAND Command;
    RECT SubRects[DXGK_PRESENT_CORE_MAX_SUBRECTS];
} DXGKP_RENDERKM_BITBLT;

static NTSTATUS
DxgkpRenderGdiBitBlt(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ HANDLE MiniportContext,
    _In_ const DXGKP_RENDERKM_BITBLT *Buffer,
    _In_reads_(DXGK_PRESENT_MAX_INDEX + 1) DXGK_ALLOCATIONLIST *Allocations,
    _Inout_ DXGKARG_PRESENT *PresentArgs)
{
    DXGKARG_RENDERGDI RenderGdi = { Buffer, Buffer->Command.CommandSize };
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DXGK_CB_FULL(Adapter, DxgkDdiRenderGdi) != NULL);
    ASSERT(Buffer->Command.CommandSize <= sizeof(*Buffer));
    ASSERT(PresentArgs->DmaBufferGpuVirtualAddress != 0);
    ASSERT(PresentArgs->pPatchLocationListOut == NULL || PresentArgs->PatchLocationListOutSize == 0);

    RenderGdi.pDmaBuffer = PresentArgs->pDmaBuffer;
    RenderGdi.DmaBufferGpuVirtualAddress = PresentArgs->DmaBufferGpuVirtualAddress;
    RenderGdi.DmaSize = PresentArgs->DmaSize;
    RenderGdi.pDmaBufferPrivateData = PresentArgs->pDmaBufferPrivateData;
    RenderGdi.DmaBufferPrivateDataSize = PresentArgs->DmaBufferPrivateDataSize;
    RenderGdi.pAllocationList = Allocations;
    RenderGdi.AllocationListSize = DXGK_PRESENT_MAX_INDEX + 1;
    RenderGdi.MultipassOffset = PresentArgs->MultipassOffset;

    Status = DXGK_CB_FULL(Adapter, DxgkDdiRenderGdi)(MiniportContext, &RenderGdi);

    PresentArgs->pDmaBuffer = RenderGdi.pDmaBuffer;
    PresentArgs->pDmaBufferPrivateData = RenderGdi.pDmaBufferPrivateData;
    PresentArgs->DmaBufferPrivateDataSize = RenderGdi.DmaBufferPrivateDataSize;
    PresentArgs->MultipassOffset = RenderGdi.MultipassOffset;
    return Status;
}

/* A GDI copy-only bitblt into this pass's DMA buffer, through DxgkDdiRenderGdi on a virtual-addressing context and
 * DxgkDdiRenderKm otherwise; outputs fold back into PresentArgs. */
static NTSTATUS
DxgkpRenderKmBitBlt(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ HANDLE MiniportContext,
    _In_ const DXGKRNL_PRESENT_ENTRY *Entry,
    _In_ BOOLEAN VirtualPresent,
    _In_reads_(DXGK_PRESENT_MAX_INDEX + 1) const DXGK_ALLOCATIONLIST *AllocationList,
    _In_reads_(DXGK_PRESENT_MAX_INDEX + 1) const DXGK_PRESENTALLOCATIONINFO *AllocationInfo,
    _Inout_ DXGKARG_PRESENT *PresentArgs)
{
    DXGK_ALLOCATIONLIST RenderAllocations[DXGK_PRESENT_MAX_INDEX + 1];
    DXGKP_RENDERKM_BITBLT Buffer;
    DXGKARG_RENDER Render;
    DXGK_PRESENT_GDI_COMMAND_DDI Ddi;
    UINT SubRectCount = PresentArgs->SubRectCnt;
    UINT Index;
    NTSTATUS Status;

    PAGED_CODE();
    Ddi = DxgkPresentCoreGdiCommandDdi(VirtualPresent,
                                       DXGK_CB_FULL(Adapter, DxgkDdiRenderKm) != NULL,
                                       DXGK_CB_FULL(Adapter, DxgkDdiRenderGdi) != NULL);
    if (Ddi == DxgkPresentGdiCommandDdiNone)
        return STATUS_NOT_SUPPORTED;
    if (SubRectCount == 0 || SubRectCount > RTL_NUMBER_OF(Buffer.SubRects) || PresentArgs->pDstSubRects == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlCopyMemory(RenderAllocations, AllocationList, sizeof(RenderAllocations));
    if (VirtualPresent)
    {
        for (Index = DXGK_PRESENT_SOURCE_INDEX; Index <= DXGK_PRESENT_MAX_INDEX; ++Index)
        {
            RenderAllocations[Index].hDeviceSpecificAllocation = AllocationInfo[Index].hDeviceSpecificAllocation;
            RenderAllocations[Index].VirtualAddress = AllocationInfo[Index].AllocationVirtualAddress;
        }
    }
    RenderAllocations[DXGK_PRESENT_SOURCE_INDEX].WriteOperation = 0;
    RenderAllocations[DXGK_PRESENT_DESTINATION_INDEX].WriteOperation = 1;

    RtlZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.Command.OpCode = DXGK_GDIOP_BITBLT;
    Buffer.Command.CommandSize = (UINT)(FIELD_OFFSET(DXGKP_RENDERKM_BITBLT, SubRects) + SubRectCount * sizeof(RECT));
    Buffer.Command.Command.BitBlt.SrcRect = PresentArgs->SrcRect;
    Buffer.Command.Command.BitBlt.DstRect = PresentArgs->DstRect;
    Buffer.Command.Command.BitBlt.SrcAllocationIndex = DXGK_PRESENT_SOURCE_INDEX;
    Buffer.Command.Command.BitBlt.DstAllocationIndex = DXGK_PRESENT_DESTINATION_INDEX;
    Buffer.Command.Command.BitBlt.NumSubRects = SubRectCount;
    Buffer.Command.Command.BitBlt.pSubRects = Buffer.SubRects;
    Buffer.Command.Command.BitBlt.Rop = DXGK_GDIROP_SRCCOPY;
    Buffer.Command.Command.BitBlt.SrcPitch = Entry->GdiSourcePitch;
    Buffer.Command.Command.BitBlt.DstPitch = Entry->GdiDestinationPitch;
    RtlCopyMemory(Buffer.SubRects, PresentArgs->pDstSubRects, SubRectCount * sizeof(RECT));

    if (Ddi == DxgkPresentGdiCommandDdiRenderGdi)
        return DxgkpRenderGdiBitBlt(Adapter, MiniportContext, &Buffer, RenderAllocations, PresentArgs);
    ASSERT(Ddi == DxgkPresentGdiCommandDdiRenderKm);

    RtlZeroMemory(&Render, sizeof(Render));
    Render.pCommand = &Buffer;
    Render.CommandLength = Buffer.Command.CommandSize;
    Render.pDmaBuffer = PresentArgs->pDmaBuffer;
    Render.DmaSize = PresentArgs->DmaSize;
    Render.pDmaBufferPrivateData = PresentArgs->pDmaBufferPrivateData;
    Render.DmaBufferPrivateDataSize = PresentArgs->DmaBufferPrivateDataSize;
    Render.pAllocationList = RenderAllocations;
    Render.AllocationListSize = DXGK_PRESENT_MAX_INDEX + 1;
    Render.pPatchLocationListOut = PresentArgs->pPatchLocationListOut;
    Render.PatchLocationListOutSize = PresentArgs->PatchLocationListOutSize;
    Render.MultipassOffset = PresentArgs->MultipassOffset;
    Render.DmaBufferSegmentId = PresentArgs->DmaBufferSegmentId;
    Render.DmaBufferPhysicalAddress = PresentArgs->DmaBufferPhysicalAddress;

    Status = DXGK_CB_FULL(Adapter, DxgkDdiRenderKm)(MiniportContext, &Render);

    PresentArgs->pDmaBuffer = Render.pDmaBuffer;
    PresentArgs->pDmaBufferPrivateData = Render.pDmaBufferPrivateData;
    PresentArgs->DmaBufferPrivateDataSize = Render.DmaBufferPrivateDataSize;
    PresentArgs->pPatchLocationListOut = Render.pPatchLocationListOut;
    PresentArgs->PatchLocationListOutSize = Render.PatchLocationListOutSize;
    PresentArgs->MultipassOffset = Render.MultipassOffset;
    return Status;
}
/* Passes one present may take before translation is deemed stuck. */
#define DXGKP_PRESENT_MAX_PASSES 64

/*
 * DxgkpPresentAcquireDmaPass
 *
 * Takes a fresh DMA buffer for one DxgkDdiPresent pass and points the present
 * arguments at it.  A present whose sub-rectangles outgrow one buffer is
 * translated over several: the driver returns
 * STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER, the written part is submitted, and
 * the driver is called again with a new buffer and the same rectangles.  Each
 * pass needs its own buffer and private data, a clean patch list and, for a
 * GPU-VA present, the source and destination mapped into that buffer's own
 * virtual backing.  MultipassOffset is left alone: it is the driver's.
 *
 * On failure *OutDmaBuffer may still be set; the caller's cleanup frees it.
 */
static NTSTATUS
DxgkpPresentAcquireDmaPass(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry,
    _In_ BOOLEAN VirtualPresent,
    _In_ CONST DXGK_PRESENT_DMA_GEOMETRY *Geometry,
    _In_ ULONG PrivateDataSize,
    _In_opt_ PDXGKVMM_ALLOCATION SourcePresentBinding,
    _In_opt_ PDXGKVMM_ALLOCATION DestinationPresentBinding,
    _In_opt_ HANDLE SourceDeviceSpecificHandle,
    _In_opt_ HANDLE DestinationDeviceSpecificHandle,
    _In_ PDXGK_ALLOCATIONLIST PresentAllocationList,
    _Out_writes_(DXGK_PRESENT_MAX_INDEX + 1) DXGK_PRESENTALLOCATIONINFO *PresentAllocationInfo,
    _Out_writes_(VIDSCH_INLINE_PATCHES) D3DDDI_PATCHLOCATIONLIST *PatchLocationList,
    _Inout_ DXGKARG_PRESENT *PresentArgs,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer,
    _Out_ PVOID *OutPrivateData,
    _Out_ PBOOLEAN OutOwnsPrivateData)
{
    PDXGKRNL_DMA_BUFFER DmaBuffer = NULL;
    NTSTATUS Status;

    *OutDmaBuffer = NULL;
    *OutPrivateData = NULL;
    *OutOwnsPrivateData = FALSE;

    if (VirtualPresent)
    {
        Status = DxgkAllocateVirtualDmaBufferWithPrivateData(
                     Device,
                     Geometry->DmaBufferSize,
                     Geometry->DmaBufferSegmentSet,
                     PrivateDataSize,
                     &DmaBuffer);
    }
    else
    {
        Status = DxgkAllocateDmaBufferInSegmentSetWithPrivateData(
                     Adapter,
                     Geometry->DmaBufferSize,
                     Geometry->DmaBufferSegmentSet,
                     PrivateDataSize,
                     &DmaBuffer);
    }
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpExecuteFullPresent: DMA buffer alloc failed\n");
        return Status;
    }

    *OutDmaBuffer = DmaBuffer;
    *OutPrivateData = DmaBuffer->PrivateData;
    *OutOwnsPrivateData = DmaBuffer->PrivateData != NULL;
    Status = DxgkPresentDmaCoreInitializePrivateData(
                 DmaBuffer->PrivateData,
                 PrivateDataSize);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(PatchLocationList,
                  sizeof(D3DDDI_PATCHLOCATIONLIST) * VIDSCH_INLINE_PATCHES);

    PresentArgs->pDmaBuffer            = DmaBuffer->VirtualAddress;
    PresentArgs->DmaSize               = Geometry->DmaBufferSize;
    PresentArgs->pDmaBufferPrivateData = DmaBuffer->PrivateData;
    PresentArgs->DmaBufferPrivateDataSize = PrivateDataSize;
    PresentArgs->pAllocationList       = PresentAllocationList;
    PresentArgs->pPatchLocationListOut = PatchLocationList;
    PresentArgs->PatchLocationListOutSize = Geometry->PatchLocationListSize;
    PresentArgs->DmaBufferSegmentId    = DmaBuffer->SegmentId;
    PresentArgs->DmaBufferPhysicalAddress = DmaBuffer->SegmentAddress;

    if (VirtualPresent)
    {
        RtlZeroMemory(PresentAllocationInfo,
                      sizeof(DXGK_PRESENTALLOCATIONINFO) * (DXGK_PRESENT_MAX_INDEX + 1));
        PresentAllocationInfo[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = SourceDeviceSpecificHandle;
        PresentAllocationInfo[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = DestinationDeviceSpecificHandle;
        if (SourcePresentBinding != NULL)
        {
            Status = DxgkVidMmMapVirtualPresentAllocation(DmaBuffer->VirtualBacking, SourcePresentBinding, Entry->SourceAllocation, (HANDLE)(ULONG_PTR)Entry->hSource, Entry->hSource == Entry->hDestination, &PresentAllocationInfo[DXGK_PRESENT_SOURCE_INDEX].AllocationVirtualAddress);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (DestinationPresentBinding == SourcePresentBinding)
        {
            PresentAllocationInfo[DXGK_PRESENT_DESTINATION_INDEX].AllocationVirtualAddress = PresentAllocationInfo[DXGK_PRESENT_SOURCE_INDEX].AllocationVirtualAddress;
        }
        else if (DestinationPresentBinding != NULL)
        {
            Status = DxgkVidMmMapVirtualPresentAllocation(DmaBuffer->VirtualBacking, DestinationPresentBinding, Entry->DestinationAllocation, (HANDLE)(ULONG_PTR)Entry->hDestination, TRUE, &PresentAllocationInfo[DXGK_PRESENT_DESTINATION_INDEX].AllocationVirtualAddress);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        if (Entry->Type == DxgkPresentTypeFlip)
        {
            PresentAllocationInfo[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress = PresentAllocationList[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress;
            PresentAllocationInfo[DXGK_PRESENT_SOURCE_INDEX].SegmentId = PresentAllocationList[DXGK_PRESENT_SOURCE_INDEX].SegmentId;
        }
        DxgkPresentListCoreBindVirtualAddresses(PresentAllocationList,
                                                Entry->Type == DxgkPresentTypeFlip,
                                                SourcePresentBinding != NULL,
                                                PresentAllocationInfo[DXGK_PRESENT_SOURCE_INDEX].AllocationVirtualAddress,
                                                DestinationPresentBinding != NULL,
                                                PresentAllocationInfo[DXGK_PRESENT_DESTINATION_INDEX].AllocationVirtualAddress);
        PresentArgs->pPatchLocationListOut = NULL;
        PresentArgs->PatchLocationListOutSize = 0;
        PresentArgs->DmaBufferGpuVirtualAddress = DmaBuffer->GpuVirtualAddress;
        PresentArgs->pAllocationInfo = PresentAllocationInfo;
    }
    if (VirtualPresent)
        ASSERT(PresentArgs->pAllocationInfo == PresentAllocationInfo);
    else
        ASSERT(PresentArgs->pAllocationList == PresentAllocationList);
    ASSERT(PresentAllocationList[0].hDeviceSpecificAllocation == NULL);
    ASSERT(PresentAllocationList[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation == SourceDeviceSpecificHandle);
    ASSERT(PresentAllocationList[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation == DestinationDeviceSpecificHandle);
    return STATUS_SUCCESS;
}

/* ========================================================================
 * DxgkpExecuteFullPresent  (private)
 *
 * Executes a present on a full WDDM adapter by calling DxgkDdiPresent
 * on the miniport.  The miniport builds a DMA packet for the GPU
 * scheduler.
 *
 * The miniport builds a command into an owned DMA buffer; dxgkrnl patches it,
 * selects a metadata-declared engine, and submits it through VidSch (or the
 * tracked direct fallback when VidSch is unavailable).
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
static NTSTATUS
DxgkpExecuteFullPresentMeasured(
    _In_ PDXGKRNL_ADAPTER        Adapter,
    _In_ PDXGKRNL_PRESENT_ENTRY  Entry,
    _Inout_opt_ DXGK_PRESENT_DISPATCH *Dispatch)
{
    DXGKARG_PRESENT PresentArgs;
    PDXGK_ALLOCATIONLIST PresentAllocationList = NULL;
    DXGK_PRESENTALLOCATIONINFO PresentAllocationInfo[DXGK_PRESENT_MAX_INDEX + 1];
    PDXGKVMM_ALLOCATION SourcePresentBinding = NULL;
    PDXGKVMM_ALLOCATION DestinationPresentBinding = NULL;
    BOOLEAN VirtualPresent;
    D3DDDI_PATCHLOCATIONLIST PatchLocationList[VIDSCH_INLINE_PATCHES];
    DXGK_PRESENT_DMA_GEOMETRY DmaGeometry;
    RECT DstSubRect;
    HANDLE SourceDeviceSpecificHandle = NULL;
    HANDLE DestinationDeviceSpecificHandle = NULL;
    PDXGKVMM_ALLOCATION PresentBindingReferences[2];
    PDXGKVMM_ALLOCATION SubmissionAllocations[2];
    BOOLEAN SubmissionAllocationCpuDirty[2];
    BOOLEAN SubmissionWrites[2] = {0};
    UINT PresentBindingReferenceCount = 0;
    UINT SubmissionAllocationCount = 0;
    PDXGKRNL_DEVICE Device = NULL;
    PDXGKRNL_CONTEXT Context;
    HANDLE MiniportDeviceHandle;
    HANDLE MiniportContextHandle;
    HANDLE MiniportPresentContext;
    PDXGKRNL_DMA_BUFFER DmaBuffer = NULL;
    DXGKRNL_TRACK_DMA_ARGS TrackArgs;
    PVOID DmaBufferPrivateData = NULL;
    ULONG DmaBufferPrivateDataSize = 0;
    BOOLEAN DmaBufferOwnsPrivateData = FALSE;
    SIZE_T PresentAllocationListBytes = 0;
    ULONG SubmissionFenceId = 0;
    UINT DmaBytesUsed = 0;
    BOOLEAN PresentBindingsTracked = FALSE;
    UINT PresentPass;
    BOOLEAN RefreshSharedPrimaryOnRetire = FALSE;
    ULONGLONG BackpressureDeadline = 0;
    ULONG PresentNode;
    ULONG PresentEngine;
    LONG PresentPriority;
    LONG TraceSeq;
    NTSTATUS Status;
    BOOLEAN Handled;
    BOOLEAN KmdTransaction = FALSE;

    Device = Entry->Device;
    if (Device == NULL || Device->Adapter != Adapter)
    {
        DXGKRNL_WARN("DxgkpExecuteFullPresent: invalid referenced device %p\n", Device);
        Status = STATUS_INVALID_HANDLE;
        goto PresentCleanup;
    }
    if (InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE)
    {
        Status = STATUS_DEVICE_REMOVED;
        goto PresentCleanup;
    }
    Status = DxgkpWaitForPresentWrites(Entry, FALSE);
    if (!NT_SUCCESS(Status))
        goto PresentCleanup;
    /*
     * A miniport that implements DxgkDdiPresent copies on the GPU; only a
     * display-only miniport, which has no present DDI at all, needs the port
     * driver to do it.
     *
     * DxgkpExecuteCpuPresent claims any full-region blit whose source can be
     * mapped -- and it maps the source itself when there is no mapping yet --
     * which is every windowed present.  Running it before the DDI check put a
     * whole-surface RtlCopyMemory on the per-frame path of adapters that can
     * blit on the GPU, and that copy, not the GPU, set the frame rate.
     */
    if (DXGK_CB_FULL(Adapter, DxgkDdiPresent) == NULL)
    {
        Status = DxgkpExecuteCpuPresent(Adapter, Entry, &Handled);
        if (Handled)
            goto PresentCleanup;

        DXGKRNL_TRACE("DxgkpExecuteFullPresent: no DxgkDdiPresent DDI\n");
        Status = STATUS_NOT_SUPPORTED;
        goto PresentCleanup;
    }

    RtlZeroMemory(&PresentArgs, sizeof(PresentArgs));
    RtlZeroMemory(PresentBindingReferences, sizeof(PresentBindingReferences));
    RtlZeroMemory(SubmissionAllocations, sizeof(SubmissionAllocations));
    RtlZeroMemory(SubmissionAllocationCpuDirty,
                  sizeof(SubmissionAllocationCpuDirty));

    MiniportDeviceHandle = Device->hMiniportDevice;
    if (MiniportDeviceHandle == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
        goto PresentCleanup;
    }
    MiniportContextHandle = NULL;
    Context = Entry->Context;
    VirtualPresent = Context != NULL && Context->VirtualAddressing;
    PresentEngine = 0;
    PresentPriority = 0;
    if (Context != NULL)
    {
        if (Context->Device != Device || Context->hMiniportContext == NULL || Context->NodeOrdinal >= Adapter->NodeCount)
        {
            Status = STATUS_INVALID_HANDLE;
            goto PresentCleanup;
        }
        MiniportPresentContext = Context->hMiniportContext;
        MiniportContextHandle = Context->hMiniportContext;
        PresentNode = Context->NodeOrdinal;
        PresentEngine = DxgkpFirstEngineOrdinal(Context->EngineAffinity);
        PresentPriority = Context->SchedulingPriority;
    }
    else
    {
        if (Adapter->SchedulingCaps.MultiEngineAware)
        {
            Status = STATUS_INVALID_HANDLE;
            goto PresentCleanup;
        }
        MiniportPresentContext = MiniportDeviceHandle;
        Status = DxgkpSelectPresentNode(Adapter, Entry->Type, &PresentNode);
        if (!NT_SUCCESS(Status))
            goto PresentCleanup;
    }

    if (Context != NULL)
    {
        Status = DxgkPresentDmaCoreSelectGeometry(
                     TRUE,
                     Context->ContextInfo.DmaBufferSize,
                     Context->ContextInfo.DmaBufferSegmentSet,
                     Context->ContextInfo.DmaBufferPrivateDataSize,
                     Context->ContextInfo.AllocationListSize,
                     Context->ContextInfo.PatchLocationListSize,
                     VIDSCH_INLINE_PATCHES,
                     &DmaGeometry);
    }
    else if (Device->LegacyDeviceInfoValid)
    {
        Status = DxgkPresentDmaCoreSelectGeometry(
                     TRUE,
                     Device->LegacyDeviceInfo.DmaBufferSize,
                     Device->LegacyDeviceInfo.DmaBufferSegmentSet,
                     Device->LegacyDeviceInfo.DmaBufferPrivateDataSize,
                     Device->LegacyDeviceInfo.AllocationListSize,
                     Device->LegacyDeviceInfo.PatchLocationListSize,
                     VIDSCH_INLINE_PATCHES,
                     &DmaGeometry);
    }
    else
    {
        Status = DxgkPresentDmaCoreSelectGeometry(
                     FALSE,
                     0,
                     0,
                     0,
                     0,
                     0,
                     VIDSCH_INLINE_PATCHES,
                     &DmaGeometry);
    }
    if (!NT_SUCCESS(Status))
        goto PresentCleanup;

    if (Entry->hSource != 0 && (Entry->SourceAllocation == NULL || Entry->SourceAllocation->MiniportHandle == NULL))
    {
        Status = STATUS_NOT_SUPPORTED;
        goto PresentCleanup;
    }
    if (Entry->hDestination != 0 && (Entry->DestinationAllocation == NULL || Entry->DestinationAllocation->MiniportHandle == NULL))
    {
        Status = STATUS_NOT_SUPPORTED;
        goto PresentCleanup;
    }


    Status = DxgkpRefreshSharedPrimaryScanout(Adapter, Entry, &Handled);
    if (Handled)
    {
        if (!NT_SUCCESS(Status))
        {
            DXGKRNL_WARN("DxgkpExecuteFullPresent: shared-primary refresh "
                         "failed 0x%08lX\n",
                         Status);
        }

        goto PresentCleanup;
    }

    Status = DxgkPresentDmaCoreAllocationListBytes(
                 DmaGeometry.AllocationListSize,
                 sizeof(PresentAllocationList[0]),
                 &PresentAllocationListBytes);
    if (!NT_SUCCESS(Status))
        goto PresentCleanup;
    PresentAllocationList = ExAllocatePoolWithTag(
                                NonPagedPool,
                                PresentAllocationListBytes,
                                TAG_DXGK_PRESENT);
    if (PresentAllocationList == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto PresentCleanup;
    }
    Status = DxgkPresentDmaCoreInitializeAllocationList(
                 PresentAllocationList,
                 PresentAllocationListBytes);
    if (!NT_SUCCESS(Status))
        goto PresentCleanup;

    /*
     * Present uses an allocation list where slot 0 is always reserved.
     * Source and destination miniport handles live in slots 1 and 2.
     */
    if (Entry->hSource != 0)
    {
        /* A CDD entry carries persistent bindings (see
         * DxgkpEnsureCddPresentBindings); GPUVA Present maps them once and
         * keeps the mapping on the pooled DMA backing instead of opening,
         * mapping, invalidating and closing a fresh binding every frame. */
        if (Entry->SourceOpenBindingReference != NULL)
        {
            SourceDeviceSpecificHandle = Entry->SourceOpenBindingHandle;
            SourcePresentBinding = Entry->SourceOpenBindingReference;
        }
        else
        {
            BOOLEAN ReadOnly = Entry->hDestination == 0 || Entry->hDestination != Entry->hSource;

            Status = DxgkVidMmCreatePresentBinding(Device, Entry->SourceAllocation, ReadOnly, FALSE, &SourceDeviceSpecificHandle, &PresentBindingReferences[PresentBindingReferenceCount]);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkpExecuteFullPresent: invalid hSource=0x%X\n",
                             Entry->hSource);
                goto PresentCleanup;
            }
            SourcePresentBinding = PresentBindingReferences[PresentBindingReferenceCount++];
        }

        Status = DxgkVidMmAcquireSubmissionResidencyPinEx(
                     Entry->SourceAllocation,
                     Adapter,
                     &PresentAllocationList[DXGK_PRESENT_SOURCE_INDEX],
                     !Entry->SourceGpuOnly);
        if (!NT_SUCCESS(Status))
            goto PresentCleanup;
        PresentAllocationList[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = SourceDeviceSpecificHandle;
        SubmissionAllocations[SubmissionAllocationCount] =
            Entry->SourceAllocation;
        SubmissionAllocationCpuDirty[SubmissionAllocationCount] = !Entry->SourceGpuOnly;
        SubmissionWrites[SubmissionAllocationCount] = Entry->hDestination && Entry->DestinationAllocation == Entry->SourceAllocation;
        SubmissionAllocationCount++;
    }

    if (Entry->hDestination != 0)
    {
        if (Entry->hDestination == Entry->hSource &&
            SourceDeviceSpecificHandle != NULL)
        {
            DestinationDeviceSpecificHandle = SourceDeviceSpecificHandle;
            DestinationPresentBinding = SourcePresentBinding;
        }
        else if (Entry->DestinationOpenBindingReference != NULL)
        {
            DestinationDeviceSpecificHandle = Entry->DestinationOpenBindingHandle;
            DestinationPresentBinding = Entry->DestinationOpenBindingReference;
        }
        else
        {
            Status = DxgkVidMmCreatePresentBinding(Device, Entry->DestinationAllocation, FALSE, FALSE, &DestinationDeviceSpecificHandle, &PresentBindingReferences[PresentBindingReferenceCount]);
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkpExecuteFullPresent: invalid hDestination=0x%X\n",
                             Entry->hDestination);
                goto PresentCleanup;
            }
            DestinationPresentBinding = PresentBindingReferences[PresentBindingReferenceCount++];
        }

        if (Entry->DestinationAllocation != Entry->SourceAllocation)
        {
            Status = DxgkVidMmAcquireSubmissionResidencyPinEx(
                         Entry->DestinationAllocation,
                         Adapter,
                         &PresentAllocationList[DXGK_PRESENT_DESTINATION_INDEX],
                         FALSE);
            if (!NT_SUCCESS(Status))
                goto PresentCleanup;
            SubmissionAllocations[SubmissionAllocationCount] =
                Entry->DestinationAllocation;
            SubmissionAllocationCpuDirty[SubmissionAllocationCount] = FALSE;
            SubmissionWrites[SubmissionAllocationCount] = TRUE;
            SubmissionAllocationCount++;
        }
        else
        {
            DxgkpFillPresentAllocationListEntry(
                Entry->DestinationAllocation,
                &PresentAllocationList[DXGK_PRESENT_DESTINATION_INDEX]);
        }
        PresentAllocationList[DXGK_PRESENT_DESTINATION_INDEX].hDeviceSpecificAllocation = DestinationDeviceSpecificHandle;
        PresentAllocationList[DXGK_PRESENT_DESTINATION_INDEX].WriteOperation = 1;

    }

    TraceSeq = InterlockedIncrement(&g_PresentOpenTraceCount);
    if (DxgkpShouldTraceOrdinal(TraceSeq))
    {
        DXGKRNL_TRACE("DxgkpExecuteFullPresent: seq=%ld PresentId=%llu srcAlloc=0x%X "
                      "srcOpen=%p dstAlloc=0x%X dstOpen=%p type=%u rect=(%ld,%ld)-(%ld,%ld)\n",
                      TraceSeq,
                      Entry->PresentId,
                      Entry->hSource,
                      SourceDeviceSpecificHandle,
                      Entry->hDestination,
                      DestinationDeviceSpecificHandle,
                      Entry->Type,
                      Entry->DstRect.left,
                      Entry->DstRect.top,
                      Entry->DstRect.right,
                      Entry->DstRect.bottom);
    }

    DmaBufferPrivateDataSize = DmaGeometry.DmaBufferPrivateDataSize;
    if (Entry->DstSubRectCount == 0)
        DstSubRect = Entry->DstRect;

    PresentArgs.MultipassOffset       = 0;
    PresentArgs.Reserved              = 0;
    PresentArgs.NumSrcAllocations     = (SourceDeviceSpecificHandle != NULL) ? 1 : 0;
    PresentArgs.NumDstAllocations     = (DestinationDeviceSpecificHandle != NULL) ? 1 : 0;
    PresentArgs.PrivateDriverDataSize = 0;
    PresentArgs.pPrivateDriverData    = NULL;

    Status = DxgkpPresentAcquireDmaPass(Adapter, Device, Entry, VirtualPresent,
                                        &DmaGeometry, DmaBufferPrivateDataSize,
                                        SourcePresentBinding, DestinationPresentBinding,
                                        SourceDeviceSpecificHandle, DestinationDeviceSpecificHandle,
                                        PresentAllocationList, PresentAllocationInfo,
                                        PatchLocationList, &PresentArgs,
                                        &DmaBuffer, &DmaBufferPrivateData,
                                        &DmaBufferOwnsPrivateData);
    if (!NT_SUCCESS(Status))
        goto PresentCleanup;

    /* Source and destination rectangles. */
    PresentArgs.SrcRect      = Entry->SrcRect;
    PresentArgs.DstRect      = Entry->DstRect;
    PresentArgs.SubRectCnt   = Entry->DstSubRectCount != 0
                                   ? Entry->DstSubRectCount
                                   : 1;
    PresentArgs.pDstSubRects = Entry->DstSubRectCount != 0
                                   ? Entry->DstSubRects
                                   : &DstSubRect;

    /* Map the present type to miniport flags. */
    PresentArgs.Flags.Value = 0;
    switch (Entry->Type)
    {
        case DxgkPresentTypeBlt:
            PresentArgs.Flags.Blt = 1;
            break;
        case DxgkPresentTypeFlip:
            PresentArgs.Flags.Flip = 1;
            break;
        case DxgkPresentTypeColorFill:
            PresentArgs.Flags.ColorFill = 1;
            break;
        case DxgkPresentTypeGdiBitBlt:
            break;
    }

    PresentArgs.Color           = Entry->Color;
    PresentArgs.FlipInterval    = Entry->FlipInterval;

    /*
     * DMA backing creation may flush GPU page tables.  A preceding present's
     * retirement can own PageTableFlushMutex while it enters the miniport to
     * tear that backing down, so holding KmdTransactionMutex during backing
     * creation inverts those two locks.  Prepare every allocation and GPUVA
     * mapping first, then take the adapter transaction only for the native
     * Present/Patch/Submit sequence.  This also keeps the transaction clear
     * of the synchronous CDD retirement wait performed by our caller.
     */
    if (!DxgkBeginKmdTransaction(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
        goto PresentCleanup;
    }
    KmdTransaction = TRUE;
    if (InterlockedCompareExchange(&Device->ExecutionState, 0, 0) !=
        D3DKMT_DEVICEEXECUTION_ACTIVE)
    {
        Status = STATUS_DEVICE_REMOVED;
        goto PresentCleanup;
    }
    /*
     * Sub-rectangles can need more DMA than one buffer holds.  The driver then
     * returns STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER; the part it wrote is
     * submitted as plain present work, a new buffer is taken, and the driver
     * is called again with the same rectangles, resuming from the
     * MultipassOffset it recorded.  Only the final pass carries the present's
     * completion -- its id, device work and scanout retirement -- through
     * the submission below, so the present completes once.
     */
    for (PresentPass = 0;; ++PresentPass)
    {
        UINT PreviousOffset = PresentArgs.MultipassOffset;
        ULONG_PTR PassStart;
        ULONG_PTR PassNext;
        UINT PassBytes;
        UINT PassPatches = 0;
        UINT PassPatch;

        if (!DxgkAcquireKmdCall(Adapter))
        {
            Status = STATUS_DELETE_PENDING;
            goto PresentCleanup;
        }
        if (Entry->Type == DxgkPresentTypeGdiBitBlt)
            Status = DxgkpRenderKmBitBlt(Adapter, MiniportPresentContext, Entry, VirtualPresent,
                                         PresentAllocationList, PresentAllocationInfo, &PresentArgs);
        else
            Status = DXGK_CB_FULL(Adapter, DxgkDdiPresent)(MiniportPresentContext, &PresentArgs);
        DxgkReleaseKmdCall(Adapter);
        if (Status != STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER)
            break;

        /* ---- A partial pass: check what the driver wrote ---- */
        if (!DxgkMeasureDmaPrivateData(DmaBufferPrivateData,
                                       DmaBufferPrivateDataSize,
                                       PresentArgs.pDmaBufferPrivateData,
                                       PresentArgs.DmaBufferPrivateDataSize,
                                       &DmaBuffer->PrivateDataUsed))
        {
            Status = STATUS_INVALID_PARAMETER;
            goto PresentCleanup;
        }
        PassStart = (ULONG_PTR)DmaBuffer->VirtualAddress;
        PassNext = (ULONG_PTR)PresentArgs.pDmaBuffer;
        if (PresentArgs.pDmaBuffer == NULL || PassNext < PassStart ||
            PassNext - PassStart > DmaBuffer->Capacity)
        {
            Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
            goto PresentCleanup;
        }
        PassBytes = (UINT)(PassNext - PassStart);
        if (PresentArgs.pPatchLocationListOut != NULL)
        {
            ULONG_PTR PatchStart = (ULONG_PTR)PatchLocationList;
            ULONG_PTR PatchNext = (ULONG_PTR)PresentArgs.pPatchLocationListOut;
            SIZE_T PatchBytes = (SIZE_T)DmaGeometry.PatchLocationListSize *
                                sizeof(PatchLocationList[0]);

            if (PatchNext < PatchStart || PatchNext - PatchStart > PatchBytes ||
                ((PatchNext - PatchStart) % sizeof(PatchLocationList[0])) != 0)
            {
                Status = STATUS_INVALID_PARAMETER;
                goto PresentCleanup;
            }
            PassPatches = (UINT)((PatchNext - PatchStart) / sizeof(PatchLocationList[0]));
        }
        for (PassPatch = 0; PassPatch < PassPatches; ++PassPatch)
        {
            UINT AllocationIndex = PatchLocationList[PassPatch].AllocationIndex;

            if (AllocationIndex > DXGK_PRESENT_MAX_INDEX ||
                (AllocationIndex == DXGK_PRESENT_SOURCE_INDEX &&
                 SourceDeviceSpecificHandle == NULL) ||
                (AllocationIndex == DXGK_PRESENT_DESTINATION_INDEX &&
                 DestinationDeviceSpecificHandle == NULL))
            {
                Status = STATUS_INVALID_PARAMETER;
                goto PresentCleanup;
            }
        }

        /* A pass that wrote nothing and recorded no progress would ask for
         * the same buffer forever; so would a list that never ends. */
        if ((PassBytes == 0 && PresentArgs.MultipassOffset == PreviousOffset) ||
            PresentPass + 1 >= DXGKP_PRESENT_MAX_PASSES)
        {
            DXGKRNL_WARN("DxgkpExecuteFullPresent: multipass present stalled at "
                         "pass %u (offset %u, %u bytes)\n",
                         PresentPass, PresentArgs.MultipassOffset, PassBytes);
            Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
            goto PresentCleanup;
        }

        /* ---- Submit it as plain present work ---- */
        if (PassBytes != 0 || DmaBuffer->PrivateDataUsed != 0)
        {
            DXGKRNL_TRACK_DMA_ARGS PassTrack;
            DXGK_SUBMITCOMMANDFLAGS PassFlags;
            ULONG PassFence = 0;

            DmaBuffer->SubmissionStartOffset = 0;
            DmaBuffer->SubmissionEndOffset = PassBytes;
            PassFlags.Value = 0;
            PassFlags.Present = Entry->Type != DxgkPresentTypeGdiBitBlt;

            RtlZeroMemory(&PassTrack, sizeof(PassTrack));
            PassTrack.Device = Device;
            PassTrack.Context = Context;
            PassTrack.QueuedPresent = TRUE;
            PassTrack.PresentBindingReferences = PresentBindingReferences;
            PassTrack.PresentBindingReferenceCount = PresentBindingReferenceCount;
            PassTrack.AllocationReferences = SubmissionAllocations;
            PassTrack.AllocationReferenceCount = SubmissionAllocationCount;
            PassTrack.AllocationCpuDirty = SubmissionAllocationCpuDirty;
            PassTrack.AllocationWriteOperations = VirtualPresent ? SubmissionWrites : NULL;
RetryPassSubmit:
            Status = VidSchSubmitCommandTracked(Adapter, PresentNode, PresentEngine, DmaBuffer, DmaBufferPrivateData, DmaBufferPrivateDataSize, PresentAllocationList, DXGK_PRESENT_MAX_INDEX + 1, PatchLocationList, PassPatches, Adapter->SchedulingCaps.MultiEngineAware ? NULL : MiniportDeviceHandle, Adapter->SchedulingCaps.MultiEngineAware ? MiniportContextHandle : NULL, PresentPriority, &PassTrack, PassFlags.Value, Entry->VidPnSourceId, &PassFence);
            if (Status == STATUS_RETRY && Context != NULL)
            {
                if (BackpressureDeadline == 0)
                {
                    BackpressureDeadline =
                        KeQueryInterruptTime() +
                        (ULONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS * 10000ULL;
                }
                Status = DxgkYieldKmdTransactionForContextRoom(
                             Adapter, Context, DxgkContextOrderRoomPresent, BackpressureDeadline, &KmdTransaction);
                if (!NT_SUCCESS(Status))
                    goto PresentCleanup;
                if (InterlockedCompareExchange(&Device->ExecutionState, 0, 0) !=
                        D3DKMT_DEVICEEXECUTION_ACTIVE ||
                    InterlockedCompareExchange(&Context->Destroying, 0, 0) != 0)
                {
                    Status = STATUS_DEVICE_REMOVED;
                    goto PresentCleanup;
                }
                goto RetryPassSubmit;
            }
            /* An adapter with no scheduler yet takes each pass directly,
             * as it takes the final one. */
            if (Status == STATUS_DEVICE_NOT_READY && !VirtualPresent &&
                Adapter->VidSchContext == NULL)
            {
                Status = DxgkpPresentSubmitDirect(Adapter, DmaBuffer, DmaBufferPrivateData, DmaBufferPrivateDataSize,
                                                  PresentAllocationList, PatchLocationList, PassPatches,
                                                  MiniportDeviceHandle, MiniportContextHandle,
                                                  PresentNode, PresentEngine, PassFlags,
                                                  Entry->VidPnSourceId, D3DDDI_FLIPINTERVAL_IMMEDIATE,
                                                  &PassTrack, &PassFence);
            }
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkpExecuteFullPresent: partial pass %u not "
                             "submitted 0x%08lX\n", PresentPass, Status);
                goto PresentCleanup;
            }
            /* The submission owns this buffer and its private data now, and
             * holds its own binding references; cleanup must only drop
             * ours, never destroy a binding the partial still uses. */
            PresentBindingsTracked = TRUE;
        }
        else
        {
            DxgkFreeDmaBuffer(DmaBuffer);
        }
        DmaBuffer = NULL;
        DmaBufferPrivateData = NULL;
        DmaBufferOwnsPrivateData = FALSE;

        Status = DxgkpPresentAcquireDmaPass(Adapter, Device, Entry, VirtualPresent,
                                            &DmaGeometry, DmaBufferPrivateDataSize,
                                            SourcePresentBinding, DestinationPresentBinding,
                                            SourceDeviceSpecificHandle, DestinationDeviceSpecificHandle,
                                            PresentAllocationList, PresentAllocationInfo,
                                            PatchLocationList, &PresentArgs,
                                            &DmaBuffer, &DmaBufferPrivateData,
                                            &DmaBufferOwnsPrivateData);
        if (!NT_SUCCESS(Status))
            goto PresentCleanup;
    }

    /* The miniport no longer recognises the device-specific handles of the
     * persistent CDD bindings (seen as INVALID_ALLOCATION_USAGE after an
     * adapter reset): rebuild them on the next Present instead of failing
     * every frame from here on. */
    if ((Status == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE ||
         Status == STATUS_GRAPHICS_INVALID_ALLOCATION_HANDLE ||
         Status == STATUS_GRAPHICS_ALLOCATION_CLOSED ||
         Status == STATUS_GRAPHICS_INVALID_ALLOCATION_INSTANCE ||
         Status == STATUS_GRAPHICS_WRONG_ALLOCATION_DEVICE ||
         Status == STATUS_GRAPHICS_ADAPTER_WAS_RESET) &&
        (Entry->SourceOpenBindingReference != NULL ||
         Entry->DestinationOpenBindingReference != NULL))
    {
        if (InterlockedExchange(&Adapter->CddBindingsStale, 1) == 0)
            DXGKRNL_WARN("DxgkpExecuteFullPresent: miniport rejected the CDD present bindings 0x%08lX; rebuilding\n",
                         Status);
    }

    if (NT_SUCCESS(Status) &&
        !DxgkMeasureDmaPrivateData(DmaBufferPrivateData,
                                   DmaBufferPrivateDataSize,
                                   PresentArgs.pDmaBufferPrivateData,
                                   PresentArgs.DmaBufferPrivateDataSize,
                                   &DmaBuffer->PrivateDataUsed))
    {
        DXGKRNL_WARN("DxgkpExecuteFullPresent: private data outside the buffer "
                     "%p/%lu -> %p/%u\n",
                     DmaBufferPrivateData, DmaBufferPrivateDataSize,
                     PresentArgs.pDmaBufferPrivateData,
                     PresentArgs.DmaBufferPrivateDataSize);
        Status = STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(Status))
    {
        ULONG_PTR DmaBufferStart = (ULONG_PTR)DmaBuffer->VirtualAddress;
        ULONG_PTR DmaBufferNext = (ULONG_PTR)PresentArgs.pDmaBuffer;

        if (PresentArgs.pDmaBuffer == NULL ||
            DmaBufferNext < DmaBufferStart ||
            DmaBufferNext - DmaBufferStart > DmaBuffer->Capacity)
        {
            Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
        }
        else if (DmaBufferNext != DmaBufferStart &&
                 (DxgkPagingNoteBuffer(100 + (VirtualPresent ? 1 : 0), PresentNode, (ULONG)(DmaBufferNext - DmaBufferStart), DmaBuffer->VirtualAddress),
                  DxgkPagingNoteBuffer(102, PresentNode, DmaBufferPrivateDataSize, DmaBufferPrivateData), FALSE))
        {
            /* not reached: the note is recorded for the fault-time dump */
        }
        else
        {
            DmaBytesUsed = (UINT)(DmaBufferNext - DmaBufferStart);
        }
    }
    if (NT_SUCCESS(Status) && DmaBytesUsed != 0)
    {
    }
    if (NT_SUCCESS(Status) &&
        (VirtualPresent ? DXGK_CB_FULL(Adapter, DxgkDdiSubmitCommandVirtual) == NULL :
                          DXGK_CB_FULL(Adapter, DxgkDdiSubmitCommand) == NULL))
        Status = STATUS_NOT_SUPPORTED;
    if (NT_SUCCESS(Status))
    {
        DmaBuffer->SubmissionStartOffset = 0;
        DmaBuffer->SubmissionEndOffset = DmaBytesUsed;
        if (Entry->SourceIsSharedShadow)
        {
            static LONG VisibilityDmaCount;
            if (InterlockedIncrement(&VisibilityDmaCount) <= 3)
                DxgkpVidMmFlushCpuCache(DmaBuffer->VirtualAddress, DmaBytesUsed);
        }
    }

    if (NT_SUCCESS(Status) && DmaBytesUsed > 0)
    {
        DXGK_SUBMITCOMMANDFLAGS SubmitFlags;
        ULONG VidSchFence = 0;
        UINT PatchEntries;
        UINT PatchIndex;
        DXGK_PRESENT_SCANOUT_RETIRE_POLICY
            ScanoutRetirePolicy;
        BOOLEAN TrackSourceScanout;
        BOOLEAN TrackRefresh;

        PatchEntries = 0;
        if (PresentArgs.pPatchLocationListOut != NULL)
        {
            ULONG_PTR PatchListStart = (ULONG_PTR)PatchLocationList;
            ULONG_PTR PatchListNext =
                (ULONG_PTR)PresentArgs.pPatchLocationListOut;
            SIZE_T PatchBytes =
                (SIZE_T)DmaGeometry.PatchLocationListSize *
                sizeof(PatchLocationList[0]);

            if (PatchListNext < PatchListStart ||
                PatchListNext - PatchListStart > PatchBytes ||
                ((PatchListNext - PatchListStart) %
                    sizeof(PatchLocationList[0])) != 0)
            {
                Status = STATUS_INVALID_PARAMETER;
                goto PresentSubmissionDone;
            }
            PatchEntries = (UINT)((PatchListNext - PatchListStart) /
                                  sizeof(PatchLocationList[0]));
        }
        for (PatchIndex = 0; PatchIndex < PatchEntries; ++PatchIndex)
        {
            UINT AllocationIndex =
                PatchLocationList[PatchIndex].AllocationIndex;

            if (AllocationIndex > DXGK_PRESENT_MAX_INDEX ||
                (AllocationIndex == DXGK_PRESENT_SOURCE_INDEX &&
                 SourceDeviceSpecificHandle == NULL) ||
                (AllocationIndex == DXGK_PRESENT_DESTINATION_INDEX &&
                 DestinationDeviceSpecificHandle == NULL))
            {
                DXGKRNL_WARN("DxgkpExecuteFullPresent: patch %u allocation %u "
                             "source=%p destination=%p\n",
                             PatchIndex, AllocationIndex,
                             SourceDeviceSpecificHandle, DestinationDeviceSpecificHandle);
                Status = STATUS_INVALID_PARAMETER;
                goto PresentSubmissionDone;
            }
        }

        SubmitFlags.Value = 0;
        SubmitFlags.Present = Entry->Type != DxgkPresentTypeGdiBitBlt;
        if (Entry->Type == DxgkPresentTypeFlip)
            SubmitFlags.Flip = 1;
        Status = DxgkPresentCoreEvaluateScanoutRetirement(
                     Entry->Type == DxgkPresentTypeFlip,
                     Entry->Type == DxgkPresentTypeBlt ||
                         Entry->Type == DxgkPresentTypeColorFill ||
                         Entry->Type == DxgkPresentTypeGdiBitBlt,
                     Entry->hSource != 0,
                     Entry->hDestination != 0,
                     Entry->DestinationIsSharedPrimary,
                     &ScanoutRetirePolicy);
        if (!NT_SUCCESS(Status))
            goto PresentSubmissionDone;
        TrackRefresh =
            ScanoutRetirePolicy.RefreshSharedPrimary;
        TrackSourceScanout =
            ScanoutRetirePolicy.ProgramSource;

        RtlZeroMemory(&TrackArgs, sizeof(TrackArgs));
        TrackArgs.PresentId = Entry->PresentId;
        TrackArgs.FlipInterval = Entry->FlipInterval;
        TrackArgs.Device = Device;
        TrackArgs.DeviceWork = Entry->DeviceWork;
        TrackArgs.Context = Context;
        TrackArgs.QueuedPresent = TRUE;
        TrackArgs.PresentDispatch = Dispatch;
        TrackArgs.SourceAllocation = Entry->SourceAllocation;
        TrackArgs.RefreshAllocation = TrackRefresh ? Entry->DestinationAllocation : NULL;
        TrackArgs.SourceOpenBindingReference = Entry->SourceOpenBindingReference;
        TrackArgs.DestinationOpenBindingReference = Entry->DestinationOpenBindingReference;
        TrackArgs.SourceAllocationHandle = (HANDLE)(ULONG_PTR)Entry->hSource;
        TrackArgs.RefreshAllocationHandle = TrackRefresh ? (HANDLE)(ULONG_PTR)Entry->hDestination : NULL;
        TrackArgs.RefreshVidPnSourceId = Entry->VidPnSourceId;
        TrackArgs.ScanoutWindow = Entry->Window;
        TrackArgs.CompositorGeneration = Entry->CompositorGeneration;
        TrackArgs.CddPresent = Entry->CddPresent;
        TrackArgs.RefreshDstRect = &Entry->DstRect;
        TrackArgs.SharedSurfaceGeneration = Entry->SharedSurface.Generation;
        TrackArgs.SourceIsSharedPrimary = Entry->SourceIsSharedPrimary;
        TrackArgs.SourceIsSharedShadow = Entry->SourceIsSharedShadow;
        TrackArgs.RefreshIsSharedPrimary = TrackRefresh;
        TrackArgs.ProgramSourceScanoutOnRetire =
            TrackSourceScanout;
        TrackArgs.HoldSharedSurfaceRundown =
            ScanoutRetirePolicy.HoldSharedSurfaceRundown;
        TrackArgs.SourceWidth = Entry->SourceIsSharedShadow ? Entry->SharedSurface.ShadowWidth : Entry->SharedSurface.PrimaryWidth;
        TrackArgs.SourceHeight = Entry->SourceIsSharedShadow ? Entry->SharedSurface.ShadowHeight : Entry->SharedSurface.PrimaryHeight;
        TrackArgs.SourcePitch = Entry->SourceIsSharedShadow ? Entry->SharedSurface.ShadowPitch : 0;
        TrackArgs.RefreshWidth = Entry->SharedSurface.PrimaryWidth;
        TrackArgs.RefreshHeight = Entry->SharedSurface.PrimaryHeight;
        TrackArgs.PresentBindingReferences = PresentBindingReferences;
        TrackArgs.PresentBindingReferenceCount = PresentBindingReferenceCount;
        TrackArgs.AllocationReferences = SubmissionAllocations;
        TrackArgs.AllocationReferenceCount = SubmissionAllocationCount;
        TrackArgs.AllocationCpuDirty = SubmissionAllocationCpuDirty;
        TrackArgs.AllocationWriteOperations = VirtualPresent ? SubmissionWrites : NULL;

RetryTrackedSubmit:
        Status = VidSchSubmitCommandTracked(Adapter, PresentNode, PresentEngine, DmaBuffer, DmaBufferPrivateData, DmaBufferPrivateDataSize, PresentAllocationList, DXGK_PRESENT_MAX_INDEX + 1, PatchLocationList, PatchEntries, Adapter->SchedulingCaps.MultiEngineAware ? NULL : MiniportDeviceHandle, Adapter->SchedulingCaps.MultiEngineAware ? MiniportContextHandle : NULL, PresentPriority, &TrackArgs, SubmitFlags.Value, Entry->VidPnSourceId, &VidSchFence);
        if (Status == STATUS_RETRY && Context != NULL)
        {
            if (BackpressureDeadline == 0)
            {
                BackpressureDeadline =
                    KeQueryInterruptTime() +
                    (ULONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS * 10000ULL;
            }
            Status = DxgkYieldKmdTransactionForContextRoom(
                         Adapter,
                         Context,
                         DxgkContextOrderRoomPresent,
                         BackpressureDeadline,
                         &KmdTransaction);
            if (!NT_SUCCESS(Status))
                goto PresentSubmissionDone;
            if (InterlockedCompareExchange(&Device->ExecutionState, 0, 0) !=
                    D3DKMT_DEVICEEXECUTION_ACTIVE ||
                InterlockedCompareExchange(&Context->Destroying, 0, 0) != 0)
            {
                Status = STATUS_DEVICE_REMOVED;
                goto PresentSubmissionDone;
            }
            goto RetryTrackedSubmit;
        }
        if (NT_SUCCESS(Status))
        {
            if (Dispatch)
            {
                ASSERT(!VidSchFence);
                Dispatch->Admitted = TRUE;
            }
            SubmissionFenceId = VidSchFence;
            Entry->DeviceWork = NULL;
            DmaBuffer = NULL;
            PresentBindingsTracked = TRUE;
            RefreshSharedPrimaryOnRetire = TrackRefresh;
            goto PresentSubmissionDone;
        }

        if (VirtualPresent || !(Status == STATUS_DEVICE_NOT_READY && Adapter->VidSchContext == NULL))
            goto PresentSubmissionDone;

        Status = DxgkpPresentSubmitDirect(Adapter, DmaBuffer, DmaBufferPrivateData, DmaBufferPrivateDataSize,
                                          PresentAllocationList, PatchLocationList, PatchEntries,
                                          MiniportDeviceHandle, MiniportContextHandle,
                                          PresentNode, PresentEngine, SubmitFlags,
                                          Entry->VidPnSourceId, PresentArgs.FlipInterval,
                                          &TrackArgs, &SubmissionFenceId);
        if (!NT_SUCCESS(Status))
            goto PresentSubmissionDone;
        Entry->DeviceWork = NULL;
        DmaBuffer = NULL;
        PresentBindingsTracked = TRUE;
        RefreshSharedPrimaryOnRetire = TrackRefresh;

PresentSubmissionDone:
        if (NT_SUCCESS(Status) && SubmissionFenceId != 0)
        {
            Entry->SubmissionFenceId = SubmissionFenceId;
            Entry->SubmissionNodeOrdinal = PresentNode;
        }
        if (NT_SUCCESS(Status) && RefreshSharedPrimaryOnRetire && SubmissionFenceId)
        {
            TraceSeq = InterlockedIncrement(&g_SharedPrimaryPresentTraceCount);
            if (DxgkpShouldTraceOrdinal(TraceSeq))
                DXGKRNL_TRACE("DxgkpExecuteFullPresent: seq=%ld PresentId=%llu queueing shared-primary refresh on retire fence=%u dst=0x%X src=0x%X rect=(%ld,%ld)-(%ld,%ld)\n", TraceSeq, Entry->PresentId, SubmissionFenceId, Entry->hDestination, Entry->hSource, Entry->DstRect.left, Entry->DstRect.top, Entry->DstRect.right, Entry->DstRect.bottom);
        }
    }

    if (NT_SUCCESS(Status) &&
        !RefreshSharedPrimaryOnRetire &&
        (Entry->Type == DxgkPresentTypeBlt ||
         Entry->Type == DxgkPresentTypeColorFill) &&
        Entry->hDestination != 0 &&
        Entry->DestinationIsSharedPrimary)
    {
        DXGKRNL_PRESENT_ENTRY RefreshEntry;
        BOOLEAN RefreshHandled;
        NTSTATUS RefreshStatus;

        RefreshEntry = *Entry;
        RefreshEntry.hSource = Entry->hDestination;
        RefreshEntry.hDestination = Entry->hDestination;
        RefreshEntry.SourceAllocation = Entry->DestinationAllocation;
        RefreshEntry.DestinationAllocation = Entry->DestinationAllocation;
        RefreshEntry.SourceIsSharedPrimary = TRUE;
        RefreshEntry.DestinationIsSharedPrimary = TRUE;
        RefreshEntry.SourceIsSharedShadow = FALSE;
        RefreshEntry.DestinationIsSharedShadow = FALSE;

        RefreshStatus = DxgkpRefreshSharedPrimaryScanout(Adapter, &RefreshEntry, &RefreshHandled);
        if (RefreshHandled)
        {
            TraceSeq = InterlockedIncrement(&g_SharedPrimaryPresentTraceCount);
            if (DxgkpShouldTraceOrdinal(TraceSeq))
            {
                DXGKRNL_TRACE("DxgkpExecuteFullPresent: seq=%ld PresentId=%llu "
                              "refreshed shared-primary immediately status=0x%08lX "
                              "dst=0x%X rect=(%ld,%ld)-(%ld,%ld)\n",
                              TraceSeq,
                              Entry->PresentId,
                              RefreshStatus,
                              Entry->hDestination,
                              Entry->DstRect.left,
                              Entry->DstRect.top,
                              Entry->DstRect.right,
                              Entry->DstRect.bottom);
            }
        }
        if (RefreshHandled && !NT_SUCCESS(RefreshStatus))
        {
            DXGKRNL_WARN("DxgkpExecuteFullPresent: shared-primary destination "
                         "refresh failed 0x%08lX\n",
                         RefreshStatus);
        }
    }

PresentCleanup:
    if (!NT_SUCCESS(Status))
    {
        DXGKRNL_WARN("DxgkpExecuteFullPresent: present failed "
                     "0x%08lX\n", Status);
    }

    if (DmaBuffer != NULL)
        DxgkFreeDmaBuffer(DmaBuffer);
    if (DmaBufferPrivateData != NULL && !DmaBufferOwnsPrivateData)
        ExFreePoolWithTag(DmaBufferPrivateData, TAG_DXGK_SUBMITDMA);
    if (PresentAllocationList != NULL)
        ExFreePoolWithTag(PresentAllocationList, TAG_DXGK_PRESENT);

    while (SubmissionAllocationCount != 0)
    {
        SubmissionAllocationCount--;
        DxgkVidMmReleaseSubmissionResidencyPin(
            SubmissionAllocations[SubmissionAllocationCount]);
    }

    while (PresentBindingReferenceCount != 0)
    {
        NTSTATUS BindingStatus;

        PresentBindingReferenceCount--;
        if (PresentBindingsTracked)
            DxgkVidMmDereferenceLogicalAllocation(PresentBindingReferences[PresentBindingReferenceCount]);
        else
        {
            BindingStatus = DxgkVidMmDestroyPresentBinding(Device, PresentBindingReferences[PresentBindingReferenceCount]);
            if (!NT_SUCCESS(BindingStatus))
                DXGKRNL_WARN("DxgkpExecuteFullPresent: transient binding teardown deferred in VidMm 0x%08lX\n", BindingStatus);
        }
    }

    if (KmdTransaction)
        DxgkEndKmdTransaction(Adapter);
    return Status;
}

static NTSTATUS
DxgkpExecuteFullPresent(
    _In_ PDXGKRNL_ADAPTER        Adapter,
    _In_ PDXGKRNL_PRESENT_ENTRY  Entry,
    _Inout_opt_ DXGK_PRESENT_DISPATCH *Dispatch)
{
    DPT_SCOPE Trace = DptBegin(&g_DxgPresentTrace, DPT_KERNEL_PRESENT);
    NTSTATUS Result = DxgkpExecuteFullPresentMeasured(Adapter, Entry, Dispatch);
    DptEnd(&g_DxgPresentTrace, Trace, NT_SUCCESS(Result), 0);
    return Result;
}

static BOOLEAN
DxgkpIsMmioFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const DXGKRNL_PRESENT_ENTRY *Entry)
{
    if (Adapter->MiniportContext->IsDisplayOnlyDriver ||
        Entry->Type != DxgkPresentTypeFlip)
    {
        return FALSE;
    }
    return Entry->FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE
               ? Adapter->FlipCaps.FlipImmediateMmIo
               : Adapter->FlipCaps.FlipOnVSyncMmIo;
}

static NTSTATUS
DxgkpWaitForMmioScanout(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry,
    _In_ LONG64 ResetGeneration,
    _In_ BOOLEAN Armed,
    _In_ LONG64 TargetSequence,
    _In_ BOOLEAN MatchAddress,
    _In_ PHYSICAL_ADDRESS Address,
    _In_ ULONG64 PresentId,
    _Out_ PLONG64 ObservedSequence)
{
    PDXGKRNL_ADAPTER Adapter = Queue->Adapter;
    ULONG SourceId = Queue->VidPnSourceId;
    ULONGLONG Start = KeQueryInterruptTime();
    ULONGLONG Began = Start;
    LARGE_INTEGER Timeout;
    DXGKP_VSYNC_SAMPLE Sample;
    LONG64 Sequence;
    BOOLEAN AdapterStopped;
    BOOLEAN PresenterGone;
    NTSTATUS Status;

    DxgkVsyncPowerDemand(Adapter);
    /* A periodic bounded wait also observes device/reset teardown when the
     * hardware stops generating interrupts. Timeout never retires storage. */
    Timeout.QuadPart = -(100 * 10000LL);
    for (;;)
    {
        AdapterStopped = InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
                         InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 ||
                         InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0) != ResetGeneration;
        PresenterGone = InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE ||
                        InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 ||
                        (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0);
        Status = DxgkFlipCoreWaitStatus(Armed, AdapterStopped, PresenterGone);
        if (!NT_SUCCESS(Status))
            return Status;

        if (DxgkpReadVsyncSample(Adapter, SourceId, &Sequence, &Sample) && Sequence >= TargetSequence)
        {
            BOOLEAN Latched;

            /*
             * Confirm the flip by whatever the hardware reports.  A driver
             * chooses its notification form independently of the flip DDI it
             * was called through: a flip made with SetVidPnSourceAddress has
             * no present id, and a multiplane-overlay-2 notification has no
             * address.  Requiring one the hardware never reports would time
             * out a flip that completed; when the notification names neither,
             * the v-sync after arming is the one that latched it.
             */
            if (PresentId != 0 && Sample.ReportsPresentId)
                Latched = (LONG64)((ULONG64)Sample.PresentId - PresentId) >= 0;
            else if (MatchAddress && Address.QuadPart != 0 && Sample.ReportsAddress)
                Latched = Sample.Address == Address.QuadPart;
            else
                Latched = !Armed || (!Entry->FlipRevision && !Queue->CurrentReleased && !Queue->PendingReleased);

            if (Latched)
            {
                *ObservedSequence = Sequence;
                return STATUS_SUCCESS;
            }
        }
        /* While the link is being configured, scan-out is stopped and no
         * v-sync can come; the deadline restarts until configuration ends,
         * within a bounded grace for a driver that never reports the end. */
        if (SourceId < 32 &&
            (InterlockedCompareExchange(&Adapter->LinkConfiguringSources, 0, 0) & (LONG)(1UL << SourceId)) != 0 &&
            KeQueryInterruptTime() - Began < DXGK_MMIO_LINK_CONFIG_GRACE_100NS)
        {
            Start = KeQueryInterruptTime();
        }
        /* FIXME: a flip that a mode set overtakes waits out the limit and its device is lost; it should be flushed before the mode set */
        if (KeQueryInterruptTime() - Start >= DXGK_MMIO_FLIP_TIMEOUT_100NS)
            return STATUS_IO_TIMEOUT;
        Status = KeWaitForSingleObject(&Queue->MmioVSyncEvent, Executive, KernelMode, FALSE, &Timeout);
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

static BOOLEAN NTAPI
DxgkpSetMmioSourceAddress(
    _In_ PVOID Context)
{
    DXGKP_MMIO_FLIP_CALL *Call = Context;

    /* Runs at the adapter's interrupt IRQL, under its interrupt lock. */
    Call->ArmSequence = InterlockedCompareExchange64(
                            &Call->Adapter->VsyncScanoutSequence[Call->Args.VidPnSourceId], 0, 0);
    Call->Status = DXGK_CB_FULL(Call->Adapter, DxgkDdiSetVidPnSourceAddress)(
                       Call->Adapter->MiniportDeviceContext, &Call->Args);
    return NT_SUCCESS(Call->Status);
}

/* ========================================================================
 * Multi-plane overlay configuration
 *
 * A WDDM 2.1+ miniport that supports overlay planes implements
 * DxgkDdiCheckMultiPlaneOverlaySupport3 and is driven through
 * DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3; a WDDM 1.3 miniport
 * through the first-generation pair.  Admission, the public check and the
 * armed flip pick the same generation, so a configuration the miniport
 * accepted is the one it is asked to show.
 * ====================================================================== */

BOOLEAN
DxgkMpo3Supported(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    return Adapter->MiniportContext != NULL &&
           !Adapter->MiniportContext->IsDisplayOnlyDriver &&
           (Adapter->BlockListFlags & DXGKP_BLOCKLIST_DISABLE_MPO) == 0 &&
           DxgkCapsCoreInterfaceVersionAtLeast(Adapter->MiniportContext->InitData.s.Version,
                                               DXGK_CAPS_CORE_LEVEL_WDDM_2_1) &&
           DXGK_CB_FULL(Adapter, DxgkDdiCheckMultiPlaneOverlaySupport3) != NULL &&
           DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3) != NULL;
#else
    UNREFERENCED_PARAMETER(Adapter);
    return FALSE;
#endif
}

static BOOLEAN
DxgkpMpo1Supported(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return LIBERNT_WDDM_TARGET_LEVEL >= 1300 &&
           Adapter->MiniportContext != NULL &&
           !Adapter->MiniportContext->IsDisplayOnlyDriver &&
           (Adapter->BlockListFlags & DXGKP_BLOCKLIST_DISABLE_MPO) == 0 &&
           DXGK_CB_FULL(Adapter, DxgkDdiCheckMultiPlaneOverlaySupport) != NULL &&
           DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay) != NULL;
}

BOOLEAN
DxgkMpoSupported(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    return DxgkMpo3Supported(Adapter) || DxgkpMpo1Supported(Adapter);
}

/* Fields a compositor leaves zero mean identity rotation, bilinear
 * stretching and, for an empty ClipRect, no clipping beyond DstRect. */
NTSTATUS
DxgkMpoCaptureOverlay(
    _In_ const RXGK_PRESENT_OVERLAY *Overlay,
    _Out_ PDXGKRNL_PRESENT_OVERLAY Plane)
{
    RtlZeroMemory(Plane, sizeof(*Plane));
    if ((Overlay->Flags & ~RXGK_PRESENT_OVERLAY_VALID_FLAGS) != 0 ||
        Overlay->Rotation > D3DDDI_ROTATION_270 || Overlay->AlphaBlend > 1 ||
        Overlay->StretchQuality > DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY_HIGH ||
        Overlay->ColorSpace == D3DDDI_COLOR_SPACE_CUSTOM ||
        Overlay->SrcRect.right <= Overlay->SrcRect.left ||
        Overlay->SrcRect.bottom <= Overlay->SrcRect.top ||
        Overlay->DstRect.right <= Overlay->DstRect.left ||
        Overlay->DstRect.bottom <= Overlay->DstRect.top)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Plane->hAllocation = Overlay->hAllocation;
    Plane->LayerIndex = Overlay->LayerIndex;
    Plane->SrcRect = Overlay->SrcRect;
    Plane->DstRect = Overlay->DstRect;
    if (Overlay->ClipRect.right > Overlay->ClipRect.left &&
        Overlay->ClipRect.bottom > Overlay->ClipRect.top)
    {
        Plane->ClipRect = Overlay->ClipRect;
    }
    else
    {
        Plane->ClipRect = Overlay->DstRect;
    }
    Plane->Flags = Overlay->Flags;
    Plane->Rotation = Overlay->Rotation != 0 ? (D3DDDI_ROTATION)Overlay->Rotation
                                             : D3DDDI_ROTATION_IDENTITY;
    Plane->AlphaBlend = Overlay->AlphaBlend != 0;
    Plane->ColorSpace = (D3DDDI_COLOR_SPACE_TYPE)Overlay->ColorSpace;
    Plane->StretchQuality = Overlay->StretchQuality != 0 ? Overlay->StretchQuality
                                                         : DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY_BILINEAR;
    Plane->SdrWhiteLevel = Overlay->SdrWhiteLevel;
    return STATUS_SUCCESS;
}

/* Layer 0: the compositor's complete output, scanned out as presented. */
VOID
DxgkMpoPrimaryPlane(
    _In_ const RECT *SrcRect,
    _In_ const RECT *DstRect,
    _Out_ PDXGKRNL_PRESENT_OVERLAY Plane)
{
    RtlZeroMemory(Plane, sizeof(*Plane));
    Plane->LayerIndex = 0;
    Plane->SrcRect = *SrcRect;
    Plane->DstRect = *DstRect;
    Plane->ClipRect = *DstRect;
    Plane->Rotation = D3DDDI_ROTATION_IDENTITY;
    Plane->ColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    Plane->StretchQuality = DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY_BILINEAR;
}

/* RXGK_PRESENT_OVERLAY_* flags have the DXGK_MULTIPLANE_OVERLAY_FLAGS
 * layout.  The first-generation attributes have no colour space: they
 * describe sRGB, which admission requires there. */
VOID
DxgkMpoAttributes(
    _In_ const DXGKRNL_PRESENT_OVERLAY *Plane,
    _Out_ DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES *Attributes)
{
    RtlZeroMemory(Attributes, sizeof(*Attributes));
    Attributes->Flags.Value = Plane->Flags;
    Attributes->SrcRect = Plane->SrcRect;
    Attributes->DstRect = Plane->DstRect;
    Attributes->ClipRect = Plane->ClipRect;
    Attributes->Rotation = Plane->Rotation;
    Attributes->Blend.AlphaBlend = Plane->AlphaBlend ? 1 : 0;
    Attributes->VideoFrameFormat = DXGK_MULTIPLANE_OVERLAY_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    Attributes->StereoFormat = DXGK_MULTIPLANE_OVERLAY_STEREO_FORMAT_MONO;
    Attributes->StretchQuality = (DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY)Plane->StretchQuality;
}

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
VOID
DxgkMpoAttributes3(
    _In_ const DXGKRNL_PRESENT_OVERLAY *Plane,
    _Out_ DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES3 *Attributes)
{
    RtlZeroMemory(Attributes, sizeof(*Attributes));
    Attributes->Flags.Value = Plane->Flags;
    Attributes->SrcRect = Plane->SrcRect;
    Attributes->DstRect = Plane->DstRect;
    Attributes->ClipRect = Plane->ClipRect;
    Attributes->Rotation = Plane->Rotation;
    Attributes->Blend.AlphaBlend = Plane->AlphaBlend ? 1 : 0;
    Attributes->ColorSpaceType = Plane->ColorSpace;
    Attributes->StretchQuality = (DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY)Plane->StretchQuality;
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_3)
    Attributes->SDRWhiteLevel = Plane->SdrWhiteLevel;
#endif
}
#endif

/*
 * DxgkCheckMultiPlaneOverlay
 *
 * Asks the miniport whether it can show PlaneCount planes (each with its
 * miniport allocation handle and source) plus optional post-composition
 * transforms.  A configuration the miniport's DDI generation cannot express
 * is reported unsupported, not as an error.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkCheckMultiPlaneOverlay(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ UINT PlaneCount,
    _In_reads_(PlaneCount) const DXGKP_MPO_CHECK_PLANE *Planes,
    _In_ UINT PostCompositionCount,
    _In_reads_opt_(PostCompositionCount) const DXGKP_MPO_POST_COMPOSITION *PostComposition,
    _Out_ BOOL *Supported,
    _Out_ UINT *ReturnInfo)
{
    DXGK_CHECK_MULTIPLANE_OVERLAY_SUPPORT_PLANE *Planes1;
    DXGKARG_CHECKMULTIPLANEOVERLAYSUPPORT Check1;
    NTSTATUS Status;
    UINT Index, Slot, Order[DXGKP_MPO_MAX_LAYERS];

    PAGED_CODE();
    *Supported = FALSE;
    *ReturnInfo = 0;
    if (PlaneCount == 0 || PlaneCount > DXGKP_MPO_MAX_LAYERS ||
        PostCompositionCount > DXGKP_MPO_MAX_POST_COMPOSITION ||
        (PostCompositionCount != 0 && PostComposition == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    if (DxgkMpo3Supported(Adapter))
    {
        struct
        {
            DXGKARG_CHECKMULTIPLANEOVERLAYSUPPORT3 Args;
            DXGK_MULTIPLANE_OVERLAY_PLANE_WITH_SOURCE2 Planes[DXGKP_MPO_MAX_LAYERS];
            DXGK_MULTIPLANE_OVERLAY_PLANE_WITH_SOURCE2 *PlanePointers[DXGKP_MPO_MAX_LAYERS];
            DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION_WITH_SOURCE Post[DXGKP_MPO_MAX_POST_COMPOSITION];
            DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION_WITH_SOURCE *PostPointers[DXGKP_MPO_MAX_POST_COMPOSITION];
        } *Check3;

        Check3 = ExAllocatePoolWithTag(PagedPool, sizeof(*Check3), TAG_DXGK_PRESENT);
        if (Check3 == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Check3, sizeof(*Check3));
        for (Index = 0; Index < PlaneCount; ++Index)
        {
            Check3->Planes[Index].hAllocation = Planes[Index].hAllocation;
            Check3->Planes[Index].VidPnSourceId = Planes[Index].VidPnSourceId;
            Check3->Planes[Index].LayerIndex = Planes[Index].Plane.LayerIndex;
            DxgkMpoAttributes3(&Planes[Index].Plane, &Check3->Planes[Index].PlaneAttributes);
            Check3->PlanePointers[Index] = &Check3->Planes[Index];
        }
        for (Index = 0; Index < PostCompositionCount; ++Index)
        {
            Check3->Post[Index].VidPnSourceId = PostComposition[Index].VidPnSourceId;
            Check3->Post[Index].PostComposition.Flags.Value = PostComposition[Index].Flags;
            Check3->Post[Index].PostComposition.SrcRect = PostComposition[Index].SrcRect;
            Check3->Post[Index].PostComposition.DstRect = PostComposition[Index].DstRect;
            Check3->Post[Index].PostComposition.Rotation = PostComposition[Index].Rotation;
            Check3->PostPointers[Index] = &Check3->Post[Index];
        }
        Check3->Args.PlaneCount = PlaneCount;
        Check3->Args.ppPlanes = Check3->PlanePointers;
        Check3->Args.PostCompositionCount = PostCompositionCount;
        Check3->Args.ppPostComposition = PostCompositionCount != 0 ? Check3->PostPointers : NULL;
        if (!DxgkAcquireKmdCall(Adapter))
        {
            ExFreePoolWithTag(Check3, TAG_DXGK_PRESENT);
            return STATUS_DELETE_PENDING;
        }
        Status = DXGK_CB_FULL(Adapter, DxgkDdiCheckMultiPlaneOverlaySupport3)(
                     Adapter->MiniportDeviceContext, &Check3->Args);
        DxgkReleaseKmdCall(Adapter);
        if (NT_SUCCESS(Status))
        {
            *Supported = Check3->Args.Supported;
            *ReturnInfo = Check3->Args.ReturnInfo.Value;
        }
        ExFreePoolWithTag(Check3, TAG_DXGK_PRESENT);
        return Status;
    }
#endif

    if (!DxgkpMpo1Supported(Adapter))
        return STATUS_NOT_SUPPORTED;

    /* The first generation takes the planes bottom-up, with no layer index,
     * no colour space and no post-composition transform. */
    for (Index = 0; Index < PlaneCount; ++Index)
    {
        for (Slot = Index;
             Slot > 0 && Planes[Order[Slot - 1]].Plane.LayerIndex > Planes[Index].Plane.LayerIndex;
             --Slot)
        {
            Order[Slot] = Order[Slot - 1];
        }
        Order[Slot] = Index;
    }
    if (PostCompositionCount != 0)
        return STATUS_SUCCESS;
    for (Index = 0; Index < PlaneCount; ++Index)
    {
        if (Planes[Order[Index]].Plane.ColorSpace != D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709)
        {
            *ReturnInfo = Order[Index] & 0xF;   /* FailingPlane */
            return STATUS_SUCCESS;
        }
    }
    Planes1 = ExAllocatePoolWithTag(PagedPool, sizeof(*Planes1) * PlaneCount, TAG_DXGK_PRESENT);
    if (Planes1 == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Planes1, sizeof(*Planes1) * PlaneCount);
    for (Index = 0; Index < PlaneCount; ++Index)
    {
        Planes1[Index].hAllocation = Planes[Order[Index]].hAllocation;
        Planes1[Index].VidPnSourceId = Planes[Order[Index]].VidPnSourceId;
        DxgkMpoAttributes(&Planes[Order[Index]].Plane, &Planes1[Index].PlaneAttributes);
    }
    RtlZeroMemory(&Check1, sizeof(Check1));
    Check1.PlaneCount = PlaneCount;
    Check1.pPlanes = Planes1;
    if (!DxgkAcquireKmdCall(Adapter))
    {
        ExFreePoolWithTag(Planes1, TAG_DXGK_PRESENT);
        return STATUS_DELETE_PENDING;
    }
    Status = DXGK_CB_FULL(Adapter, DxgkDdiCheckMultiPlaneOverlaySupport)(
                 Adapter->MiniportDeviceContext, &Check1);
    DxgkReleaseKmdCall(Adapter);
    if (NT_SUCCESS(Status))
    {
        *Supported = Check1.Supported;
        *ReturnInfo = Check1.ReturnInfo.Value;
    }
    ExFreePoolWithTag(Planes1, TAG_DXGK_PRESENT);
    return Status;
}

/* The primary, the flip's overlays, and the layers it switches off. */
#define DXGKP_MMIO_MAX_PLANES (1 + 2 * RXGK_PRESENT_MAX_OVERLAYS)

typedef struct _DXGKP_MMIO_OVERLAY_CALL
{
    PDXGKRNL_ADAPTER Adapter;
    DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY Args;
    DXGK_MULTIPLANE_OVERLAY_PLANE Planes[DXGKP_MMIO_MAX_PLANES];
    LONG64 ArmSequence;
    NTSTATUS Status;
} DXGKP_MMIO_OVERLAY_CALL;

/* A flip with overlays arms every plane of the source in one call. */
static BOOLEAN NTAPI
DxgkpSetMmioOverlays(
    _In_ PVOID Context)
{
    DXGKP_MMIO_OVERLAY_CALL *Call = Context;

    Call->ArmSequence = InterlockedCompareExchange64(
                            &Call->Adapter->VsyncScanoutSequence[Call->Args.VidPnSourceId], 0, 0);
    Call->Status = DXGK_CB_FULL(Call->Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay)(
                       Call->Adapter->MiniportDeviceContext, &Call->Args);
    return NT_SUCCESS(Call->Status);
}

/* Flip offers re-made after a pending-flip STATUS_RETRY, one per v-sync. */
#define DXGKP_MMIO_FLIP_RETRY_LIMIT        4
/* Longest wait for the v-sync that retires pending flips (50 ms). */
#define DXGKP_MMIO_FLIP_RETRY_WAIT_100NS   (50 * 10000LL)

/*
 * DxgkpWaitForNextMmioVsync
 *
 * Waits, bounded, for the next v-sync on the queue's source: the point at
 * which a driver's pending flips retire and its flip queue has room again.
 */
static NTSTATUS
DxgkpWaitForNextMmioVsync(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue)
{
    PDXGKRNL_ADAPTER Adapter = Queue->Adapter;
    ULONG SourceId = Queue->VidPnSourceId;
    LONG64 Start = InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[SourceId], 0, 0);
    ULONGLONG Began = KeQueryInterruptTime();
    LARGE_INTEGER Timeout;

    DxgkVsyncPowerDemand(Adapter);
    Timeout.QuadPart = -(10 * 10000LL);
    while (InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[SourceId], 0, 0) == Start)
    {
        if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
            InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0)
        {
            return STATUS_DEVICE_REMOVED;
        }
        if (KeQueryInterruptTime() - Began >= DXGKP_MMIO_FLIP_RETRY_WAIT_100NS)
            return STATUS_IO_TIMEOUT;
        (VOID)KeWaitForSingleObject(&Queue->MmioVSyncEvent, Executive, KernelMode, FALSE, &Timeout);
    }
    return STATUS_SUCCESS;
}

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
typedef struct _DXGKP_MMIO_MPO3_CALL
{
    PDXGKRNL_ADAPTER Adapter;
    DXGKARG_SETVIDPNSOURCEADDRESSWITHMULTIPLANEOVERLAY3 Args;
    DXGK_MULTIPLANE_OVERLAY_PLANE3 Planes[DXGKP_MMIO_MAX_PLANES];
    DXGK_MULTIPLANE_OVERLAY_PLANE3 *PlanePointers[DXGKP_MMIO_MAX_PLANES];
    DXGK_PRIMARYCONTEXTDATA Contexts[DXGKP_MMIO_MAX_PLANES];
    DXGK_PRIMARYCONTEXTDATA *ContextPointers[DXGKP_MMIO_MAX_PLANES];
    DXGK_HDR_METADATA HdrMetadata;
    D3DDDI_HDR_METADATA_HDR10 Hdr10;
    DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION PostComposition;
    LONG64 ArmSequence;
    NTSTATUS Status;
} DXGKP_MMIO_MPO3_CALL;

C_ASSERT(sizeof(RXGK_HDR10_METADATA) == sizeof(D3DDDI_HDR_METADATA_HDR10));

/*
 * The HDR metadata an MPO3 flip gives the output, if any: what the flip
 * brings; otherwise none, once, when the output has just entered HDR or
 * when metadata a flip brought goes with that flip's planes.
 */
static VOID
DxgkpMmioMpo3HdrMetadata(
    _Inout_ DXGKP_MMIO_MPO3_CALL *Call,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry,
    _In_ BOOLEAN HdrOutput)
{
    UINT Kind = Entry->HdrMetadata;

    if (Kind == RXGK_PRESENT_HDR_METADATA_UNCHANGED &&
        ((HdrOutput && !Queue->HdrMetadataApplied) ||
         (Queue->HdrMetadataFromFlip && Entry->OverlayCount == 0)))
    {
        Kind = RXGK_PRESENT_HDR_METADATA_NONE;
    }
    if (Kind == RXGK_PRESENT_HDR_METADATA_UNCHANGED)
        return;

    RtlZeroMemory(&Call->HdrMetadata, sizeof(Call->HdrMetadata));
    if (Kind == RXGK_PRESENT_HDR_METADATA_HDR10)
    {
        RtlCopyMemory(&Call->Hdr10, &Entry->Hdr10, sizeof(Call->Hdr10));
        Call->HdrMetadata.Type = D3DDDI_HDR_METADATA_TYPE_HDR10;
        Call->HdrMetadata.Size = sizeof(Call->Hdr10);
        Call->HdrMetadata.pMetaData = &Call->Hdr10;
    }
    else
    {
        Call->HdrMetadata.Type = D3DDDI_HDR_METADATA_TYPE_NONE;
    }
    Call->Args.pHDRMetaData = &Call->HdrMetadata;
}

/* Plane Slot of an MPO3 flip: its allocation as the miniport's context
 * data, and the attributes admission checked. */
static VOID
DxgkpMmioMpo3Plane(
    _Inout_ DXGKP_MMIO_MPO3_CALL *Call,
    _In_ UINT Slot,
    _In_ const DXGKRNL_PRESENT_OVERLAY *Plane,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ PHYSICAL_ADDRESS Address,
    _In_opt_ HANDLE Context,
    _In_ ULONG64 PresentId,
    _In_ BOOLEAN Enabled,
    _In_ BOOLEAN FlipImmediate)
{
    DXGK_MULTIPLANE_OVERLAY_PLANE3 *Plane3 = &Call->Planes[Slot];

    Call->Contexts[Slot].hContext = Context;
    Call->Contexts[Slot].hAllocation = Allocation->MiniportHandle;
    Call->Contexts[Slot].SegmentId = (WORD)Allocation->SegmentId;
    Call->Contexts[Slot].SegmentAddress = Address;
    Call->ContextPointers[Slot] = &Call->Contexts[Slot];
    Plane3->LayerIndex = Plane->LayerIndex;
    Plane3->PresentId = PresentId;
    Plane3->InputFlags.Enabled = Enabled ? 1 : 0;
    Plane3->InputFlags.FlipImmediate = FlipImmediate ? 1 : 0;
    Plane3->InputFlags.FlipOnNextVSync = FlipImmediate ? 0 : 1;
    Plane3->ContextCount = 1;
    Plane3->ppContextData = &Call->ContextPointers[Slot];
    DxgkMpoAttributes3(Plane, &Plane3->PlaneAttributes);
    Call->PlanePointers[Slot] = Plane3;
}

static DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION *
DxgkpMmioPostComposition(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG64 CompositorGeneration,
    _Out_ DXGK_MULTIPLANE_OVERLAY_POST_COMPOSITION *PostComposition)
{
    ULONG ModeWidth = 0;
    ULONG ModeHeight = 0;

    PAGED_CODE();
    RtlZeroMemory(PostComposition, sizeof(*PostComposition));
    if (!NT_SUCCESS(DxgkpGetSourceScanoutSize(Adapter, VidPnSourceId, CompositorGeneration, &ModeWidth, &ModeHeight)))
        return NULL;
    if (!DxgkPresentCorePostCompositionRects(ModeWidth, ModeHeight, &PostComposition->SrcRect, &PostComposition->DstRect))
        return NULL;
    PostComposition->Rotation = D3DDDI_ROTATION_IDENTITY;
    ASSERT(PostComposition->Flags.Value == 0);
    ASSERT(PostComposition->SrcRect.right == (LONG)ModeWidth);
    ASSERT(PostComposition->SrcRect.bottom == (LONG)ModeHeight);
    return PostComposition;
}

static BOOLEAN NTAPI
DxgkpSetMmioMpo3(
    _In_ PVOID Context)
{
    DXGKP_MMIO_MPO3_CALL *Call = Context;

    Call->ArmSequence = InterlockedCompareExchange64(
                            &Call->Adapter->VsyncScanoutSequence[Call->Args.VidPnSourceId], 0, 0);
    Call->Status = DXGK_CB_FULL(Call->Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3)(
                       Call->Adapter->MiniportDeviceContext, &Call->Args);
    return NT_SUCCESS(Call->Status);
}
#endif

static BOOLEAN
DxgkpMmioFlipUsesMpo3(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    if (Adapter->SupportMultiPlaneOverlay && Adapter->MaxOverlayPlanes != 0 && DxgkMpo3Supported(Adapter))
        return TRUE;
    if (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) != NULL)
        return FALSE;
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    return DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3) != NULL;
#else
    return FALSE;
#endif
}

static NTSTATUS
DxgkpCheckFlipPlane(
    PDXGKRNL_ADAPTER Adapter,
    const DXGKRNL_PRESENT_ENTRY *Frame,
    const DXGKRNL_PRESENT_OVERLAY *Primary,
    DXGKP_MPO_POST_COMPOSITION *Post)
{
    DXGKP_MPO_CHECK_PLANE Plane = {0};
    ULONG Width, Height;
    UINT Info;
    BOOL Supported;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Frame->FlipRevision);
    ASSERT(Frame->SourceAllocation);
    ASSERT(Frame->VidPnSourceId < DXGKP_MAX_SOURCES);
    ASSERT(!Frame->OverlayCount);
    ASSERT(!Primary->LayerIndex);
    ASSERT(Primary->ColorSpace == D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    if (!DxgkMpo3Supported(Adapter) || (InterlockedCompareExchange(&Adapter->MpoDisabledSources, 0, 0) & (1UL << Frame->VidPnSourceId)))
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    Status = DxgkpGetSourceScanoutSize(Adapter, Frame->VidPnSourceId, Frame->CompositorGeneration, &Width, &Height);
    if (!NT_SUCCESS(Status) || !DxgkPresentCorePostCompositionRects(Width, Height, &Post->SrcRect, &Post->DstRect) ||
        !RtlEqualMemory(&Post->SrcRect, &Primary->SrcRect, sizeof(RECT)) ||
        !RtlEqualMemory(&Post->DstRect, &Primary->DstRect, sizeof(RECT)))
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    Post->VidPnSourceId = Frame->VidPnSourceId;
    Post->Rotation = D3DDDI_ROTATION_IDENTITY;
    Plane.VidPnSourceId = Frame->VidPnSourceId;
    Plane.hAllocation = Frame->SourceAllocation->MiniportHandle;
    Plane.Plane = *Primary;
    Status = DxgkCheckMultiPlaneOverlay(Adapter, 1, &Plane, 1, Post, &Supported, &Info);
    if (Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_DELETE_PENDING || Status == STATUS_GRAPHICS_ADAPTER_WAS_RESET)
        return Status;
    return Status == STATUS_SUCCESS && Supported ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

/* Asked once for a grant, so that a driver that never shows the buffer is not asked again after every composed frame */
NTSTATUS
DxgkpCheckWindowFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const DXGKRNL_PRESENT_ENTRY *Entry)
{
    DXGKP_MPO_POST_COMPOSITION Post = {0};
    DXGKRNL_PRESENT_OVERLAY Primary;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry->SourceAllocation != NULL);
    if (DxgkpMmioFlipUsesMpo3(Adapter))
    {
        DxgkMpoPrimaryPlane(&Entry->SrcRect, &Entry->DstRect, &Primary);
        Status = DxgkpCheckFlipPlane(Adapter, Entry, &Primary, &Post);
    }
    else
    {
        Status = Entry->SourceAllocation->PrimaryVidPnSourceId == Entry->VidPnSourceId ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
    }
    DXGKRNL_ERR("Direct display: source %u, buffer made for source %u: %s (status 0x%08lX)\n",
                Entry->VidPnSourceId, Entry->SourceAllocation->PrimaryVidPnSourceId,
                NT_SUCCESS(Status) ? "accepted" : "refused", Status);
    return Status;
}

/*
 * DxgkpDeliverMpoPostPresent
 *
 * The miniport flagged, in a v-sync notification, overlay layers whose new
 * configuration took effect (PostPresentNeeded); it is told so through
 * DxgkDdiPostMultiPlaneOverlayPresent at PASSIVE_LEVEL, in step with the
 * flips it is given, so it can lower clocks or FIFO depths.  The flip mutex
 * is only tried: whoever holds it delivers after releasing it.
 */
static VOID
DxgkpDeliverMpoPostPresent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_QUEUE Queue)
{
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    ULONG SourceId = Queue->VidPnSourceId;
    LARGE_INTEGER NoWait;
    NTSTATUS Status;
    LONG Layers;
    ULONG Layer;

    PAGED_CODE();
    if (SourceId >= 32)
        return;
    while (InterlockedCompareExchange(&Adapter->MpoPostPresentLayers[SourceId], 0, 0) != 0)
    {
        NoWait.QuadPart = 0;
        if (KeWaitForSingleObject(&Queue->MmioPresentMutex, Executive, KernelMode,
                                  FALSE, &NoWait) != STATUS_SUCCESS)
        {
            return;
        }
        Layers = InterlockedExchange(&Adapter->MpoPostPresentLayers[SourceId], 0);
        for (Layer = 0; Layer < DXGKP_MPO_MAX_LAYERS; ++Layer)
        {
            DXGKARG_POSTMULTIPLANEOVERLAYPRESENT Args;

            if ((Layers & (1L << Layer)) == 0 ||
                DXGK_CB_FULL(Adapter, DxgkDdiPostMultiPlaneOverlayPresent) == NULL)
            {
                continue;
            }
            RtlZeroMemory(&Args, sizeof(Args));
            Args.VidPnTargetId = (D3DDDI_VIDEO_PRESENT_TARGET_ID)
                InterlockedCompareExchange(&Adapter->MpoPostPresentTarget[SourceId], 0, 0);
            Args.PhysicalAdapterMask = (UINT)
                InterlockedCompareExchange(&Adapter->MpoPostPresentAdapterMask[SourceId], 0, 0);
            Args.LayerIndex = Layer;
            Args.PresentID = (ULONGLONG)
                InterlockedCompareExchange64(&Adapter->MpoPostPresentId[SourceId][Layer], 0, 0);
            if (!DxgkAcquireKmdCall(Adapter))
                break;
            Status = DXGK_CB_FULL(Adapter, DxgkDdiPostMultiPlaneOverlayPresent)(
                         Adapter->MiniportDeviceContext, &Args);
            DxgkReleaseKmdCall(Adapter);
            /* Windows bugchecks here; the contract is to always succeed. */
            if (!NT_SUCCESS(Status))
            {
                DXGKRNL_WARN("DxgkDdiPostMultiPlaneOverlayPresent: source %lu layer %lu "
                             "present %I64u failed 0x%08lX\n",
                             SourceId, Layer, Args.PresentID, Status);
            }
        }
        KeReleaseMutex(&Queue->MmioPresentMutex, FALSE);
    }
#else
    UNREFERENCED_PARAMETER(Adapter);
    UNREFERENCED_PARAMETER(Queue);
#endif
}

/* Runs on the presenting thread, like DXGCONTEXT::SubmitPresent: a miniport pairs Present with what that thread armed just before it. */
static NTSTATUS
DxgkpBuildMmioFlipOnce(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry,
    _Out_ PBOOLEAN RefusedByReset)
{
    DXGKARG_PRESENT PresentArgs;
    DXGK_ALLOCATIONLIST AllocationList[DXGK_PRESENT_MAX_INDEX + 1];
    DXGK_PRESENTALLOCATIONINFO AllocationInfo[DXGK_PRESENT_MAX_INDEX + 1];
    PDXGKVMM_ALLOCATION Allocation = Entry->SourceAllocation;
    HANDLE OpenHandle = Entry->SourceOpenBindingHandle;
    HANDLE PresentContext;
    BOOLEAN ScanoutLease = FALSE;
    BOOLEAN PinOwned = FALSE;
    BOOLEAN KmdTransaction = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    *RefusedByReset = FALSE;
    if (Allocation == NULL || Entry->hDestination != 0 ||
        Allocation->MiniportHandle == NULL ||
        !DxgkpPrimaryFitsSource(Allocation, Entry) ||
        DXGK_CB_FULL(Adapter, DxgkDdiPresent) == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }
    if (DxgkPresentCoreContextless(Adapter->SupportContextlessPresent, FALSE))
    {
        PresentContext = NULL;
    }
    else
    {
        PresentContext = Entry->Context != NULL ? Entry->Context->hMiniportContext : Entry->Device->hMiniportDevice;
        if (PresentContext == NULL || (Entry->Context == NULL && Adapter->SchedulingCaps.MultiEngineAware))
            return STATUS_INVALID_HANDLE;
    }

    Status = DxgkVidPnAcquireScanoutLease(Adapter, Entry->Device, Entry->VidPnSourceId,
                 Entry->Window, Entry->CompositorGeneration, Entry, &ScanoutLease);
    Status = DxgkFlipCoreScanoutStatus(Status);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(ScanoutLease);

    if (Entry->SourceOpenBindingReference == NULL)
    {
        Status = DxgkVidMmCreatePresentBinding(Entry->Device, Allocation, TRUE, FALSE, &OpenHandle, &Entry->MmioFlipBinding);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
    }
    if (OpenHandle == NULL)
    {
        Status = STATUS_INVALID_HANDLE;
        goto Cleanup;
    }

    Status = DxgkVidMmEnsureAllocationApertureMapped(Allocation);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    RtlZeroMemory(AllocationList, sizeof(AllocationList));
    Status = DxgkVidMmAcquireSubmissionResidencyPinEx(Allocation, Adapter, &AllocationList[DXGK_PRESENT_SOURCE_INDEX], TRUE);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    PinOwned = TRUE;
    AllocationList[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = OpenHandle;

    /* FlipOnVSyncMmIo explicitly requests Present(NULL DMA). A GPUVA
     * context still uses PRESENTALLOCATIONINFO, but a flip needs the resident
     * segment/address, not an invented command-buffer GPU mapping. */
    RtlZeroMemory(&PresentArgs, sizeof(PresentArgs));
    PresentArgs.pAllocationList = AllocationList;
    if (Entry->Context != NULL && Entry->Context->VirtualAddressing)
    {
        RtlZeroMemory(AllocationInfo, sizeof(AllocationInfo));
        AllocationInfo[DXGK_PRESENT_SOURCE_INDEX].hDeviceSpecificAllocation = OpenHandle;
        AllocationInfo[DXGK_PRESENT_SOURCE_INDEX].SegmentId = Allocation->SegmentId;
        AllocationInfo[DXGK_PRESENT_SOURCE_INDEX].PhysicalAddress = DxgkVidMmGetAllocationPrimaryAddress(Allocation);
        PresentArgs.pAllocationInfo = AllocationInfo;
    }
    PresentArgs.NumSrcAllocations = 1;
    PresentArgs.SrcRect = Entry->SrcRect;
    PresentArgs.DstRect = Entry->DstRect;
    PresentArgs.FlipInterval = Entry->FlipInterval;
    PresentArgs.Flags.Flip = 1;

    if (!DxgkBeginKmdTransaction(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
        *RefusedByReset = TRUE;
        goto Cleanup;
    }
    KmdTransaction = TRUE;
    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
        InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 ||
        InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE ||
        InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 ||
        (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0))
    {
        Status = STATUS_DEVICE_REMOVED;
        goto Cleanup;
    }
    ASSERT(PresentContext != NULL || Adapter->SupportContextlessPresent);
    Status = DXGK_CB_FULL(Adapter, DxgkDdiPresent)(PresentContext, &PresentArgs);
    if (NT_SUCCESS(Status) && PresentArgs.pDmaBuffer != NULL)
        Status = STATUS_INVALID_DEVICE_STATE;

Cleanup:
    if (KmdTransaction)
        DxgkEndKmdTransaction(Adapter);
    if (PinOwned)
        DxgkVidMmReleaseSubmissionResidencyPin(Allocation);
    if (ScanoutLease)
        DxgkVidPnReleaseScanoutLease();
    return Status;
}

static VOID
DxgkpDestroyMmioFlipBinding(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    NTSTATUS Status;

    if (Entry->MmioFlipBinding == NULL)
        return;
    Status = DxgkVidMmDestroyPresentBinding(Entry->Device, Entry->MmioFlipBinding);
    Entry->MmioFlipBinding = NULL;
    if (!NT_SUCCESS(Status))
        DXGKRNL_WARN("DxgkpDestroyMmioFlipBinding: binding teardown deferred 0x%08lX\n", Status);
}

static BOOLEAN
DxgkpWaitOutResetForFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry,
    _Inout_ PBOOLEAN RetriedOpen)
{
    PAGED_CODE();
    ASSERT(Entry->Device != NULL);
    if (InterlockedCompareExchange(&Adapter->KmdCallsBlocked, 0, 0) == 0)
    {
        if (*RetriedOpen)
            return FALSE;
        *RetriedOpen = TRUE;
        return TRUE;
    }
    *RetriedOpen = FALSE;
    for (;;)
    {
        if (InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 ||
            InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
            !DxgkWaitOutKmdReset(Adapter, Entry->Device))
        {
            return FALSE;
        }
        if (InterlockedCompareExchange(&Adapter->KmdCallsBlocked, 0, 0) == 0)
            return TRUE;
    }
}

static NTSTATUS
DxgkpBuildMmioFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    BOOLEAN RefusedByReset;
    BOOLEAN RetriedOpen = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    for (;;)
    {
        Status = DxgkpBuildMmioFlipOnce(Adapter, Entry, &RefusedByReset);
        if (!RefusedByReset)
            return Status;
        ASSERT(Status == STATUS_DELETE_PENDING);
        if (Entry->SourceOpenBindingReference == NULL)
            DxgkpDestroyMmioFlipBinding(Entry);
        if (!DxgkpWaitOutResetForFlip(Adapter, Entry, &RetriedOpen))
            return Status;
    }
}

static NTSTATUS
DxgkpExecuteMmioFlipOnce(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_QUEUE Queue,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry,
    _Out_ PBOOLEAN RefusedByReset)
{
    DXGK_ALLOCATIONLIST SourcePin;
    DXGKP_MMIO_FLIP_CALL FlipCall;
    DXGKP_MMIO_OVERLAY_CALL OverlayCall;
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
    DXGKP_MMIO_MPO3_CALL Mpo3Call;
#endif
    ULONG64 WaitPresentId = 0;
    BOOLEAN Mpo3CompleteOnReturn = FALSE;
    BOOLEAN OverlayPinned[RXGK_PRESENT_MAX_OVERLAYS] = {0};
    PHYSICAL_ADDRESS OverlayAddress[RXGK_PRESENT_MAX_OVERLAYS];
    DXGKRNL_PRESENT_OVERLAY BasePlane;
    DXGKP_MPO_POST_COMPOSITION CheckedPost = {0};
    UINT Retired[RXGK_PRESENT_MAX_OVERLAYS];
    UINT RetiredCount = 0;
    UINT PlaneCount;
    BOOLEAN UseMpo, UseMpo3;
    BOOLEAN HdrOutput;
    ULONG OverlayIndex, Other;
    PDXGKVMM_ALLOCATION Allocation = Entry->SourceAllocation;
    PDXGKVMM_ALLOCATION Binding = NULL;
    PDXGKVMM_ALLOCATION Displaced = NULL;
    DXGKRNL_PRESENT_OVERLAY DisplacedOverlays[RXGK_PRESENT_MAX_OVERLAYS];
    LIST_ENTRY DisplacedFlips;
    HANDLE PresentContext;
    LONG64 ResetGeneration;
    LONG64 ObservedSequence;
    LONG64 TargetSequence;
    LONG64 ModeSetGeneration = 0;
    PHYSICAL_ADDRESS Address;
    BOOLEAN PinOwned = FALSE;
    BOOLEAN KmdTransaction = FALSE;
    BOOLEAN DriverCalled = FALSE;
    BOOLEAN ScanoutLease = FALSE;
    BOOLEAN Synchronized;
    ULONG FlipRetry;
    LONG Epoch;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry->OverlayCount <= RTL_NUMBER_OF(Entry->Overlays));
    ASSERT(!Entry->FlipRevision || !Entry->OverlayCount);
    *RefusedByReset = FALSE;
    if (Queue->VidPnSourceId >= RTL_NUMBER_OF(Adapter->VsyncSamples) ||
        Allocation == NULL || Entry->hDestination != 0 ||
        Allocation->MiniportHandle == NULL ||
        !DxgkpPrimaryFitsSource(Allocation, Entry) ||
        (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddress) == NULL && !DxgkpMmioFlipUsesMpo3(Adapter)))
    {
        return STATUS_NOT_SUPPORTED;
    }
    PresentContext = Entry->Context != NULL ? Entry->Context->hMiniportContext : Entry->Device->hMiniportDevice;
    if (PresentContext == NULL || (Entry->Context == NULL && Adapter->SchedulingCaps.MultiEngineAware))
        return STATUS_INVALID_HANDLE;

    Status = DxgkpWaitForPresentWrites(Entry, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(DisplacedOverlays, sizeof(DisplacedOverlays));
    InitializeListHead(&DisplacedFlips);
    KeWaitForSingleObject(&Queue->MmioPresentMutex, Executive, KernelMode, FALSE, NULL);
    Binding = Entry->MmioFlipBinding;
    Entry->MmioFlipBinding = NULL;
    Status = DxgkpReopenMmioQueue(Adapter, Queue, Entry->CompositorGeneration);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    ASSERT(Queue->MmioPendingAllocation == NULL);
    Status = DxgkVidPnAcquireScanoutLease(Adapter, Entry->Device, Entry->VidPnSourceId,
                 Entry->Window, Entry->CompositorGeneration, Entry, &ScanoutLease);
    Status = DxgkFlipCoreScanoutStatus(Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    ASSERT(ScanoutLease);
    ResetGeneration = InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0);
    Address.QuadPart = 0;
    TargetSequence = Queue->MmioLastFlipSequence;
    if (Entry->FlipInterval > D3DDDI_FLIPINTERVAL_ONE)
        TargetSequence += Entry->FlipInterval - 1;
    Status = DxgkpWaitForMmioScanout(Queue, Entry, ResetGeneration, FALSE, TargetSequence, FALSE, Address, 0, &ObservedSequence);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = DxgkVidMmEnsureAllocationApertureMapped(Allocation);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    RtlZeroMemory(&SourcePin, sizeof(SourcePin));
    Status = DxgkVidMmAcquireSubmissionResidencyPinEx(Allocation, Adapter, &SourcePin, TRUE);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    PinOwned = TRUE;
    Address = DxgkVidMmGetAllocationPrimaryAddress(Allocation);

    /* Overlays stay resident while they are armed or scanned out. */
    for (OverlayIndex = 0; OverlayIndex < Entry->OverlayCount; ++OverlayIndex)
    {
        PDXGKVMM_ALLOCATION Overlay = Entry->Overlays[OverlayIndex].Allocation;
        DXGK_ALLOCATIONLIST OverlayPin;

        /* The present references the backing, which a closing client
         * leaves to its opened alias rather than destroying at once. */
        Status = DxgkVidMmEnsureReferencedAllocationApertureMapped(Overlay);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        RtlZeroMemory(&OverlayPin, sizeof(OverlayPin));
        Status = DxgkVidMmAcquireSubmissionResidencyPinEx(Overlay, Adapter, &OverlayPin, TRUE);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        OverlayPinned[OverlayIndex] = TRUE;
        OverlayAddress[OverlayIndex] = DxgkVidMmGetAllocationPrimaryAddress(Overlay);
    }

    RtlZeroMemory(&FlipCall, sizeof(FlipCall));
    FlipCall.Adapter = Adapter;
    FlipCall.Args.VidPnSourceId = Entry->VidPnSourceId;
    FlipCall.Args.hAllocation = Allocation->MiniportHandle;
    FlipCall.Args.PrimarySegment = Allocation->SegmentId;
    FlipCall.Args.PrimaryAddress = Address;
    if (Entry->Context != NULL)
    {
        FlipCall.Args.ContextCount = 1;
        FlipCall.Args.Context[0] = PresentContext;
    }
    FlipCall.Args.Flags.FlipImmediate = Entry->FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE;
    FlipCall.Args.Flags.FlipOnNextVSync = !FlipCall.Args.Flags.FlipImmediate;

    Epoch = InterlockedCompareExchange(&Queue->HiddenEpoch, 0, 0);
    if (!DxgkBeginKmdTransaction(Adapter))
    {
        Status = STATUS_DELETE_PENDING;
        ASSERT(Entry->MmioFlipBinding == NULL);
        Entry->MmioFlipBinding = Binding;
        Binding = NULL;
        *RefusedByReset = TRUE;
        goto Cleanup;
    }
    KmdTransaction = TRUE;
    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
        InterlockedCompareExchange(&Adapter->VBlankResetActive, 0, 0) != 0 ||
        InterlockedCompareExchange64(&Adapter->VBlankResetGeneration, 0, 0) != ResetGeneration ||
        InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE ||
        InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 ||
        (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0))
    {
        Status = STATUS_DEVICE_REMOVED;
        goto Cleanup;
    }
    /*
     * Layers the scanned-out flip shows and this one does not are switched
     * off in the same call, still naming their allocation, so the miniport
     * stops reading them before they are released.  Any flip that shows or
     * retires overlays goes through the DDI generation that admitted them.
     */
    for (OverlayIndex = 0; OverlayIndex < RXGK_PRESENT_MAX_OVERLAYS; ++OverlayIndex)
    {
        if (Queue->MmioCurrentOverlays[OverlayIndex].Allocation == NULL)
            continue;
        for (Other = 0; Other < Entry->OverlayCount; ++Other)
        {
            if (Entry->Overlays[Other].LayerIndex ==
                Queue->MmioCurrentOverlays[OverlayIndex].LayerIndex)
                break;
        }
        if (Other == Entry->OverlayCount)
        {
            ASSERT(RetiredCount < RTL_NUMBER_OF(Retired));
            Retired[RetiredCount++] = OverlayIndex;
        }
    }
    /* An output in HDR takes every flip through MPO3, which tells the
     * miniport the primary is SDR content and where its white sits. */
    HdrOutput = DxgkAdvancedColorSourceActive(Adapter, Entry->VidPnSourceId) &&
                DxgkMpo3Supported(Adapter);
    UseMpo = Entry->OverlayCount != 0 || RetiredCount != 0 || HdrOutput;
    UseMpo3 = UseMpo ? DxgkMpo3Supported(Adapter) : DxgkpMmioFlipUsesMpo3(Adapter);
    DxgkMpoPrimaryPlane(&Entry->SrcRect, &Entry->DstRect, &BasePlane);
    /* The driver never shows a buffer of the mode before, and the wait for it would cost the device */
    if ((Entry->CompositorGeneration != 0 && !DxgkVidPnCompositorModeKept(Adapter, Entry->VidPnSourceId)) ||
        (Entry->FlipRevision && Allocation == Queue->MmioCurrentAllocation) ||
        (Entry->FlipRevision && UseMpo3 && !NT_SUCCESS(DxgkpCheckFlipPlane(Adapter, Entry, &BasePlane, &CheckedPost))) ||
        !DxgkpFlipReserve(Adapter, Entry))
    {
        Status = STATUS_GRAPHICS_PRESENT_OCCLUDED;
        goto Cleanup;
    }
    ModeSetGeneration = InterlockedCompareExchange64(&Adapter->ScanoutModeSetGeneration[Queue->VidPnSourceId], 0, 0);
    ASSERT(!Queue->PendingReleased);
    Queue->PendingReleased = Entry->FlipReleased;
    Entry->FlipReleased = NULL;
    Queue->MmioPendingAllocation = Allocation;
    Queue->MmioPendingHandle = Entry->hSource;
    DxgkpAssignScanoutOwner(&Queue->MmioPendingOwner, Entry->Context);
    Entry->SourceAllocation = NULL;
    PinOwned = FALSE;
    for (OverlayIndex = 0; OverlayIndex < Entry->OverlayCount; ++OverlayIndex)
    {
        Queue->MmioPendingOverlays[OverlayIndex] = Entry->Overlays[OverlayIndex];
        Entry->Overlays[OverlayIndex].Allocation = NULL;
        OverlayPinned[OverlayIndex] = FALSE;
    }
    DriverCalled = TRUE;
    /* Out of HDR the metadata is forgotten, so entering it again starts
     * from none. */
    if (!HdrOutput && !Queue->HdrMetadataFromFlip)
        Queue->HdrMetadataApplied = FALSE;

    if (UseMpo3)
    {
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
        BOOLEAN FlipImmediate = FlipCall.Args.Flags.FlipImmediate;
        HANDLE PlaneContext = Entry->Context != NULL ? PresentContext : NULL;

        RtlZeroMemory(&Mpo3Call, sizeof(Mpo3Call));
        Mpo3Call.Adapter = Adapter;
        /* 0: sRGB white at the default SDR white level. */
        BasePlane.SdrWhiteLevel = 0;
        DxgkpMmioMpo3HdrMetadata(&Mpo3Call, Queue, Entry, HdrOutput);
        DxgkpMmioMpo3Plane(&Mpo3Call, 0, &BasePlane, Allocation, Address, PlaneContext,
                           Entry->PresentId, TRUE, FlipImmediate);
        PlaneCount = 1;
        for (OverlayIndex = 0; OverlayIndex < Entry->OverlayCount; ++OverlayIndex)
        {
            DxgkpMmioMpo3Plane(&Mpo3Call, PlaneCount++, &Queue->MmioPendingOverlays[OverlayIndex],
                               Queue->MmioPendingOverlays[OverlayIndex].Allocation,
                               OverlayAddress[OverlayIndex], PlaneContext,
                               Entry->PresentId, TRUE, FlipImmediate);
        }
        for (Other = 0; Other < RetiredCount; ++Other)
        {
            const DXGKRNL_PRESENT_OVERLAY *Current = &Queue->MmioCurrentOverlays[Retired[Other]];

            DxgkpMmioMpo3Plane(&Mpo3Call, PlaneCount++, Current, Current->Allocation,
                               DxgkVidMmGetAllocationPrimaryAddress(Current->Allocation),
                               PlaneContext, Entry->PresentId, FALSE, FlipImmediate);
        }
        Mpo3Call.Args.VidPnSourceId = Entry->VidPnSourceId;
        Mpo3Call.Args.PlaneCount = PlaneCount;
        Mpo3Call.Args.ppPlanes = Mpo3Call.PlanePointers;
        if (Entry->FlipRevision)
        {
            ASSERT(CheckedPost.Rotation == D3DDDI_ROTATION_IDENTITY);
            ASSERT(CheckedPost.VidPnSourceId == Entry->VidPnSourceId);
            Mpo3Call.PostComposition.Flags.Value = CheckedPost.Flags;
            Mpo3Call.PostComposition.SrcRect = CheckedPost.SrcRect;
            Mpo3Call.PostComposition.DstRect = CheckedPost.DstRect;
            Mpo3Call.PostComposition.Rotation = CheckedPost.Rotation;
            Mpo3Call.Args.pPostComposition = &Mpo3Call.PostComposition;
        }
        else
            Mpo3Call.Args.pPostComposition = DxgkpMmioPostComposition(Adapter, Entry->VidPnSourceId, Entry->CompositorGeneration, &Mpo3Call.PostComposition);
        Status = DxgkSynchronizeScanoutExecution(Adapter, DxgkpSetMmioMpo3, &Mpo3Call, &Synchronized);
        if (NT_SUCCESS(Status))
            Status = Mpo3Call.Status;
        if (Status == STATUS_RETRY && Mpo3Call.Args.OutputFlags.PrePresentNeeded)
        {
            Mpo3Call.Args.InputFlags.RetryAtLowerIrql = 1;
            Mpo3Call.Args.OutputFlags.Value = 0;
            Mpo3Call.ArmSequence = InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[Entry->VidPnSourceId], 0, 0);
            Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3)(
                         Adapter->MiniportDeviceContext, &Mpo3Call.Args);
        }
        /*
         * STATUS_RETRY without PrePresentNeeded means the driver could not
         * queue the flip behind ones still pending.  Those retire at v-sync,
         * so offer the flip again after the next one, a bounded number of
         * times.  A driver that asked for PASSIVE_LEVEL keeps being called
         * there.
         */
        for (FlipRetry = 0;
             Status == STATUS_RETRY && !Mpo3Call.Args.OutputFlags.PrePresentNeeded &&
             FlipRetry < DXGKP_MMIO_FLIP_RETRY_LIMIT;
             FlipRetry++)
        {
            if (!NT_SUCCESS(DxgkpWaitForNextMmioVsync(Queue)))
                break;
            Mpo3Call.Args.OutputFlags.Value = 0;
            for (Other = 0; Other < PlaneCount; ++Other)
                Mpo3Call.Planes[Other].OutputFlags.Value = 0;
            if (Mpo3Call.Args.InputFlags.RetryAtLowerIrql)
            {
                Mpo3Call.ArmSequence = InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[Entry->VidPnSourceId], 0, 0);
                Status = DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3)(
                             Adapter->MiniportDeviceContext, &Mpo3Call.Args);
            }
            else
            {
                Status = DxgkSynchronizeScanoutExecution(Adapter, DxgkpSetMmioMpo3, &Mpo3Call, &Synchronized);
                if (NT_SUCCESS(Status))
                    Status = Mpo3Call.Status;
            }
        }
        FlipCall.ArmSequence = Mpo3Call.ArmSequence;
        WaitPresentId = Entry->PresentId;
        if (NT_SUCCESS(Status))
        {
            if (Mpo3Call.Args.pHDRMetaData != NULL)
            {
                Queue->HdrMetadataApplied = TRUE;
                Queue->HdrMetadataFromFlip =
                    Mpo3Call.HdrMetadata.Type != D3DDDI_HDR_METADATA_TYPE_NONE;
            }
        }
        Mpo3CompleteOnReturn =
            (Mpo3Call.Planes[0].InputFlags.FlipImmediate || Mpo3Call.Planes[0].OutputFlags.FlipConvertedToImmediate)
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_2)
            && !Mpo3Call.Planes[0].OutputFlags.HsyncInterruptCompletion
#endif
            ;
#else
        Status = STATUS_NOT_SUPPORTED;
#endif
    }
    else if (!UseMpo)
    {
        Status = DxgkSynchronizeScanoutExecution(Adapter, DxgkpSetMmioSourceAddress, &FlipCall, &Synchronized);
        if (NT_SUCCESS(Status))
            Status = FlipCall.Status;
    }
    else if (DXGK_CB_FULL(Adapter, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay) == NULL)
    {
        Status = STATUS_NOT_SUPPORTED;
    }
    else
    {
        RtlZeroMemory(&OverlayCall, sizeof(OverlayCall));
        OverlayCall.Adapter = Adapter;
        OverlayCall.Planes[0].LayerIndex = 0;
        OverlayCall.Planes[0].Enabled = TRUE;
        OverlayCall.Planes[0].AllocationSegment = Allocation->SegmentId;
        OverlayCall.Planes[0].AllocationAddress = Address;
        OverlayCall.Planes[0].hAllocation = Allocation->MiniportHandle;
        DxgkMpoAttributes(&BasePlane, &OverlayCall.Planes[0].PlaneAttributes);
        PlaneCount = 1;
        for (OverlayIndex = 0; OverlayIndex < Entry->OverlayCount; ++OverlayIndex)
        {
            const DXGKRNL_PRESENT_OVERLAY *Pending = &Queue->MmioPendingOverlays[OverlayIndex];
            DXGK_MULTIPLANE_OVERLAY_PLANE *Plane = &OverlayCall.Planes[PlaneCount++];

            Plane->LayerIndex = Pending->LayerIndex;
            Plane->Enabled = TRUE;
            Plane->AllocationSegment = Pending->Allocation->SegmentId;
            Plane->AllocationAddress = OverlayAddress[OverlayIndex];
            Plane->hAllocation = Pending->Allocation->MiniportHandle;
            DxgkMpoAttributes(Pending, &Plane->PlaneAttributes);
        }
        for (Other = 0; Other < RetiredCount; ++Other)
        {
            const DXGKRNL_PRESENT_OVERLAY *Current = &Queue->MmioCurrentOverlays[Retired[Other]];
            DXGK_MULTIPLANE_OVERLAY_PLANE *Plane = &OverlayCall.Planes[PlaneCount++];

            Plane->LayerIndex = Current->LayerIndex;
            Plane->Enabled = FALSE;
            Plane->AllocationSegment = Current->Allocation->SegmentId;
            Plane->AllocationAddress = DxgkVidMmGetAllocationPrimaryAddress(Current->Allocation);
            Plane->hAllocation = Current->Allocation->MiniportHandle;
            DxgkMpoAttributes(Current, &Plane->PlaneAttributes);
        }
        OverlayCall.Args.VidPnSourceId = Entry->VidPnSourceId;
        if (Entry->Context != NULL)
        {
            OverlayCall.Args.ContextCount = 1;
            OverlayCall.Args.Context[0] = PresentContext;
        }
        OverlayCall.Args.PlaneCount = PlaneCount;
        OverlayCall.Args.pPlanes = OverlayCall.Planes;
        OverlayCall.Args.Flags.FlipImmediate = FlipCall.Args.Flags.FlipImmediate;
        OverlayCall.Args.Flags.FlipOnNextVSync = FlipCall.Args.Flags.FlipOnNextVSync;
        Status = DxgkSynchronizeScanoutExecution(Adapter, DxgkpSetMmioOverlays, &OverlayCall, &Synchronized);
        FlipCall.ArmSequence = OverlayCall.ArmSequence;
        if (NT_SUCCESS(Status))
            Status = OverlayCall.Status;
    }
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    DxgkEndKmdTransaction(Adapter);
    KmdTransaction = FALSE;

    if (Mpo3CompleteOnReturn)
    {
        ObservedSequence = InterlockedCompareExchange64(&Adapter->VsyncScanoutSequence[Queue->VidPnSourceId], 0, 0);
        Status = STATUS_SUCCESS;
    }
    else
    {
        Status = DxgkpWaitForMmioScanout(Queue, Entry, ResetGeneration, TRUE, FlipCall.ArmSequence + 1, TRUE, Address, WaitPresentId, &ObservedSequence);
    }
    if (NT_SUCCESS(Status))
    {
        Displaced = Queue->MmioCurrentAllocation;
        DxgkpEndScanoutRead(&Queue->CurrentReleased);
        Queue->CurrentReleased = Queue->PendingReleased;
        Queue->PendingReleased = NULL;

        /* The latched list shows exactly this flip's planes. */
        RtlCopyMemory(DisplacedOverlays, Queue->MmioCurrentOverlays, sizeof(DisplacedOverlays));
        RtlCopyMemory(Queue->MmioCurrentOverlays, Queue->MmioPendingOverlays, sizeof(DisplacedOverlays));
        RtlZeroMemory(Queue->MmioPendingOverlays, sizeof(Queue->MmioPendingOverlays));
        Queue->MmioCurrentAllocation = Queue->MmioPendingAllocation;
        Queue->MmioCurrentHandle = Queue->MmioPendingHandle;
        InterlockedExchange(&Queue->DmaFlipActive, FALSE);
        DxgkpReleaseScanoutOwner(&Queue->MmioCurrentOwner);
        Queue->MmioCurrentOwner = Queue->MmioPendingOwner;
        RtlZeroMemory(&Queue->MmioPendingOwner, sizeof(Queue->MmioPendingOwner));
        Queue->MmioPendingAllocation = NULL;
        Queue->MmioPendingHandle = 0;
        Queue->MmioLastFlipSequence = ObservedSequence;
        while (!IsListEmpty(&Queue->MmioUnconfirmedList))
            InsertTailList(&DisplacedFlips, RemoveHeadList(&Queue->MmioUnconfirmedList));
        InterlockedIncrement(&Queue->PresentedFrameCount);
        DxgkpFrameReachedScanout(Adapter, Queue, Epoch);
        if (Entry->FlipRevision)
        {
            ASSERT(Queue->VidPnSourceId < RTL_NUMBER_OF(Entry->Device->PresentStatsCount));
            InterlockedExchange64(&Entry->Device->PresentStatsRefresh[Queue->VidPnSourceId], InterlockedCompareExchange64(&Queue->VBlankCount, 0, 0));
            InterlockedExchange64(&Entry->Device->PresentStatsQpc[Queue->VidPnSourceId], InterlockedCompareExchange64(&Queue->LastVBlankQpc, 0, 0));
            InterlockedIncrement(&Entry->Device->PresentStatsCount[Queue->VidPnSourceId]);
        }
        /* A composed frame is on screen: overlays withdrawn by the miniport
         * may be offered again, subject to its check. */
        if (!Entry->FlipRevision && Entry->OverlayCount == 0 && Queue->VidPnSourceId < 32)
            InterlockedAnd(&Adapter->MpoDisabledSources, ~(LONG)(1UL << Queue->VidPnSourceId));
    }

Cleanup:
    if (KmdTransaction)
        DxgkEndKmdTransaction(Adapter);
    if (!NT_SUCCESS(Status) && DriverCalled)
    {
        DXGKP_VSYNC_SAMPLE Sample;
        LONG64 Sequence;

        /* STATUS_RETRY is the driver saying "not now"; this present fails,
         * but the queue stays open for the next one. */
        if (Status != STATUS_RETRY)
        {
            DxgkFlipCoreRecordFault(&Queue->MmioFault, Status, ModeSetGeneration);
            Queue->MmioFaultClaim = Entry->CompositorGeneration;
            Queue->MmioFaultFromWindow = Entry->FlipRevision != 0;
        }
        DxgkDeviceCompletePresent(Entry->Device, Entry->DeviceWork, DxgkpWindowFlipStatus(Entry, Status));
        (VOID)DxgkpReadVsyncSample(Adapter, Queue->VidPnSourceId, &Sequence, &Sample);
        DXGKRNL_WARN("DxgkpExecuteMmioFlip: PresentId=%llu failed 0x%08lX "
                     "source=0x%X address=0x%I64x observed=0x%I64x "
                     "armed=%I64d sequence=%I64d; %s scanout allocations\n",
                     Entry->PresentId, Status, Entry->hSource, Address.QuadPart,
                     Sample.Address,
                     FlipCall.ArmSequence,
                     Sequence, Status == STATUS_RETRY ? "returning refused" : "retaining");
    }
    if (DriverCalled && Status == STATUS_RETRY)
    {
        ASSERT(Queue->MmioPendingAllocation == Allocation);
        ASSERT(!Entry->SourceAllocation);
        Entry->SourceAllocation = Allocation;
        PinOwned = TRUE;
        Queue->MmioPendingAllocation = NULL;
        Queue->MmioPendingHandle = 0;
        DxgkpReleaseScanoutOwner(&Queue->MmioPendingOwner);
        Entry->FlipReleased = Queue->PendingReleased;
        Queue->PendingReleased = NULL;
        for (OverlayIndex = 0; OverlayIndex < Entry->OverlayCount; ++OverlayIndex)
        {
            Entry->Overlays[OverlayIndex] = Queue->MmioPendingOverlays[OverlayIndex];
            RtlZeroMemory(&Queue->MmioPendingOverlays[OverlayIndex], sizeof(Queue->MmioPendingOverlays[OverlayIndex]));
            OverlayPinned[OverlayIndex] = TRUE;
        }
    }
    if (PinOwned)
        DxgkVidMmReleaseSubmissionResidencyPin(Allocation);
    for (OverlayIndex = 0; OverlayIndex < RXGK_PRESENT_MAX_OVERLAYS; ++OverlayIndex)
    {
        if (OverlayPinned[OverlayIndex])
            DxgkVidMmReleaseSubmissionResidencyPin(Entry->Overlays[OverlayIndex].Allocation);
    }
    if (Entry->FlipTicket)
    {
        DXGKP_VSYNC_SAMPLE Sample;
        LONG64 Sequence;
        BOOLEAN Reliable = NT_SUCCESS(Status) && !Entry->OverlayCount && !Mpo3CompleteOnReturn &&
            DxgkpReadVsyncSample(Adapter, Entry->VidPnSourceId, &Sequence, &Sample) &&
            ((Sample.ReportsAddress && Address.QuadPart && Sample.Address == Address.QuadPart) ||
             (WaitPresentId && Sample.ReportsPresentId && (ULONG64)Sample.PresentId == WaitPresentId));
        DxgkpFlipComplete(Adapter, Entry, NT_SUCCESS(Status), !NT_SUCCESS(Status) && DriverCalled && Status != STATUS_RETRY, Reliable);
        Status = DxgkpWindowFlipStatus(Entry, Status);
    }
    if (ScanoutLease)
        DxgkVidPnReleaseScanoutLease();
    KeReleaseMutex(&Queue->MmioPresentMutex, FALSE);

    if (Binding != NULL)
    {
        NTSTATUS BindingStatus = DxgkVidMmDestroyPresentBinding(Entry->Device, Binding);
        if (!NT_SUCCESS(BindingStatus))
            DXGKRNL_WARN("DxgkpExecuteMmioFlip: binding teardown deferred 0x%08lX\n", BindingStatus);
    }
    DxgkpReleaseScanoutAllocation(Displaced);
    for (OverlayIndex = 0; OverlayIndex < RXGK_PRESENT_MAX_OVERLAYS; ++OverlayIndex)
        DxgkpReleaseScanoutAllocation(DisplacedOverlays[OverlayIndex].Allocation);
    DxgkpReleaseUnconfirmedFlipList(&DisplacedFlips);
    DxgkpDeliverMpoPostPresent(Adapter, Queue);
    return Status;
}

static NTSTATUS
DxgkpExecuteMmioFlip(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_QUEUE Queue,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    BOOLEAN RefusedByReset;
    BOOLEAN RetriedOpen = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    for (;;)
    {
        Status = DxgkpExecuteMmioFlipOnce(Adapter, Queue, Entry, &RefusedByReset);
        if (!RefusedByReset)
            return DxgkpWindowFlipStatus(Entry, Status);
        ASSERT(Status == STATUS_DELETE_PENDING);
        if (!DxgkpWaitOutResetForFlip(Adapter, Entry, &RetriedOpen))
        {
            DxgkpDestroyMmioFlipBinding(Entry);
            return Status;
        }
    }
}

static VOID
DxgkpDereferenceOrderedMmioFlip(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    if (InterlockedDecrement(&Entry->MmioFlipReferences) != 0)
        return;
    DxgkpReleasePresentEntry(Entry);
    ExFreePoolWithTag(Entry, TAG_DXGK_PRESENT);
}

/* Arms and confirms ordered flips in admission order. Each entry carries
 * the present-queue reference taken when its context work retired; release
 * it only after this drainer's last access to the queue. */
static VOID
NTAPI
DxgkpMmioFlipWorker(
    _In_ PVOID Parameter)
{
    PDXGKRNL_PRESENT_QUEUE Queue = Parameter;
    PDXGKRNL_ADAPTER Adapter = Queue->Adapter;
    PDXGKRNL_PRESENT_ENTRY Entry;
    BOOLEAN QueuesHeld = FALSE;
    KIRQL OldIrql;
    NTSTATUS Status;

    for (;;)
    {
        KeAcquireSpinLock(&Queue->MmioFlipLock, &OldIrql);
        Entry = NULL;
        if (!IsListEmpty(&Queue->MmioFlipList))
        {
            Entry = CONTAINING_RECORD(RemoveHeadList(&Queue->MmioFlipList),
                                      DXGKRNL_PRESENT_ENTRY, MmioFlipEntry);
        }
        else
        {
            InterlockedExchange(&Queue->MmioFlipWorkQueued, 0);
        }
        KeReleaseSpinLock(&Queue->MmioFlipLock, OldIrql);
        if (QueuesHeld)
            DxgkpReleasePresentQueues(Adapter);
        if (Entry == NULL)
            return;
        QueuesHeld = TRUE;

        Status = DxgkpRetakeSharedSurface(Adapter, Entry);
        if (NT_SUCCESS(Status))
            Status = DxgkpExecuteMmioFlip(Adapter, Queue, Entry);
        else if (Status == STATUS_GRAPHICS_PRESENT_OCCLUDED && Entry->FlipCompletion == NULL)
            DxgkDisplayRequestDesktopFrame(Adapter);
        DxgkpLetGoOfSharedSurface(Entry);
        DxgkDeviceCompletePresent(Entry->Device, Entry->DeviceWork, Status);
        if (Entry->FlipCompletion)
            Entry->FlipCompletion->Status = Status;
        if (!NT_SUCCESS(Status) &&
            Status != STATUS_GRAPHICS_PRESENT_OCCLUDED &&
            Status != STATUS_CANCELLED)
        {
            DXGKRNL_WARN("DxgkpMmioFlipWorker: present %llu failed 0x%08lX\n",
                         Entry->PresentId, Status);
        }
        DxgkpDereferenceOrderedMmioFlip(Entry);
    }
}

static NTSTATUS NTAPI
DxgkpExecuteOrderedMmioFlip(
    _Inout_ PVOID CallbackContext)
{
    PDXGKRNL_PRESENT_ENTRY Entry = CallbackContext;
    PDXGKRNL_ADAPTER Adapter;
    PDXGKRNL_PRESENT_QUEUE Queue;
    KIRQL OldIrql;

    if (Entry == NULL || Entry->Device == NULL)
        return STATUS_INVALID_PARAMETER;
    Adapter = Entry->Device->Adapter;
    if (Adapter == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DELETE_PENDING;
    if (Adapter->PresentQueues == NULL ||
        Entry->VidPnSourceId >= Adapter->PresentQueueCount)
    {
        DxgkpReleasePresentQueues(Adapter);
        return STATUS_DEVICE_REMOVED;
    }

    /* The context's earlier work has retired. Waiting here for the flip to
     * reach scanout would stall the shared context-order worker for up to
     * a refresh period, starving every other context of dispatch and
     * retirement. Hand the flip, its present-queue reference and its
     * present completion to the queue's drainer instead. */
    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)
                [Entry->VidPnSourceId];
    InterlockedExchange(&Entry->MmioFlipReferences, 2);
    KeAcquireSpinLock(&Queue->MmioFlipLock, &OldIrql);
    InsertTailList(&Queue->MmioFlipList, &Entry->MmioFlipEntry);
    KeReleaseSpinLock(&Queue->MmioFlipLock, OldIrql);
    if (InterlockedCompareExchange(&Queue->MmioFlipWorkQueued, 1, 0) == 0)
    {
        ExInitializeWorkItem(&Queue->MmioFlipWorkItem, DxgkpMmioFlipWorker, Queue);
        ExQueueWorkItem(&Queue->MmioFlipWorkItem, CriticalWorkQueue);
    }
    return STATUS_SUCCESS;
}

static VOID NTAPI
DxgkpReleaseOrderedMmioFlip(
    _Inout_ PVOID CallbackContext,
    _In_ NTSTATUS CompletionStatus)
{
    PDXGKRNL_PRESENT_ENTRY Entry = CallbackContext;

    if (Entry == NULL)
        return;
    /* A handed-off flip completes its present after scanout. */
    if (InterlockedCompareExchange(&Entry->MmioFlipReferences, 0, 0) != 0)
    {
        DxgkpDereferenceOrderedMmioFlip(Entry);
        return;
    }
    if (CompletionStatus == STATUS_PENDING)
        CompletionStatus = STATUS_CANCELLED;
    if (Entry->FlipCompletion)
        Entry->FlipCompletion->Status = CompletionStatus;
    DxgkDeviceCompletePresent(Entry->Device, Entry->DeviceWork, CompletionStatus);
    if (!NT_SUCCESS(CompletionStatus) &&
        CompletionStatus != STATUS_GRAPHICS_PRESENT_OCCLUDED &&
        CompletionStatus != STATUS_CANCELLED)
    {
        DXGKRNL_WARN("DxgkpReleaseOrderedMmioFlip: present %llu failed 0x%08lX\n",
                     Entry->PresentId, CompletionStatus);
    }
    DxgkpReleasePresentEntry(Entry);
    ExFreePoolWithTag(Entry, TAG_DXGK_PRESENT);
}

static NTSTATUS
DxgkpPrepareDetachedDesktopPresent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    UNREFERENCED_PARAMETER(Adapter);

    if (Entry->Type != DxgkPresentTypeFlip ||
        !Entry->SharedSurface.HeadlessDesktop)
        return STATUS_SUCCESS;

    /* A detached desktop has no VidPN path: no flip scans out and its shared primary is outside the miniport contract. */
    ASSERT(!Entry->SharedSurface.VidPnCommitted);
    return STATUS_GRAPHICS_PRESENT_OCCLUDED;
}

/* A display-only adapter never starts submitting DMA; it is shown the frames of other adapters as copies */
static BOOLEAN
DxgkpPresentSubmitStopping(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ASSERT(Adapter->MiniportContext != NULL);
    return !Adapter->MiniportContext->IsDisplayOnlyDriver &&
           InterlockedCompareExchange(&Adapter->SubmitDmaStopping, 0, 0) != 0;
}

static NTSTATUS
DxgkpCheckPresentAdmission(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    if (PsIsThreadTerminating(PsGetCurrentThread()))
        return STATUS_THREAD_IS_TERMINATING;
    if (Adapter->State != DxgkAdapterStateStarted ||
        InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 ||
        DxgkpPresentSubmitStopping(Adapter))
        return STATUS_DELETE_PENDING;
    if (InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 ||
        InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE ||
        (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0))
        return STATUS_DEVICE_REMOVED;
    return STATUS_SUCCESS;
}

VOID
DxgkpForgetSharedSurface(
    _Inout_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot)
{
    Snapshot->Adapter = NULL;
    Snapshot->PrimaryAllocation = NULL;
    Snapshot->ShadowAllocation = NULL;
    Snapshot->RundownHeld = FALSE;
}

static NTSTATUS
DxgkpRenewQueuedPresent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    const DXGKP_SOURCE_SCAN_STATE *State = DxgkpSourceScanState(Adapter, Entry->VidPnSourceId);
    ULONG64 Generation = Entry->SharedSurface.Generation;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID PrimarySourceId = Entry->SharedSurface.VidPnSourceId;
    BOOLEAN UsesPrimary = Entry->SourceIsSharedPrimary || Entry->DestinationIsSharedPrimary;
    BOOLEAN UsesShadow = Entry->SourceIsSharedShadow || Entry->DestinationIsSharedShadow;
    BOOLEAN ShowsSource = Entry->Type == DxgkPresentTypeFlip || UsesPrimary ||
                          Adapter->MiniportContext->IsDisplayOnlyDriver || DXGK_CB_FULL(Adapter, DxgkDdiPresent) == NULL;

    PAGED_CODE();
    ASSERT(Entry->UsesSharedSurface);
    ASSERT(!Entry->SharedSurface.RundownHeld);
    ASSERT(Entry->SharedSurface.PrimaryAllocation == NULL);
    ASSERT(Entry->SharedSurface.ShadowAllocation == NULL);
    ASSERT(Generation <= Adapter->SharedSurfaceGeneration);
    ASSERT(State->Generation <= Adapter->SharedSurfaceGeneration);
    if (!NT_SUCCESS(DxgkpCaptureSharedSurface(Adapter, &Entry->SharedSurface)))
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    if (ShowsSource && (State->PathLost || Generation < State->Generation))
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    if (Generation == Entry->SharedSurface.Generation)
        return STATUS_SUCCESS;
    if (Entry->Type == DxgkPresentTypeFlip)
        return UsesPrimary || UsesShadow ? STATUS_GRAPHICS_PRESENT_OCCLUDED : STATUS_SUCCESS;
    if ((Entry->SourceIsSharedPrimary && Entry->SourceAllocation != Entry->SharedSurface.PrimaryAllocation) ||
        (Entry->DestinationIsSharedPrimary && Entry->DestinationAllocation != Entry->SharedSurface.PrimaryAllocation) ||
        (Entry->SourceIsSharedShadow && Entry->SourceAllocation != Entry->SharedSurface.ShadowAllocation) ||
        (Entry->DestinationIsSharedShadow && Entry->DestinationAllocation != Entry->SharedSurface.ShadowAllocation) ||
        (UsesPrimary && PrimarySourceId != Entry->SharedSurface.VidPnSourceId))
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    return STATUS_SUCCESS;
}

static VOID
DxgkpLetGoOfSharedSurface(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    DXGKRNL_SHARED_SURFACE_SNAPSHOT Held = Entry->SharedSurface;

    ASSERT(!Held.RundownHeld || Entry->UsesSharedSurface);
    DxgkpForgetSharedSurface(&Entry->SharedSurface);
    DxgkpReleaseSharedSurfaceSnapshot(&Held);
}

static NTSTATUS
DxgkpRetakeSharedSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    PVOID WaitObjects[2] = { &Adapter->SharedPrimaryMutex, &Adapter->PresentStopEvent };
    BOOLEAN Held;
    NTSTATUS Status;

    PAGED_CODE();
    if (!Entry->UsesSharedSurface || Entry->SharedSurface.RundownHeld)
        return STATUS_SUCCESS;
    while (KeWaitForMultipleObjects(ARRAYSIZE(WaitObjects), WaitObjects, WaitAny, Executive, KernelMode, FALSE, NULL, NULL) != STATUS_WAIT_0)
    {
        Status = DxgkpCheckPresentAdmission(Adapter, Entry);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Held = ExAcquireRundownProtection(&Adapter->SharedSurfaceRundown);
    KeReleaseMutex(&Adapter->SharedPrimaryMutex, FALSE);
    if (!Held)
        return STATUS_DELETE_PENDING;
    return DxgkpRenewQueuedPresent(Adapter, Entry);
}

static NTSTATUS
DxgkpRejectPresent(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry,
    _In_ PDXGKRNL_DEVICE_WORK DeviceWork,
    _In_ NTSTATUS Status)
{
    ASSERT(!NT_SUCCESS(Status));
    DxgkDeviceWorkDestroy(DeviceWork);
    DxgkpReleasePresentEntry(Entry);
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

/* ========================================================================
 * DxgkpQueuePresent
 *
 * Enqueues a present into the per-VidPnSource FIFO.
 *
 * For display-only adapters with IMMEDIATE flip interval, the present
 * is executed synchronously (bypassing the queue) since there is no
 * hardware flip to synchronise with VSync.
 *
 * IRQL: PASSIVE_LEVEL
 * ====================================================================== */
NTSTATUS
DxgkpQueuePresent(
    _In_  PDXGKRNL_ADAPTER         Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry,
    _Out_ ULONG64                  *OutPresentId)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    PDXGKRNL_DEVICE_WORK DeviceWork = NULL;
    LARGE_INTEGER WaitTimeout;
    PVOID WaitObjects[2];
    BOOLEAN PathLost = FALSE;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();

    if (OutPresentId == NULL)
    {
        DxgkpReleasePresentEntry(Entry);
        return STATUS_INVALID_PARAMETER;
    }
    *OutPresentId = 0;

    if (Adapter == NULL || Entry == NULL || Entry->Device == NULL || Entry->Device->Adapter != Adapter || (Entry->Context != NULL && Entry->Context->Device != Entry->Device))
    {
        DxgkpReleasePresentEntry(Entry);
        return STATUS_INVALID_PARAMETER;
    }
    if ((Entry->hSource != 0 && (Entry->SourceAllocation == NULL || Entry->SourceAllocation->Adapter != Adapter)) || (Entry->hDestination != 0 && (Entry->DestinationAllocation == NULL || Entry->DestinationAllocation->Adapter != Adapter)))
    {
        DxgkpReleasePresentEntry(Entry);
        return STATUS_INVALID_HANDLE;
    }
    if (InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE || (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0))
    {
        DxgkpReleasePresentEntry(Entry);
        return STATUS_DEVICE_REMOVED;
    }

    Entry->UsesSharedSurface = Entry->SharedSurface.RundownHeld;
    ASSERT(Entry->UsesSharedSurface || Entry->Type != DxgkPresentTypeFlip);
    Status = DxgkpPrepareDetachedDesktopPresent(Adapter, Entry);
    if (!NT_SUCCESS(Status))
    {
        DxgkpReleasePresentEntry(Entry);
        return Status;
    }

    if (!DxgkpAcquirePresentQueues(Adapter))
    {
        DxgkpReleasePresentEntry(Entry);
        return STATUS_DELETE_PENDING;
    }

    if (Adapter->State != DxgkAdapterStateStarted || InterlockedCompareExchange(&Adapter->SubmitDmaStopping, 0, 0) != 0)
    {
        DxgkpReleasePresentQueues(Adapter);
        DxgkpReleasePresentEntry(Entry);
        return STATUS_DELETE_PENDING;
    }

    if (Adapter->PresentQueues == NULL || Adapter->PresentQueueCount == 0)
    {
        DXGKRNL_ERR("DxgkpQueuePresent: no present queues initialised\n");
        DxgkpReleasePresentQueues(Adapter);
        DxgkpReleasePresentEntry(Entry);
        return STATUS_DEVICE_NOT_READY;
    }

    /* Validate VidPn source index. */
    if (Entry->VidPnSourceId >= Adapter->PresentQueueCount)
    {
        DXGKRNL_ERR("DxgkpQueuePresent: VidPnSourceId %u >= queue count %lu\n",
                    Entry->VidPnSourceId, Adapter->PresentQueueCount);
        DxgkpReleasePresentQueues(Adapter);
        DxgkpReleasePresentEntry(Entry);
        return STATUS_INVALID_PARAMETER;
    }

    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[Entry->VidPnSourceId];
    DxgkpCapturePresentWrites(Entry);
    if (Entry->DoNotWait)
    {
        Status = DxgkpWaitForPresentWrites(Entry, TRUE);
        if (!NT_SUCCESS(Status))
        {
            DxgkpReleasePresentQueues(Adapter);
            DxgkpReleasePresentEntry(Entry);
            return Status == STATUS_GRAPHICS_ALLOCATION_BUSY ? STATUS_DEVICE_BUSY : Status;
        }
    }
    Status = DxgkDeviceWorkCreate(Entry->Device, FALSE, &DeviceWork);
    if (!NT_SUCCESS(Status))
    {
        DxgkpReleasePresentQueues(Adapter);
        DxgkpReleasePresentEntry(Entry);
        return Status;
    }

    /*
     * For display-only adapters, execute the present immediately and
     * inline — there is no hardware flip, so queueing adds latency
     * without benefit.  The periodic timer in display.c still runs as a
     * fallback for any pixels not pushed via the present queue.
     */
    if (Adapter->MiniportContext->IsDisplayOnlyDriver &&
        Entry->FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE)
    {
        /* Assign a present ID even for immediate presents. */
        if (InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE || (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0))
        {
            DxgkDeviceWorkDestroy(DeviceWork);
            DxgkpReleasePresentQueues(Adapter);
            DxgkpReleasePresentEntry(Entry);
            return STATUS_DEVICE_REMOVED;
        }
        Status = DxgkDeviceWorkActivate(DeviceWork);
        if (!NT_SUCCESS(Status))
        {
            DxgkDeviceWorkDestroy(DeviceWork);
            DxgkpReleasePresentQueues(Adapter);
            DxgkpReleasePresentEntry(Entry);
            return Status;
        }
        Entry->DeviceWork = DeviceWork;
        DeviceWork = NULL;
        Entry->PresentId = InterlockedIncrement64(&Queue->NextPresentId);
        *OutPresentId = Entry->PresentId;

        Status = DxgkpExecuteDodPresent(Adapter, Entry);
        Status = DxgkpCompleteRedirectedBltPresent(Entry, Status);
        DxgkDeviceCompletePresent(Entry->Device, Entry->DeviceWork, Status);
        DxgkpReleasePresentEntry(Entry);
        DxgkpReleasePresentQueues(Adapter);
        return Status;
    }

    /* --- Enqueue into the circular FIFO --------------------------------- */

    /* Completion wakes producers; the timeout also observes device teardown. */
    WaitTimeout.QuadPart = -100 * 10000;
    WaitObjects[0] = &DxgkDevicePresentLimitForSource(&Entry->Device->PresentLimit, Entry->VidPnSourceId)->AvailableEvent;
    WaitObjects[1] = &Adapter->PresentStopEvent;
    for (;;)
    {
        Status = DxgkpCheckPresentAdmission(Adapter, Entry);
        if (!NT_SUCCESS(Status))
            goto RejectPresent;
        if (DxgkPresentLimitCoreTryReserve(DxgkDevicePresentLimitForSource(&Entry->Device->PresentLimit, Entry->VidPnSourceId)))
            break;
        if (Entry->DoNotWait)
        {
            Status = STATUS_DEVICE_BUSY;
            goto RejectPresent;
        }
        DxgkpLetGoOfSharedSurface(Entry);
        KeWaitForMultipleObjects(ARRAYSIZE(WaitObjects), WaitObjects, WaitAny, Executive, KernelMode, FALSE, &WaitTimeout, NULL);
    }
    Entry->PresentLimitReservationOwned = TRUE;

    while (Entry->Context != NULL && Entry->Context->Mms2ContextStream != NULL)
    {
        Status = DxgkpCheckPresentAdmission(Adapter, Entry);
        if (!NT_SUCCESS(Status))
            goto RejectPresent;
        Status = DxgkContextOrderCheckRoom(Entry->Context, DxgkContextOrderRoomWork);
        if (!Entry->DoNotWait && Status == STATUS_DEVICE_BUSY)
        {
            DxgkpLetGoOfSharedSurface(Entry);
            Status = DxgkContextOrderWaitForRoom(Entry->Context, DxgkContextOrderRoomWork,
                                                 KeQueryInterruptTime() + (ULONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS * 10000ULL);
        }
        if (NT_SUCCESS(Status))
            break;
        if (Entry->DoNotWait || Status != STATUS_DEVICE_BUSY)
            goto RejectPresent;
    }

    Status = DxgkpRetakeSharedSurface(Adapter, Entry);
    if (!NT_SUCCESS(Status))
        return DxgkpRejectPresent(Adapter, Entry, DeviceWork, Status);

    if (DxgkpIsMmioFlip(Adapter, Entry))
    {
        PDXGKRNL_PRESENT_ENTRY OrderedEntry = NULL;
        DXGK_FLIP_COMPLETION Completion;

        Status = DxgkDeviceWorkActivate(DeviceWork);
        if (NT_SUCCESS(Status))
            Status = DxgkpBuildMmioFlip(Adapter, Entry);
        if (NT_SUCCESS(Status))
        {
            Entry->PresentId = InterlockedIncrement64(&Queue->NextPresentId);
            *OutPresentId = Entry->PresentId;
            if (Entry->Context != NULL &&
                Entry->Context->Mms2ContextStream != NULL)
            {
                OrderedEntry = ExAllocatePoolWithTag(
                                   NonPagedPool,
                                   sizeof(*OrderedEntry),
                                   TAG_DXGK_PRESENT);
                if (OrderedEntry == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                }
                else
                {
                    *OrderedEntry = *Entry;
                    DxgkpForgetSharedSurface(&OrderedEntry->SharedSurface);
                    OrderedEntry->DeviceWork = DeviceWork;
                    OrderedEntry->MmioFlipReferences = 0;
                    BOOLEAN Wait = Entry->FlipRevision ||
                        (Entry->CompositorGeneration && DxgkpFlipCapable(Adapter) && !Entry->DoNotWait);
                    if (Wait)
                    {
                        KeInitializeEvent(&Completion.Done, NotificationEvent, FALSE);
                        Completion.Status = STATUS_CANCELLED;
                        OrderedEntry->FlipCompletion = &Completion;
                    }
                    Status = DxgkContextOrderAdmitCompletion(
                                 Entry->Context,
                                 OrderedEntry,
                                 DxgkpExecuteOrderedMmioFlip,
                                 DxgkpReleaseOrderedMmioFlip);
                    if (NT_SUCCESS(Status))
                    {
                        DXGKRNL_SHARED_SURFACE_SNAPSHOT Held = Entry->SharedSurface;

                        DeviceWork = NULL;
                        RtlZeroMemory(Entry, sizeof(*Entry));
                        DxgkpReleaseSharedSurfaceSnapshot(&Held);
                        if (Wait)
                        {
                            KeWaitForSingleObject(&Completion.Done, Executive, KernelMode, FALSE, NULL);
                            Status = Completion.Status;
                        }
                    }
                    else
                    {
                        OrderedEntry->DeviceWork = NULL;
                        ExFreePoolWithTag(OrderedEntry, TAG_DXGK_PRESENT);
                    }
                }
            }
            else
            {
                Entry->DeviceWork = DeviceWork;
                DeviceWork = NULL;
                Status = DxgkpExecuteMmioFlip(Adapter, Queue, Entry);
                DxgkDeviceCompletePresent(Entry->Device, Entry->DeviceWork, Status);
            }
        }
        if (DeviceWork != NULL && !NT_SUCCESS(Status))
            DxgkDeviceWorkCompleteWithStatus(DeviceWork, Status);
        DxgkDeviceWorkDestroy(DeviceWork);
        DxgkpReleasePresentEntry(Entry);
        DxgkpReleasePresentQueues(Adapter);
        return Status;
    }

    WaitObjects[0] = &Queue->SpaceAvailableEvent;
    for (;;)
    {
        Status = DxgkpCheckPresentAdmission(Adapter, Entry);
        if (!NT_SUCCESS(Status))
            goto RejectPresent;
        KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
        if (Queue->Count < DXGKRNL_PRESENT_QUEUE_DEPTH)
            break;
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
        if (Entry->DoNotWait)
        {
            Status = STATUS_DEVICE_BUSY;
            goto RejectPresent;
        }
        DxgkpLetGoOfSharedSurface(Entry);
        KeWaitForMultipleObjects(ARRAYSIZE(WaitObjects), WaitObjects, WaitAny, Executive, KernelMode, FALSE, &WaitTimeout, NULL);
        Status = DxgkpRetakeSharedSurface(Adapter, Entry);
        if (!NT_SUCCESS(Status))
            return DxgkpRejectPresent(Adapter, Entry, DeviceWork, Status);
    }

    if (InterlockedCompareExchange(&Entry->Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Entry->Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE || (Entry->Context != NULL && InterlockedCompareExchange(&Entry->Context->Destroying, 0, 0) != 0))
    {
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
        DxgkDeviceWorkDestroy(DeviceWork);
        DxgkpReleasePresentQueues(Adapter);
        DxgkpReleasePresentEntry(Entry);
        return STATUS_DEVICE_REMOVED;
    }

    ASSERT(Entry->SharedSurface.RundownHeld == Entry->UsesSharedSurface);
    Status = DxgkDeviceWorkActivate(DeviceWork);
    if (!NT_SUCCESS(Status))
    {
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
        DxgkDeviceWorkDestroy(DeviceWork);
        DxgkpReleasePresentQueues(Adapter);
        DxgkpReleasePresentEntry(Entry);
        return Status;
    }
    Entry->DeviceWork = DeviceWork;
    DeviceWork = NULL;

    /* Assign a present ID. */
    Entry->PresentId = InterlockedIncrement64(&Queue->NextPresentId);
    *OutPresentId = Entry->PresentId;

    /* Copy the entry into the FIFO slot. */
    Queue->Entries[Queue->Tail] = *Entry;
    DxgkpForgetSharedSurface(&Queue->Entries[Queue->Tail].SharedSurface);
    Entry->Context = NULL;
    Entry->Device = NULL;
    Entry->DeviceWork = NULL;
    Entry->PresentLimitReservationOwned = FALSE;
    Entry->SourceAllocation = NULL;
    Entry->DestinationAllocation = NULL;
    Entry->SourceOpenBindingReference = NULL;
    Entry->DestinationOpenBindingReference = NULL;
    Entry->DstSubRects = NULL;
    Entry->DstSubRectCount = 0;
    Entry->RedirectedBltPresentAdmitted = FALSE;
    Entry->RedirectedBltWork = NULL;
    Queue->Tail = (Queue->Tail + 1) % DXGKRNL_PRESENT_QUEUE_DEPTH;
    Queue->Count++;
    if (Queue->Count == DXGKRNL_PRESENT_QUEUE_DEPTH)
        KeClearEvent(&Queue->SpaceAvailableEvent);

    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    DxgkpReleaseSharedSurfaceSnapshot(&Entry->SharedSurface);
    if (ExAcquireRundownProtection(&Adapter->SharedSurfaceRundown))
    {
        PathLost = DxgkpSourceScanState(Adapter, Entry->VidPnSourceId)->PathLost;
        ExReleaseRundownProtection(&Adapter->SharedSurfaceRundown);
    }
    DxgkVsyncPowerDemand(Adapter);

    /*
     * For immediate flip interval (non-DOD), execute right away rather
     * than waiting for VSync.  This allows full WDDM adapters to present
     * without tearing protection when the application requests it.
     */
    if (PathLost || Entry->FlipInterval == D3DDDI_FLIPINTERVAL_IMMEDIATE)
    {
        NTSTATUS Status;

        Status = DxgkpProcessPresentQueue(Adapter, Entry->VidPnSourceId, Entry->PresentId);
        if (!NT_SUCCESS(Status))
        {
            DxgkpReleasePresentQueues(Adapter);
            return Status;
        }
    }

    DxgkpReleasePresentQueues(Adapter);
    return STATUS_SUCCESS;

RejectPresent:
    return DxgkpRejectPresent(Adapter, Entry, DeviceWork, Status);
}

static NTSTATUS
DxgkpCopyCrossAdapterPresent(
    _In_ PDXGKRNL_ADAPTER DisplayAdapter,
    _In_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    ULONG SourcePitch;
    PVOID SourceVa;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry->Device != NULL);
    ASSERT(Entry->SourceAllocation != NULL);

    if (DxgkVidPnCompositorOccluded(DisplayAdapter, Entry->Device, Entry->VidPnSourceId))
        return STATUS_GRAPHICS_PRESENT_OCCLUDED;
    Status = DxgkpResolveCrossAdapterSource(Entry, &SourceVa, &SourcePitch);
    if (!NT_SUCCESS(Status))
        return Status;
    return DxgkDisplayPresentCrossAdapter(DisplayAdapter,
                                          Entry->VidPnSourceId,
                                          SourceVa,
                                          SourcePitch,
                                          Entry->SourceAllocation->Size,
                                          Entry->DstSubRects,
                                          Entry->DstSubRectCount,
                                          Entry->Moves,
                                          Entry->MoveCount,
                                          Entry->CompositorGeneration);
}

static BOOLEAN
DxgkpSourceVBlankDelivered(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId)
{
    ULONGLONG SynthesizedPeriod;

    return NT_SUCCESS(DxgkpValidateVBlankSource(Adapter, VidPnSourceId, &SynthesizedPeriod)) && SynthesizedPeriod == 0;
}

/* Waits until the display source has no frame of another adapter left, then takes its slot for Entry. */
static NTSTATUS
DxgkpReserveCrossAdapterSlot(
    _In_ PDXGKRNL_ADAPTER DisplayAdapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    PVOID WaitObjects[2] = { &Queue->CrossAdapterLimit.AvailableEvent, &DisplayAdapter->PresentStopEvent };
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry->CrossAdapterQueue == NULL);
    Timeout.QuadPart = -100 * 10000;
    for (;;)
    {
        Status = DxgkpCheckPresentAdmission(DisplayAdapter, Entry);
        if (!NT_SUCCESS(Status))
            return Status;
        if (DxgkPresentLimitCoreTryReserve(&Queue->CrossAdapterLimit))
            break;
        if (Entry->DoNotWait)
            return STATUS_DEVICE_BUSY;
        Status = KeWaitForMultipleObjects(RTL_NUMBER_OF(WaitObjects), WaitObjects, WaitAny, Executive, KernelMode, FALSE, &Timeout, NULL);
        /* The source lost its v-blank with a frame queued: this frame replaces it. */
        if (Status == STATUS_TIMEOUT && !DxgkpSourceVBlankDelivered(DisplayAdapter, Entry->VidPnSourceId))
            (VOID)DxgkpCancelQueuedPresents(DisplayAdapter, Entry->Device, NULL);
    }
    Entry->CrossAdapterQueue = Queue;
    return STATUS_SUCCESS;
}

static NTSTATUS
DxgkpEnqueueCrossAdapterPresent(
    _In_ PDXGKRNL_ADAPTER DisplayAdapter,
    _In_ PDXGKRNL_PRESENT_QUEUE Queue,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    PVOID WaitObjects[2] = { &Queue->SpaceAvailableEvent, &DisplayAdapter->PresentStopEvent };
    LARGE_INTEGER Timeout;
    ULONG SourcePitch;
    PVOID SourceVa;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry->CrossAdapterQueue == Queue);
    ASSERT(Entry->FlipInterval > D3DDDI_FLIPINTERVAL_IMMEDIATE);

    Status = DxgkpResolveCrossAdapterSource(Entry, &SourceVa, &SourcePitch);
    if (!NT_SUCCESS(Status))
        return Status;
    Timeout.QuadPart = -100 * 10000;
    for (;;)
    {
        KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
        /* Device teardown cancels under this lock after it marked the device */
        Status = DxgkpCheckPresentAdmission(DisplayAdapter, Entry);
        if (!NT_SUCCESS(Status))
        {
            KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
            return Status;
        }
        if (Queue->Count < DXGKRNL_PRESENT_QUEUE_DEPTH)
            break;
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
        KeWaitForMultipleObjects(RTL_NUMBER_OF(WaitObjects), WaitObjects, WaitAny, Executive, KernelMode, FALSE, &Timeout, NULL);
    }
    Entry->PresentId = InterlockedIncrement64(&Queue->NextPresentId);
    Queue->Entries[Queue->Tail] = *Entry;
    Queue->Tail = (Queue->Tail + 1) % DXGKRNL_PRESENT_QUEUE_DEPTH;
    Queue->Count++;
    if (Queue->Count == DXGKRNL_PRESENT_QUEUE_DEPTH)
        KeClearEvent(&Queue->SpaceAvailableEvent);
    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    /* The queue owns every reference of the entry now */
    RtlZeroMemory(Entry, sizeof(*Entry));
    DxgkVsyncPowerDemand(DisplayAdapter);
    return STATUS_SUCCESS;
}

/*
 * DxgkPresentCrossAdapter
 *
 * Shows a compositor frame rendered on another adapter.  A synchronized frame
 * is copied by the source's v-blank worker, so the compositor draws its next
 * frame meanwhile; it waits here only while the frame before this one is still
 * queued, because that frame's buffer is the next one it draws into.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPresentCrossAdapter(
    _In_ PDXGKRNL_ADAPTER DisplayAdapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry)
{
    const D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId = Entry->VidPnSourceId;
    const ULONG FlipInterval = min((ULONG)Entry->FlipInterval, 4UL);
    DXGK_CROSS_PRESENT_ACTION Action = DxgkCrossPresentCopy;
    PDXGKRNL_PRESENT_QUEUE Queue;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Entry->Device != NULL);
    ASSERT(Entry->Device->Adapter != DisplayAdapter);
    ASSERT(!Entry->SharedSurface.RundownHeld);

    if (!DxgkpAcquirePresentQueues(DisplayAdapter))
    {
        DxgkpReleasePresentEntry(Entry);
        return STATUS_DELETE_PENDING;
    }
    if (DisplayAdapter->PresentQueues == NULL || VidPnSourceId >= DisplayAdapter->PresentQueueCount)
    {
        Status = DisplayAdapter->PresentQueues == NULL ? STATUS_DEVICE_NOT_READY : STATUS_INVALID_PARAMETER;
        DxgkpReleasePresentEntry(Entry);
        DxgkpReleasePresentQueues(DisplayAdapter);
        return Status;
    }
    Queue = &((PDXGKRNL_PRESENT_QUEUE)DisplayAdapter->PresentQueues)[VidPnSourceId];

    Status = DxgkpReserveCrossAdapterSlot(DisplayAdapter, Queue, Entry);
    if (NT_SUCCESS(Status))
    {
        Action = DxgkPresentCrossAdapterAction(FlipInterval, DxgkpSourceVBlankDelivered(DisplayAdapter, VidPnSourceId));
        if (Action == DxgkCrossPresentQueue)
            Status = DxgkpEnqueueCrossAdapterPresent(DisplayAdapter, Queue, Entry);
        else
            Status = DxgkpCopyCrossAdapterPresent(DisplayAdapter, Entry);
    }
    DxgkpReleasePresentEntry(Entry);
    for (Index = 0; NT_SUCCESS(Status) && Action == DxgkCrossPresentCopyThenWait && Index < FlipInterval; ++Index)
        (VOID)DxgkpWaitForVerticalBlank(DisplayAdapter, NULL, VidPnSourceId, 0, NULL);
    DxgkpReleasePresentQueues(DisplayAdapter);
    return Status;
}

/* ========================================================================
 * DxgkpProcessPresentQueue
 *
 * Dequeues and executes the head present from the specified queue.
 * For VSync-synchronized presents, checks that enough VBlanks have
 * elapsed before executing.
 *
 * IRQL: PASSIVE_LEVEL (called from work-item or direct call)
 * ====================================================================== */
static NTSTATUS NTAPI
DxgkpProcessPresentQueueLocked(_In_ PVOID Context)
{
    PDXGKP_PRESENT_QUEUE_RUN Run = Context;
    PDXGKRNL_PRESENT_QUEUE Queue = Run->Queue;
    PDXGKRNL_ADAPTER Adapter = Queue->Adapter;
    const DXGKP_SOURCE_SCAN_STATE *State;
    DXGKRNL_PRESENT_ENTRY Entry;
    BOOLEAN Late;
    KIRQL OldIrql;
    LONG Epoch;
    NTSTATUS Status;

    /* Admission may have closed while this caller waited for the executor. */

    ASSERT(Context != NULL);
    if (InterlockedCompareExchange(&Adapter->PresentQueueStopping, 0, 0) != 0 || DxgkpPresentSubmitStopping(Adapter))
        return STATUS_DELETE_PENDING;

    DxgkpCheckSubmittedFlip(Adapter, Queue);

    /* --- Dequeue the head entry under the spinlock ---------------------- */

    KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);

    if (Queue->Count == 0)
    {
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
        return STATUS_NO_MORE_ENTRIES;
    }

    if (!ExAcquireRundownProtection(&Adapter->SharedSurfaceRundown))
    {
        KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
        return STATUS_PENDING;
    }
    State = DxgkpSourceScanState(Adapter, Queue->VidPnSourceId);

    /*
     * VSync gate: for flip presents with FlipInterval > 0, check that
     * at least FlipInterval VBlanks have elapsed since the last present.
     */
    {
        PDXGKRNL_PRESENT_ENTRY Head = &Queue->Entries[Queue->Head];

        Late = State->PathLost || (Head->Type == DxgkPresentTypeFlip && Head->CrossAdapterQueue == NULL &&
                                   Head->SharedSurface.Generation < State->Generation);
        if (!Late && Head->FlipInterval > D3DDDI_FLIPINTERVAL_IMMEDIATE)
        {
            if (!DxgkPresentIntervalElapsed(Queue->VBlankCount, Queue->LastPresentVBlank, (ULONG)Head->FlipInterval))
            {
                /* Not time yet — leave the entry queued. */
                KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
                ExReleaseRundownProtection(&Adapter->SharedSurfaceRundown);
                return STATUS_PENDING;
            }
        }
    }

    /* Copy the entry out and advance the head pointer. */
    Entry = Queue->Entries[Queue->Head];
    RtlZeroMemory(&Queue->Entries[Queue->Head], sizeof(Queue->Entries[Queue->Head]));
    Queue->Head = (Queue->Head + 1) % DXGKRNL_PRESENT_QUEUE_DEPTH;
    Queue->Count--;
    KeSetEvent(&Queue->SpaceAvailableEvent, IO_NO_INCREMENT, FALSE);
    if (!Late)
        Queue->LastPresentVBlank = Queue->VBlankCount;

    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);

    ASSERT(Entry.PresentId != 0);
    Run->PresentId = Entry.PresentId;
    ASSERT(!Entry.UsesSharedSurface || Entry.CrossAdapterQueue == NULL);
    if (Entry.UsesSharedSurface)
    {
        BOOLEAN Changed = State->PathLost || Entry.SharedSurface.Generation != Adapter->SharedSurfaceGeneration;

        Status = DxgkpRenewQueuedPresent(Adapter, &Entry);
        ASSERT(Entry.SharedSurface.RundownHeld);
        Run->Dropped = !NT_SUCCESS(Status) && Changed;
    }
    else
    {
        ExReleaseRundownProtection(&Adapter->SharedSurfaceRundown);
        Status = STATUS_SUCCESS;
    }

    /* --- Execute the present ------------------------------------------- */

    Epoch = InterlockedCompareExchange(&Queue->HiddenEpoch, 0, 0);
    if (Entry.Device == NULL || InterlockedCompareExchange(&Entry.Device->Destroying, 0, 0) != 0 || InterlockedCompareExchange(&Entry.Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE || (Entry.Context != NULL && InterlockedCompareExchange(&Entry.Context->Destroying, 0, 0) != 0))
    {
        Status = STATUS_DEVICE_REMOVED;
    }
    else if (Entry.CrossAdapterQueue != NULL)
    {
        ASSERT(Entry.CrossAdapterQueue == Queue);
        ASSERT(Entry.Device->Adapter != Adapter);
        Status = DxgkpCopyCrossAdapterPresent(Adapter, &Entry);
        if (!NT_SUCCESS(Status))
            DXGKRNL_TRACE("DxgkpProcessPresentQueue: cross-adapter frame %I64u not shown, 0x%08lX\n", Entry.PresentId, Status);
        /* A frame that lost its output is dropped; it does not fault the device that rendered it. */
        DxgkpReleasePresentEntry(&Entry);
        return Status;
    }
    else if (!NT_SUCCESS(Status))
    {
        ASSERT(Status == STATUS_GRAPHICS_PRESENT_OCCLUDED);
    }
    else if (Adapter->MiniportContext->IsDisplayOnlyDriver)
    {
        Status = DxgkpExecuteDodPresent(Adapter, &Entry);
    }
    else
    {
        DXGK_PRESENT_DISPATCH *Dispatch = NULL;

        if (Entry.Context && Entry.Context->VirtualAddressing)
            Dispatch = DxgkpPreparePresentDispatch(&Entry, Epoch);
        if (Entry.Context && Entry.Context->VirtualAddressing && !Dispatch)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
            Status = DxgkpExecuteFullPresent(Adapter, &Entry, Dispatch);
        if (Dispatch)
        {
            if (Dispatch->Admitted)
            {
                ASSERT(NT_SUCCESS(Status));
                ASSERT(!Entry.DeviceWork);
                DxgkpReleaseSharedSurfaceSnapshot(&Entry.SharedSurface);
                DxgkpReleasePresentDispatch(Dispatch);
                return Status;
            }
            ASSERT(ReadAcquire(&Dispatch->References) == 1);
            ExFreePoolWithTag(Dispatch, TAG_DXGK_PRESENT);
        }

        /*
         * If the full WDDM present path is not supported (e.g., the
         * miniport has no DxgkDdiPresent), fall back to the DOD path
         * if a shadow framebuffer is available.
         */
        if (Status == STATUS_NOT_SUPPORTED &&
            DXGK_CB_FULL(Adapter, DxgkDdiPresent) == NULL &&
            Entry.SharedSurface.RundownHeld && Entry.SharedSurface.ShadowFb != NULL)
        {
            Status = DxgkpExecuteDodPresent(Adapter, &Entry);
        }
    }

    Status = DxgkpCompleteRedirectedBltPresent(&Entry, Status);
    DxgkDeviceCompletePresent(Entry.Device, Entry.DeviceWork, Status);

    if (NT_SUCCESS(Status))
        DxgkpAccountPresent(Adapter, Queue, &Entry, Epoch, NULL);

    if (!NT_SUCCESS(Status) && Status != STATUS_NOT_SUPPORTED && Status != STATUS_GRAPHICS_PRESENT_OCCLUDED)
    {
        DXGKRNL_WARN("DxgkpProcessPresentQueue: present execution "
                     "returned 0x%08lX\n", Status);
    }

    DxgkpReleasePresentEntry(&Entry);

    return Status;
}

static NTSTATUS
DxgkpRunPresentQueueHead(
    _In_ PDXGKRNL_ADAPTER                  Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId,
    _Out_ PULONG64                         PresentId,
    _Out_ PBOOLEAN                         Dropped)
{
    DXGKP_PRESENT_QUEUE_RUN Run = {0};
    NTSTATUS Status;
    PAGED_CODE();

    *PresentId = 0;
    *Dropped = FALSE;
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return STATUS_DELETE_PENDING;

    if (DxgkpPresentSubmitStopping(Adapter))
    {
        DxgkpReleasePresentQueues(Adapter);
        return STATUS_DELETE_PENDING;
    }

    if (Adapter->PresentQueues == NULL)
    {
        DxgkpReleasePresentQueues(Adapter);
        return STATUS_INVALID_PARAMETER;
    }

    if (VidPnSourceId >= Adapter->PresentQueueCount)
    {
        DxgkpReleasePresentQueues(Adapter);
        return STATUS_INVALID_PARAMETER;
    }

    Run.Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];

    /* Serialize dequeue AND execution. The spinlock alone lets the direct
     * immediate caller and the vblank worker submit adjacent frames backwards.
     * This is a passive mutex: execution can wait for GPU work or a vblank,
     * whose DPC and retirement paths do not acquire this mutex. */
    Status = DxgkPresentQueueCoreProcess(&Run.Queue->ExecutionMutex,
                                       DxgkpProcessPresentQueueLocked,
                                       &Run);
    ASSERT(!Run.Dropped || Run.PresentId != 0);
    *PresentId = Run.PresentId;
    *Dropped = Run.Dropped;
    DxgkpReleasePresentQueues(Adapter);
    return Status;
}

NTSTATUS
DxgkpProcessPresentQueue(
    _In_ PDXGKRNL_ADAPTER                  Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId,
    _In_ ULONG64                           OwnPresentId)
{
    BOOLEAN Dropped, FrameWanted = FALSE;
    ULONG64 PresentId;
    NTSTATUS Status;

    ASSERT(OwnPresentId != 0);
    do
    {
        Status = DxgkpRunPresentQueueHead(Adapter, VidPnSourceId, &PresentId, &Dropped);
        if (Dropped && PresentId != OwnPresentId)
            FrameWanted = TRUE;
    } while (PresentId != 0 && PresentId < OwnPresentId);
    if (FrameWanted && DxgkpAcquirePresentQueues(Adapter))
    {
        PDXGKRNL_PRESENT_QUEUE Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];

        InterlockedExchange(&Queue->FrameWanted, 1);
        InterlockedExchange(&Queue->RunRequested, 1);
        DxgkpStartVSyncWorker(Queue);
    }
    return PresentId == OwnPresentId ? Status : STATUS_PENDING;
}

static BOOLEAN
DxgkpVsyncQueueIdle(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue)
{
    BOOLEAN Idle;
    KIRQL OldIrql;
    KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
    Idle = Queue->Count == 0;
    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    if (!Idle)
        return FALSE;
    if (Queue->VidPnSourceId < 32 &&
        InterlockedCompareExchange(&Queue->Adapter->MpoPostPresentLayers[Queue->VidPnSourceId], 0, 0) != 0)
    {
        return FALSE;
    }
    KeAcquireSpinLock(&Queue->VBlankWaitLock, &OldIrql);
    Idle = IsListEmpty(&Queue->VBlankWaiterList);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1200)
    Idle = Idle && !Queue->DwmVBlankTargetArmed;
#endif
    KeReleaseSpinLock(&Queue->VBlankWaitLock, OldIrql);
    KeAcquireSpinLock(&Queue->MmioFlipLock, &OldIrql);
    Idle = Idle && IsListEmpty(&Queue->MmioFlipList);
    KeReleaseSpinLock(&Queue->MmioFlipLock, OldIrql);
    return Idle && *(PDXGKVMM_ALLOCATION volatile *)&Queue->MmioPendingAllocation == NULL;
}

static BOOLEAN
DxgkpVsyncAdapterIdle(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PRESENT_QUEUE Queues = (PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues;
    ULONG Index;

    if (DxgkSyncHasPeriodicFences())
        return FALSE;
    for (Index = 0; Index < Adapter->PresentQueueCount; Index++)
    {
        if (!DxgkpVsyncQueueIdle(&Queues[Index]))
            return FALSE;
    }
    return TRUE;
}

static VOID
NTAPI
DxgkpVsyncPowerWorker(
    _In_ PVOID Context)
{
    PDXGKRNL_ADAPTER Adapter = Context;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    DxgkVsyncPowerIdle(Adapter);
    DxgkpReleasePresentQueues(Adapter);
}

static VOID
DxgkpVsyncPowerPulse(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN Idle)
{
    if (!DxgkVsyncPowerCorePulse(&Adapter->VsyncPower,
                                 Adapter->SchedulingCaps.VSyncPowerSaveAware != 0 ||
                                 *(volatile BOOLEAN *)&Adapter->PresentTimerActive,
                                 Idle))
    {
        return;
    }
    if (!DxgkpAcquirePresentQueues(Adapter))
    {
        DxgkVsyncPowerCoreWorkDone(&Adapter->VsyncPower);
        return;
    }
    ExInitializeWorkItem(&Adapter->VsyncPowerWorkItem, DxgkpVsyncPowerWorker, Adapter);
    ExQueueWorkItem(&Adapter->VsyncPowerWorkItem, DelayedWorkQueue);
}

static VOID
DxgkpStartVSyncWorker(
    _In_ PDXGKRNL_PRESENT_QUEUE Queue)
{
    if (InterlockedCompareExchange(&Queue->VSyncWorkQueued, 1, 0) == 0)
    {
        ExInitializeWorkItem(&Queue->VSyncWorkItem, DxgkpVSyncWorker, Queue);
        ExQueueWorkItem(&Queue->VSyncWorkItem, DelayedWorkQueue);
        return;
    }
    DxgkpReleasePresentQueues(Queue->Adapter);
}

static VOID
DxgkpRunPresentQueues(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_PRESENT_QUEUE Queues;
    BOOLEAN HasEntries;
    KIRQL OldIrql;
    ULONG Index;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return;
    Queues = Adapter->PresentQueues;
    for (Index = 0; Queues != NULL && Index < Adapter->PresentQueueCount; ++Index)
    {
        KeAcquireSpinLock(&Queues[Index].QueueLock, &OldIrql);
        HasEntries = Queues[Index].Count != 0;
        KeReleaseSpinLock(&Queues[Index].QueueLock, OldIrql);
        if (!HasEntries)
            continue;
        InterlockedExchange(&Queues[Index].RunRequested, 1);
        if (DxgkpAcquirePresentQueues(Adapter))
            DxgkpStartVSyncWorker(&Queues[Index]);
    }
    DxgkpReleasePresentQueues(Adapter);
}

/* ========================================================================
 * DxgkpNotifyVSync
 *
 * Called from the adapter DPC to record a source-specific CRTC_VSYNC pulse.
 * The queued worker owns the active-call reference until it exits, preventing
 * teardown from freeing the queue while the dynamic work item is queued or
 * running.
 *
 * IRQL: DISPATCH_LEVEL (ISR DPC context)
 * ====================================================================== */
VOID
DxgkpNotifyVSync(
    _In_ PDXGKRNL_ADAPTER                  Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queue;
    KIRQL OldIrql;
    BOOLEAN HasEntries;

    if (Adapter == NULL)
        return;

    if (!DxgkpAcquirePresentQueues(Adapter))
        return;

    if (Adapter->PresentQueues == NULL)
    {
        DxgkpReleasePresentQueues(Adapter);
        return;
    }

    if (VidPnSourceId >= Adapter->PresentQueueCount)
    {
        DxgkpReleasePresentQueues(Adapter);
        return;
    }

    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
    InterlockedIncrement64(&Queue->VBlankCount);
    InterlockedExchange64(&Queue->LastVBlankQpc, KeQueryPerformanceCounter(NULL).QuadPart);
    KeSetEvent(&Queue->MmioVSyncEvent, IO_NO_INCREMENT, FALSE);
    DxgkpSignalQueueVBlankWaiters(Queue, FALSE);

    KeAcquireSpinLock(&Queue->QueueLock, &OldIrql);
    HasEntries = Queue->Count != 0;
    KeReleaseSpinLock(&Queue->QueueLock, OldIrql);
    if (InterlockedCompareExchange64(&Queue->FlipPresentId, 0, 0) != 0)
        HasEntries = TRUE;
    DxgkpVsyncPowerPulse(Adapter, !HasEntries && DxgkpVsyncAdapterIdle(Adapter));
    /* A periodic monitored fence owes an advance on every pulse even when no
     * present is queued, and that advance runs at PASSIVE_LEVEL; so does an
     * overlay post-present notification. */
    if (!HasEntries && !DxgkSyncHasPeriodicFences() &&
        (VidPnSourceId >= 32 ||
         InterlockedCompareExchange(&Adapter->MpoPostPresentLayers[VidPnSourceId], 0, 0) == 0))
    {
        DxgkpReleasePresentQueues(Adapter);
        return;
    }

    InterlockedIncrement(&Queue->PendingVBlanks);
    DxgkpStartVSyncWorker(Queue);
}

/*
 * DxgkpNotifyMpoPostPresent
 *
 * Called from the adapter DPC when the miniport flagged a post-present on a
 * source whose notification did not count as a v-blank (an h-sync flip
 * completion).  Queues the source's v-sync worker without a pulse.
 *
 * IRQL: DISPATCH_LEVEL
 */
VOID
DxgkpNotifyMpoPostPresent(
    _In_ PDXGKRNL_ADAPTER                  Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId)
{
    PDXGKRNL_PRESENT_QUEUE Queue;

    if (Adapter == NULL || !DxgkpAcquirePresentQueues(Adapter))
        return;
    if (Adapter->PresentQueues == NULL || VidPnSourceId >= Adapter->PresentQueueCount)
    {
        DxgkpReleasePresentQueues(Adapter);
        return;
    }
    Queue = &((PDXGKRNL_PRESENT_QUEUE)Adapter->PresentQueues)[VidPnSourceId];
    /* A running worker delivers the layers when it gives up the queue. */
    DxgkpStartVSyncWorker(Queue);
}

static VOID
NTAPI
DxgkpVSyncWorker(
    _In_ PVOID Context)
{
    PDXGKRNL_PRESENT_QUEUE Queue = Context;
    PDXGKRNL_ADAPTER Adapter;
    BOOLEAN Dropped;
    ULONG64 PresentId;

    ASSERT(Queue != NULL);
    ASSERT(Queue->Adapter != NULL);
    Adapter = Queue->Adapter;

    for (;;)
    {
        LONG Pulses = InterlockedExchange(&Queue->PendingVBlanks, 0);

        DxgkpDeliverMpoPostPresent(Adapter, Queue);
        if (InterlockedExchange(&Queue->RunRequested, 0) != 0)
        {
            do
            {
                (VOID)DxgkpRunPresentQueueHead(Adapter, Queue->VidPnSourceId, &PresentId, &Dropped);
                if (Dropped)
                    InterlockedExchange(&Queue->FrameWanted, 1);
            } while (PresentId != 0);
        }
        while (Pulses-- > 0)
        {
            /*
             * PendingVBlanks deliberately coalesces DPCs into one worker.
             * A periodic monitored fence is a pulse counter, so advance it
             * once for every coalesced VBlank rather than once per worker.
             */
            DxgkSyncAdvancePeriodicFences(Adapter, Queue->VidPnSourceId);
            do
            {
                (VOID)DxgkpRunPresentQueueHead(Adapter, Queue->VidPnSourceId, &PresentId, &Dropped);
                if (Dropped)
                    InterlockedExchange(&Queue->FrameWanted, 1);
            } while (PresentId != 0);
        }

        if (InterlockedCompareExchange(&Queue->PendingVBlanks, 0, 0) != 0 ||
            InterlockedCompareExchange(&Queue->RunRequested, 0, 0) != 0)
            continue;

        if (InterlockedExchange(&Queue->FrameWanted, 0) != 0)
            DxgkDisplayRequestDesktopFrame(Adapter);

        InterlockedExchange(&Queue->VSyncWorkQueued, 0);
        KeMemoryBarrier();
        if (InterlockedCompareExchange(&Queue->PendingVBlanks, 0, 0) == 0 &&
            InterlockedCompareExchange(&Queue->RunRequested, 0, 0) == 0)
        {
            /* Layers flagged before the queue was given up are delivered
             * here, or by the flip holding the mutex once it releases it;
             * later ones queue a new worker. */
            DxgkpDeliverMpoPostPresent(Adapter, Queue);
            break;
        }
        if (InterlockedCompareExchange(&Queue->VSyncWorkQueued, 1, 0) != 0)
            break;
    }

    DxgkpReleasePresentQueues(Adapter);
}

/* EOF */
