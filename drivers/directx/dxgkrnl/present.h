/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Swap chain / present infrastructure — private declarations
 * COPYRIGHT:   Copyright 2024-2026 LiberNT WDDM Team
 *
 * Overview
 * --------
 * Declares the per-VidPn-source present queue and the internal helper
 * functions that dma.c (DxgkPresent) and display.c (shadow FB timer)
 * call into.
 *
 * Windows WDDM present model
 * --------------------------
 *   1. User calls D3DKMTPresent (arrives in dma.c as DxgkPresent).
 *   2. dxgkrnl queues the present into a per-VidPnSource FIFO.
 *   3. On the next VSync (or immediately for display-only adapters),
 *      the head of the queue is dequeued and executed:
 *        - DOD adapters: DxgkDdiPresentDisplayOnly (shadow FB copy).
 *        - Full WDDM: DxgkDdiPresent (blit/flip DMA packet).
 *   4. A monotonic PresentId is returned to the caller for tracking.
 * MMIO flips preserve the producer thread for Present, program the source
 * at interrupt IRQL, and keep the displaced allocation until CRTC confirms
 * the replacement address. They do not manufacture a DMA submission.
 */

#pragma once

#include "present_contract_core.h"
#include "present_dma_core.h"

/* ========================================================================
 * Constants
 * ====================================================================== */

/*
 * Maximum number of presents that can be queued per VidPn source before
 * new submissions block or fail.  This is intentionally small for the
 * initial implementation; Windows uses dynamic ring buffers.
 */
#define DXGKRNL_PRESENT_QUEUE_DEPTH     16

/* Pool tag for present-related allocations. */
#define TAG_DXGK_PRESENT    'TxgD'   /* DXGT */

/* ========================================================================
 * Present operation types
 * ====================================================================== */
typedef enum _DXGKRNL_PRESENT_TYPE
{
    /*
     * Blit present: CPU or GPU copy from source allocation to destination.
     * The most common path for windowed applications and display-only
     * drivers.  For DOD adapters this triggers DxgkDdiPresentDisplayOnly;
     * for full WDDM adapters this triggers DxgkDdiPresent with Blt flag.
     */
    DxgkPresentTypeBlt = 0,

    /*
     * Flip present: hardware page flip — GPU atomically switches the
     * scanout address to a new buffer.  Requires full WDDM adapter with
     * hardware flip support.  Triggered via DxgkDdiPresent with Flip flag.
     */
    DxgkPresentTypeFlip,

    /*
     * Colour fill: fill destination region with a solid colour.
     * Less common; used by some GDI-accelerated paths.
     */
    DxgkPresentTypeColorFill,

    /* GDI copy-only bitblt (DXGK_GDIOP_BITBLT) through DxgkDdiRenderKm on the CDD context. */
    DxgkPresentTypeGdiBitBlt,

} DXGKRNL_PRESENT_TYPE;

/* GPU texture that takes a window's Blt presents while its CDD redirection surface is CPU-visible staging. */
typedef struct _DXGKRNL_GDI_BLT_TEXTURE
{
    LIST_ENTRY                      Link;
    volatile LONG                   ReferenceCount;
    BOOLEAN                         Linked;
    struct _DXGKRNL_ADAPTER        *Adapter;
    ULONG                           StagingShare;
    D3DKMT_HANDLE                   StagingAllocation;
    ULONG                           StagingPitch;
    ULONG                           Width;
    ULONG                           Height;
    D3DKMT_HANDLE                   TextureAllocation;
    D3DKMT_HANDLE                   TextureResource;
    ULONG                           TextureShare;
    ULONG                           TexturePitch;
    D3DKMT_HANDLE                   CddDevice;
    D3DKMT_HANDLE                   CddTextureBinding;
    D3DKMT_HANDLE                   CddStagingBinding;
} DXGKRNL_GDI_BLT_TEXTURE, *PDXGKRNL_GDI_BLT_TEXTURE;

/* One coherent SharedPrimary/SharedShadow generation.  The snapshot owns the
 * allocation references and the shared-surface rundown reference until it is
 * released or transferred to a queued present entry. */
typedef struct _DXGKRNL_SHARED_SURFACE_SNAPSHOT
{
    struct _DXGKRNL_ADAPTER        *Adapter;
    ULONG64                         Generation;
    HANDLE                          PrimaryHandle;
    HANDLE                          ShadowHandle;
    PDXGKVMM_ALLOCATION             PrimaryAllocation;
    PDXGKVMM_ALLOCATION             ShadowAllocation;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  VidPnSourceId;
    ULONG                           PrimaryWidth;
    ULONG                           PrimaryHeight;
    D3DDDIFORMAT                    PrimaryFormat;
    ULONG                           ShadowWidth;
    ULONG                           ShadowHeight;
    ULONG                           ShadowPitch;
    D3DDDIFORMAT                    ShadowFormat;
    PVOID                           ShadowFb;
    ULONG                           ShadowFbPitch;
    ULONG                           ShadowFbSize;
    BOOLEAN                         ShadowFbPoolOwned;
    ULONG                           CommittedWidth;
    ULONG                           CommittedHeight;
    PVOID                           PostDisplayVirtualAddress;
    SIZE_T                          PostDisplayMappingSize;
    ULONG                           PostDisplayPitch;
    ULONG                           PostDisplayHeight;
    BOOLEAN                         VidPnCommitted;
    BOOLEAN                         HeadlessDesktop;
    BOOLEAN                         RundownHeld;
} DXGKRNL_SHARED_SURFACE_SNAPSHOT, *PDXGKRNL_SHARED_SURFACE_SNAPSHOT;

/* ========================================================================
 * Present operation descriptor
 *
 * One instance per queued present.  Stored in the circular FIFO inside
 * DXGKRNL_PRESENT_QUEUE.  Lifetime: enqueue → dequeue+execute.
 * ====================================================================== */
typedef struct _DXGKRNL_SCANOUT_OWNER
{
    PEPROCESS                       Process;
    D3DKMT_HANDLE                   ContextHandle;
} DXGKRNL_SCANOUT_OWNER, *PDXGKRNL_SCANOUT_OWNER;

/* One overlay plane of a queued compositor flip. */
typedef struct _DXGKRNL_PRESENT_OVERLAY
{
    PDXGKVMM_ALLOCATION             Allocation;
    D3DKMT_HANDLE                   hAllocation;    /* as the compositor named it */
    UINT                            LayerIndex;
    RECT                            SrcRect;
    RECT                            DstRect;
    RECT                            ClipRect;
    UINT                            Flags;          /* RXGK_PRESENT_OVERLAY_* */
    D3DDDI_ROTATION                 Rotation;
    BOOLEAN                         AlphaBlend;
    D3DDDI_COLOR_SPACE_TYPE         ColorSpace;
    UINT                            StretchQuality; /* DXGK_MULTIPLANE_OVERLAY_STRETCH_QUALITY */
    UINT                            SdrWhiteLevel;
} DXGKRNL_PRESENT_OVERLAY, *PDXGKRNL_PRESENT_OVERLAY;

/* One plane of a configuration put to the miniport's overlay check. */
typedef struct _DXGKP_MPO_CHECK_PLANE
{
    HANDLE                          hAllocation;    /* miniport allocation handle */
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  VidPnSourceId;
    DXGKRNL_PRESENT_OVERLAY         Plane;          /* LayerIndex and attributes */
} DXGKP_MPO_CHECK_PLANE;

/* A transform applied to a source after its planes are composed. */
#define DXGKP_MPO_MAX_POST_COMPOSITION 16

typedef struct _DXGKP_MPO_POST_COMPOSITION
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  VidPnSourceId;
    UINT                            Flags;          /* RXGK_PRESENT_OVERLAY_*_FLIP */
    RECT                            SrcRect;
    RECT                            DstRect;
    D3DDDI_ROTATION                 Rotation;
} DXGKP_MPO_POST_COMPOSITION;

typedef struct _DXGKRNL_PRESENT_ENTRY
{
    /* Monotonically increasing present identifier (per VidPn source). */
    ULONG64                         PresentId;

    /* Type of present operation (blt / flip / colour fill). */
    DXGKRNL_PRESENT_TYPE            Type;

    /* VidPn source targeted by this present. */
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  VidPnSourceId;

    /* Captured registration identity survives queueing and DMA retirement. */
    ULONG_PTR                       Window;
    ULONG64                         CompositorGeneration;
    BOOLEAN                         CddPresent;

    /* Source and destination allocation handles (D3DKMT_HANDLE). */
    D3DKMT_HANDLE                   hSource;
    D3DKMT_HANDLE                   hDestination;

    /* Owned VidMm references acquired when the present is admitted.  These
     * remain valid through a queued VSync wait and execution; no execution
     * path is allowed to resolve hSource/hDestination again.  Aliased source
     * and destination handles deliberately own two balanced references. */
    PDXGKVMM_ALLOCATION             SourceAllocation;
    PDXGKVMM_ALLOCATION             DestinationAllocation;

    /* Snapshot at admission: later writes may be queued behind this flip
     * on its context, and must never become dependencies of that flip. */
    ULONGLONG                       SourceWriteSequence;
    ULONGLONG                       DestinationWriteSequence;
    BOOLEAN                         WriteDependenciesCaptured;

    /* An OpenResource alias owns a persistent per-device miniport binding.
     * Keep the logical alias referenced separately from its physical backing. */
    HANDLE                          SourceOpenBindingHandle;
    HANDLE                          DestinationOpenBindingHandle;
    PDXGKVMM_ALLOCATION             SourceOpenBindingReference;
    PDXGKVMM_ALLOCATION             DestinationOpenBindingReference;

    /* Shared-surface identity is captured at admission, never inferred later
     * by comparing a queued handle with mutable adapter fields. */
    DXGKRNL_SHARED_SURFACE_SNAPSHOT SharedSurface;
    BOOLEAN                         SourceIsSharedPrimary;
    BOOLEAN                         SourceIsSharedShadow;
    BOOLEAN                         DestinationIsSharedPrimary;
    BOOLEAN                         DestinationIsSharedShadow;
    /* A completed GPU producer has no CPU writes to clean on its source. */
    BOOLEAN                         SourceGpuOnly;

    /* Source and destination rectangles. */
    RECT                            SrcRect;
    RECT                            DstRect;

    /*
     * Destination-space dirty rectangles owned by this entry.  KMT supplies
     * source-space rectangles; admission maps and snapshots them before a
     * queued present can outlive the caller's buffer.
     */
    RECT                           *DstSubRects;
    UINT                            DstSubRectCount;

    /* Filled when a full-WDDM present reaches scheduler submission. */
    ULONG                           SubmissionFenceId;
    ULONG                           SubmissionNodeOrdinal;

    /* Win7 redirected-BLT presents carry the CDD BACK resource identity and
     * the update issued by DWM. Admission validates this tuple in win32k;
     * completion may publish damage only for that same immutable tuple. */
    DXGKRNL_REDIRECTED_BLT_PRESENT  RedirectedBltPresent;
    BOOLEAN                         RedirectedBltPresentAdmitted;
    PVOID                           RedirectedBltWork;
    PDXGKRNL_GDI_BLT_TEXTURE        GdiBltTexture;
    UINT                            GdiSourcePitch;
    UINT                            GdiDestinationPitch;

    /* Colour value for colour-fill presents (ARGB 32-bit). */
    UINT                            Color;

    /* Flip interval — how many VSyncs to wait before presenting.
     * D3DDDI_FLIPINTERVAL_IMMEDIATE = present immediately (no VSync wait).
     * D3DDDI_FLIPINTERVAL_ONE       = present at the next VSync.
     */
    D3DDDI_FLIPINTERVAL_TYPE        FlipInterval;
    BOOLEAN                       DoNotWait;

    /* Owned references to the submitting context, when the caller supplied
     * one, and its device.  The DMA tracker takes independent references. */
    struct _DXGKRNL_CONTEXT        *Context;
    struct _DXGKRNL_DEVICE         *Device;
    struct _DXGKRNL_DEVICE_WORK    *DeviceWork;
    BOOLEAN                         PresentLimitReservationOwned;

    /* A compositor frame rendered on another adapter: the display source's
     * queue whose single cross-adapter slot this entry owns, and the size of
     * the output registered under CompositorGeneration. */
    struct _DXGKRNL_PRESENT_QUEUE  *CrossAdapterQueue;
    ULONG                           CrossAdapterWidth;
    ULONG                           CrossAdapterHeight;

    /* An ordered MMIO flip is armed and confirmed by its queue's flip
     * drainer. That drainer and the context-order release each own one
     * reference; the last one releases the entry. */
    LIST_ENTRY                      MmioFlipEntry;
    volatile LONG                   MmioFlipReferences;
    PDXGKVMM_ALLOCATION             MmioFlipBinding;

    /* Overlay planes a compositor flip shows above its primary. */
    UINT                            OverlayCount;
    DXGKRNL_PRESENT_OVERLAY         Overlays[RXGK_PRESENT_MAX_OVERLAYS];

    /* HDR metadata the flip brings for the output (RXGK_PRESENT_HDR_METADATA_*). */
    UINT                            HdrMetadata;
    RXGK_HDR10_METADATA             Hdr10;

} DXGKRNL_PRESENT_ENTRY, *PDXGKRNL_PRESENT_ENTRY;

NTSTATUS DxgkpGetSourceScanoutSize(_In_ PDXGKRNL_ADAPTER Adapter, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _In_ ULONG64 CompositorGeneration, _Out_ PULONG Width, _Out_ PULONG Height);
NTSTATUS DxgkPresentSetQueuedLimit(_In_ struct _DXGKRNL_DEVICE *Device, _In_ ULONG RequestedLimit);
NTSTATUS DxgkPresentGetQueuedLimit(_In_ struct _DXGKRNL_DEVICE *Device, _Out_ PUINT QueuedPresentLimit);
NTSTATUS DxgkPresentGetPendingFlipLimit(_In_ struct _DXGKRNL_DEVICE *Device, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _Out_ PUINT QueuedPendingFlipLimit);
NTSTATUS DxgkPresentGetDeviceStats(_In_ struct _DXGKRNL_DEVICE *Device, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _Out_ D3DKMT_PRESENT_STATS *Stats, _Out_opt_ D3DKMT_PRESENT_STATS_DWM *StatsDwm);
NTSTATUS DxgkPresentGetQueueLimitState(_In_ struct _DXGKRNL_DEVICE *Device, _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, _Out_ PBOOLEAN LimitReached);

/* ========================================================================
 * DXGKRNL_PRESENT_QUEUE — Per-VidPn-source present FIFO
 *
 * One instance per VidPn source (display output).  Stored in the
 * PresentQueues array inside DXGKRNL_ADAPTER.  The queue is a fixed-size
 * circular buffer protected by a KSPIN_LOCK so that enqueue and the
 * PASSIVE_LEVEL VSync worker can safely coordinate.
 *
 * VSync tracking:
 *   DxgkpNotifyVSync records each CRTC_VSYNC pulse.  The PASSIVE worker
 *   compares the entry's target VBlank against VBlankCount to decide when to
 *   execute the present.
 * ====================================================================== */
typedef struct _DXGKRNL_PRESENT_QUEUE
{
    /* VidPn source index this queue serves. */
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  VidPnSourceId;

    /* Circular FIFO of present entries. */
    DXGKRNL_PRESENT_ENTRY           Entries[DXGKRNL_PRESENT_QUEUE_DEPTH];

    /*
     * Head = next entry to dequeue (execute).
     * Tail = next slot to enqueue into.
     * Count = number of entries currently queued.
     */
    ULONG                           Head;
    ULONG                           Tail;
    ULONG                           Count;

    /* Spinlock protecting Head/Tail/Count and Entries. */
    KSPIN_LOCK                      QueueLock;
    KEVENT                          SpaceAvailableEvent;

    /* Serializes passive dequeue-through-submission, outside QueueLock. */
    KMUTEX                          ExecutionMutex;

    /* Monotonically increasing present ID counter for this source. */
    volatile LONG64                 NextPresentId;

    /* Frames actually presented on this source (blt and flip), reported as
     * D3DKMT_QUERYSTATISTICS_VIDPNSOURCE.GlobalInformation.Frame. */
    volatile LONG                   PresentedFrameCount;

    /* Each commit that hides the source starts a new epoch. FrameEpoch is the
     * epoch whose frame last reached scanout. */
    volatile LONG                   HiddenEpoch;
    volatile LONG                   FrameEpoch;

    /* First DMA flip of FlipEpoch that has not reached scanout yet, under
     * ExecutionMutex. */
    volatile LONG64                 FlipPresentId;
    LONG                            FlipEpoch;

    /* The flip that retirement programmed last, 0 once a v-sync showed it, and
     * the last one a v-sync showed, under QueueLock. */
    ULONG64                         ProgrammedPresentId;
    LONG64                          ProgrammedAddress;
    LONG64                          ProgrammedSequence;
    BOOLEAN                         ProgrammedByPlane;
    ULONG64                         ScannedPresentId;

    /*
     * VSync tracking.
     *   VBlankCount    — total vertical blanks since adapter start.
     *   LastPresentVBlank — VBlankCount at which the last present executed.
     */
    volatile LONG64                 VBlankCount;
    volatile LONG64                 LastVBlankQpc;
    LONG64                          LastPresentVBlank;
    /* One MMIO flip is armed at a time. Both slots own an allocation
     * reference and one residency pin; a matching CRTC address releases
     * only the displaced slot. An unconfirmed flip survives caller exit. */
    KMUTEX                          MmioPresentMutex;
    KEVENT                          MmioVSyncEvent;
    PDXGKVMM_ALLOCATION             MmioCurrentAllocation;
    PDXGKVMM_ALLOCATION             MmioPendingAllocation;
    D3DKMT_HANDLE                   MmioCurrentHandle;
    D3DKMT_HANDLE                   MmioPendingHandle;
    BOOLEAN                         DmaFlipActive;
    DXGKRNL_SCANOUT_OWNER           MmioCurrentOwner;
    DXGKRNL_SCANOUT_OWNER           MmioPendingOwner;
    /* Pinned overlay planes of the scanned and the armed flip. */
    DXGKRNL_PRESENT_OVERLAY         MmioCurrentOverlays[RXGK_PRESENT_MAX_OVERLAYS];
    DXGKRNL_PRESENT_OVERLAY         MmioPendingOverlays[RXGK_PRESENT_MAX_OVERLAYS];
    /* HDR metadata the output was last given through an MPO3 flip, under
     * MmioPresentMutex: HdrMetadataApplied is TRUE once the output has had
     * any (so entering HDR starts from none), HdrMetadataFromFlip while it
     * is metadata a flip brought rather than none. */
    BOOLEAN                         HdrMetadataApplied;
    BOOLEAN                         HdrMetadataFromFlip;
    DXGK_FLIP_FAULT_CORE            MmioFault;
    /* Flips that never reached the screen before a mode set, pinned until a later one does. */
    LIST_ENTRY                      MmioUnconfirmedList;
    LONG64                          MmioLastFlipSequence;
    /* Ordered MMIO flips wait for scanout on this drainer, never on the
     * single worker that dispatches and retires every context's work. */
    KSPIN_LOCK                      MmioFlipLock;
    LIST_ENTRY                      MmioFlipList;
    volatile LONG                   MmioFlipWorkQueued;
    WORK_QUEUE_ITEM                 MmioFlipWorkItem;
    KSPIN_LOCK                      VBlankWaitLock;
    LIST_ENTRY                      VBlankWaiterList;
#if (REACTOS_WDDM_TARGET_LEVEL >= 1200)
    /*
     * Kernel-owned synchronization event exposed to DWM through a caller-owned
     * handle.  Target fields are protected by VBlankWaitLock.
     */
    PKEVENT                         DwmVBlankEvent;
    ULONG                           DwmVBlankTarget;
    BOOLEAN                         DwmVBlankTargetArmed;
#endif

    /* Back-pointer to the owning adapter. */
    struct _DXGKRNL_ADAPTER        *Adapter;

    /* A DPC records pending pulses and queues a PASSIVE_LEVEL worker.  A
     * queued worker owns one PresentQueueActiveCalls reference until exit. */
    volatile LONG                  VSyncWorkQueued;
    volatile LONG                  PendingVBlanks;

    /* Held by a cross-adapter compositor frame from admission until its copy is done. */
    DXGK_PRESENT_LIMIT_CORE        CrossAdapterLimit;

    /* On-demand synthesized VBlank timer for sources without hardware VSync. */
    KTIMER                         SynthesizedVBlankTimer;
    KDPC                           SynthesizedVBlankDpc;
    volatile LONG64                SynthesizedVBlankPeriod;
    volatile LONG                  SynthesizedVBlankArmed;

} DXGKRNL_PRESENT_QUEUE, *PDXGKRNL_PRESENT_QUEUE;

BOOLEAN DxgkPresentHasScanoutPins(_In_ struct _DXGKRNL_ADAPTER *Adapter);
ULONG DxgkPresentGetScanoutPinCount(_In_ struct _DXGKRNL_ADAPTER *Adapter,
                                  _In_ PDXGKVMM_ALLOCATION Allocation);
/* Shows Entry, rendered on another adapter, on this display adapter. Takes ownership of Entry. */
NTSTATUS DxgkPresentCrossAdapter(_In_ struct _DXGKRNL_ADAPTER *DisplayAdapter,
                                 _Inout_ PDXGKRNL_PRESENT_ENTRY Entry);
NTSTATUS DxgkpResolveCrossAdapterSource(_In_ const DXGKRNL_PRESENT_ENTRY *Entry,
                                        _Out_ PVOID *SourceVa,
                                        _Out_ PULONG SourcePitch);
/* Only a successful reset/stop or final removal permits forced retirement. */
VOID DxgkPresentRetireScanout(_In_ struct _DXGKRNL_ADAPTER *Adapter);

/* ========================================================================
 * Function prototypes — present.c
 * ====================================================================== */

/*
 * DxgkPresentInit
 *
 * Initialises the present queue array for an adapter.  Called from
 * DxgkAdapterStart after NumberOfVideoPresentSources is known.
 * Allocates PresentQueues[0..N-1] from NonPagedPool.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPresentInit(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

/*
 * DxgkPresentTeardown
 *
 * Frees the present queue array.  Called from DxgkAdapterStop.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPresentApplyPendingModeChange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkPresentTeardown(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

BOOLEAN
DxgkPresentTryBeginStop(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkPresentBeginStop(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkPresentResume(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkPresentBeginReset(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkPresentCompleteReset(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkPresentNotifyDeviceRemoved(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkPresentCancelDevice(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ struct _DXGKRNL_DEVICE *Device);

VOID
DxgkPresentCancelContext(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ struct _DXGKRNL_CONTEXT *Context);

VOID
DxgkPresentCancelAllStopped(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

NTSTATUS
DxgkpWaitForVerticalBlank(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_opt_ struct _DXGKRNL_DEVICE *Device,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ UINT NumObjects,
    _In_reads_opt_(NumObjects) CONST D3DKMT_PTR_TYPE *ObjectHandleArray);

#if (REACTOS_WDDM_TARGET_LEVEL >= 1200)
NTSTATUS
DxgkPresentOpenDwmVBlankEvent(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PHANDLE EventHandle);

NTSTATUS
DxgkPresentSetSyncRefreshCountWaitTarget(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG TargetSyncRefreshCount);
#endif

/*
 * DxgkpQueuePresent
 *
 * Enqueues a present operation into the per-VidPnSource FIFO.
 * Returns the assigned PresentId in *OutPresentId.
 *
 * For display-only adapters with FlipInterval == IMMEDIATE, the present
 * is executed inline (not queued) and the shadow FB is pushed to the GPU
 * synchronously before returning.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkpQueuePresent(
    _In_  struct _DXGKRNL_ADAPTER  *Adapter,
    _Inout_ PDXGKRNL_PRESENT_ENTRY  Entry,
    _Out_ ULONG64                  *OutPresentId);

/* Releases every owned reference in an entry and clears the fields. */
VOID
DxgkpReleasePresentEntry(
    _Inout_ PDXGKRNL_PRESENT_ENTRY Entry);

NTSTATUS
DxgkpAcquireSharedSurfaceSnapshot(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _Out_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot);

VOID
DxgkpReleaseSharedSurfaceSnapshot(
    _Inout_ PDXGKRNL_SHARED_SURFACE_SNAPSHOT Snapshot);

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
    _In_ BOOLEAN RetiredFlip);

NTSTATUS
DxgkpPresentDisplayOnlyToSharedPrimary(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ const DXGKRNL_SHARED_SURFACE_SNAPSHOT *SharedSurface,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly,
    _In_ ULONG64 CompositorGeneration);

struct _DXGK_DESKTOP_CAPTURE;
NTSTATUS
DxgkpCaptureDesktop(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _Inout_ struct _DXGK_DESKTOP_CAPTURE *Capture);

VOID
DxgkpBeginSharedSurfaceMutationLocked(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

VOID
DxgkpEndSharedSurfaceMutationLocked(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

/*
 * DxgkpProcessPresentQueue
 *
 * Dequeues and executes the head present from the specified VidPn source
 * queue.  Called from the VSync work item or directly for an immediate
 * present.
 *
 * Returns STATUS_SUCCESS if a present was executed, STATUS_NO_MORE_ENTRIES
 * if the queue was empty.
 *
 * IRQL: PASSIVE_LEVEL (called from work-item context)
 */
NTSTATUS
DxgkpProcessPresentQueue(
    _In_ struct _DXGKRNL_ADAPTER          *Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId);

/* Multi-plane overlay support: see present.c. */
BOOLEAN
DxgkMpo3Supported(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

BOOLEAN
DxgkMpoSupported(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

NTSTATUS
DxgkMpoCaptureOverlay(
    _In_ const RXGK_PRESENT_OVERLAY *Overlay,
    _Out_ PDXGKRNL_PRESENT_OVERLAY Plane);

VOID
DxgkMpoPrimaryPlane(
    _In_ const RECT *SrcRect,
    _In_ const RECT *DstRect,
    _Out_ PDXGKRNL_PRESENT_OVERLAY Plane);

VOID
DxgkMpoAttributes(
    _In_ const DXGKRNL_PRESENT_OVERLAY *Plane,
    _Out_ DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES *Attributes);

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_1)
VOID
DxgkMpoAttributes3(
    _In_ const DXGKRNL_PRESENT_OVERLAY *Plane,
    _Out_ DXGK_MULTIPLANE_OVERLAY_ATTRIBUTES3 *Attributes);
#endif

NTSTATUS
DxgkCheckMultiPlaneOverlay(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ UINT PlaneCount,
    _In_reads_(PlaneCount) const DXGKP_MPO_CHECK_PLANE *Planes,
    _In_ UINT PostCompositionCount,
    _In_reads_opt_(PostCompositionCount) const DXGKP_MPO_POST_COMPOSITION *PostComposition,
    _Out_ BOOL *Supported,
    _Out_ UINT *ReturnInfo);

/*
 * DxgkpNotifyVSync
 *
 * Called from the adapter DPC for a recorded CRTC_VSYNC source.  It records
 * the pulse and queues a PASSIVE_LEVEL worker; it never calls a miniport DDI.
 *
 * IRQL: DISPATCH_LEVEL (ISR DPC context)
 */
VOID
DxgkpNotifyVSync(
    _In_ struct _DXGKRNL_ADAPTER          *Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId);

/*
 * DxgkpNotifyMpoPostPresent
 *
 * Called from the adapter DPC for a source with overlay post-present work
 * that came without a v-blank.  Queues the PASSIVE_LEVEL worker.
 *
 * IRQL: DISPATCH_LEVEL
 */
VOID
DxgkpNotifyMpoPostPresent(
    _In_ struct _DXGKRNL_ADAPTER          *Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID    VidPnSourceId);

PVOID
DxgkAllocateRedirectedBltWork(VOID);

VOID
DxgkFreeRedirectedBltWork(
    _In_ PVOID Work);

VOID
DxgkQueueRedirectedBltPresent(
    _In_ PVOID Work,
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _In_ BOOLEAN Complete,
    _In_reads_opt_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_opt_ struct _DXGKRNL_CONTEXT *Context,
    _In_opt_ PDXGKRNL_GDI_BLT_TEXTURE GdiBltTexture,
    _In_ ULONG ProducerNodeOrdinal,
    _In_ ULONG ProducerFenceId);

NTSTATUS
DxgkReferenceGdiBltTexture(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ ULONG StagingShare,
    _Out_ PDXGKRNL_GDI_BLT_TEXTURE *OutTexture);

VOID
DxgkDereferenceGdiBltTexture(
    _In_ PDXGKRNL_GDI_BLT_TEXTURE Texture);

VOID
DxgkRetireGdiBltTexture(
    _In_ struct _DXGKRNL_ADAPTER *Adapter,
    _In_ ULONG StagingShare);

NTSTATUS
DxgkExecuteCddGdiBitBlt(
    _In_ PDXGKRNL_GDI_BLT_TEXTURE Texture,
    _In_reads_(RectCount) const RECT *Rects,
    _In_ UINT RectCount);

VOID
DxgkReleaseCddGdiBltBindings(
    _In_ PDXGKRNL_GDI_BLT_TEXTURE Texture);

/* EOF */
