/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Master internal header for dxgkrnl.sys — defines all private
 *              data structures, global state, and function prototypes shared
 *              across all translation units in the dxgkrnl module.
 * COPYRIGHT:   Copyright 2024 LiberNT WDDM Team
 *
 * Design notes
 * ============
 * dxgkrnl follows the same two-layer model used by videoprt.sys and
 * storport.sys:
 *
 *   DXGKRNL_MINIPORT_CONTEXT  — one per miniport DRIVER_OBJECT, allocated
 *       as a DriverObjectExtension via IoAllocateDriverObjectExtension.
 *       Stores the miniport's DDI callback table and registry path.
 *
 *   DXGKRNL_ADAPTER           — one per physical GPU (FDO DeviceExtension).
 *       Stores PnP/power state, miniport opaque context, interrupt/DPC
 *       objects, resource lists, child/segment/node counts, and the
 *       per-adapter device list.
 *
 * User-mode GPU state is tracked through two additional structures:
 *
 *   DXGKRNL_DEVICE            — one per D3DKMT logical device.
 *   DXGKRNL_CONTEXT           — one per D3DKMT execution context.
 *
 * Video memory state:
 *
 *   DXGKRNL_ALLOCATION        — one per VIDMM allocation.
 *
 * Per-process state:
 *
 *   DXGKRNL_PROCESS           — one per user-mode process that has opened
 *       a GPU adapter handle.
 */

#ifndef _DXGKRNL_PRIVATE_H_
#define _DXGKRNL_PRIVATE_H_

#include "../wddm_cleanroom_gate.h"

/* ---- Standard kernel headers ------------------------------------------- */
#include <ntifs.h>
#include <ntddk.h>
#include <wdm.h>
#include "device_work_core.h"
#include "fence_core.h"
#include "hotplug_work_core.h"
#include "present_queue_core.h"
#include "present_contract_core.h"
#include "submit_reservation_core.h"
#include "sync_wait_core.h"
#include "tracked_work_core.h"
#include "process_device_core.h"
#include "process_lifetime_core.h"
#include "caps_core.h"
#include "node_stats_core.h"
#include "postdisplay_core.h"
#include "vsync_power_core.h"
#include "vidsch_policy_core.h"

/* ---- WDDM DDI interface version selection ------------------------------ */
/*
 * The dxgkrnl target supplies WDDM 2.0 explicitly. Keep the Win7 fallback
 * for translation units that include this private header outside that target;
 * it is not the interface level advertised by the built dxgkrnl.sys.
 */
#ifndef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION DXGKDDI_INTERFACE_VERSION_WIN7
#endif

/* ---- Windows base type definitions ------------------------------------- */
/*
 * d3dukmdt.h (pulled in transitively by d3dkmddi.h) uses UINT before any
 * kernel header defines that type.  windef.h supplies it via minwindef.h.
 * This is safe in kernel mode — other LiberNT kernel drivers do the same.
 */
#include <windef.h>

/* ---- WDDM public interface headers ------------------------------------- */
/*
 * dispmprt.h is the primary WDDM display miniport header.  It includes
 * d3dkmddi.h (which includes d3dkmdt.h -> d3dukmdt.h) and provides all
 * DXGK_*, DXGKDDI_*, DXGKARG_* and DRIVER_INITIALIZATION_DATA types.
 *
 * d3dkmthk.h provides D3DKMT_* types for the kernel-mode thunk layer
 * (D3DKMT_CREATEDEVICE, D3DKMT_HANDLE, etc.).  It includes d3dkmdt.h
 * transitively but the include guard prevents redefinition.
 */
#include <dispmprt.h>
#include <d3dkmthk.h>
#include <libernt/drivers/directx/dxgmms2.h>
#include "d3dkmt.h"

/* ---- LiberNT WDDM private adapter-level interface ---------------------- */
#include <libernt/rddm/rxgkinterface.h>

struct _DXGK_REDIRECTION_SURFACE_CREATE;
struct _VIDEO_MODE_INFORMATION;
struct _DXGK_REDIRECTION_SURFACE_DESTROY;
struct _DXGK_REDIRECTION_SURFACE_ASSOCIATE;
struct _DXGK_REDIRECTION_SURFACES_SYNC;
struct _DXGKRNL_CDD_CAPTURE;

/* MmSystemRangeStart is a kernel global (user/kernel VA split boundary). It is
 * declared in the XDK arch mm.h, which the WDM include subset used here does not
 * pull in; re-declare it (used in user-VA range ASSERTs in vidmm.c/d3dkmt.c). */
#ifndef MmSystemRangeStart
extern NTKERNELAPI PVOID MmSystemRangeStart;
#endif

NTSYSAPI VOID NTAPI RtlRbInsertNodeEx(_Inout_ PRTL_RB_TREE Tree, _In_opt_ PRTL_BALANCED_NODE Parent,
                                      _In_ BOOLEAN Right, _Out_ PRTL_BALANCED_NODE Node);
NTSYSAPI VOID NTAPI RtlRbRemoveNode(_Inout_ PRTL_RB_TREE Tree, _Inout_ PRTL_BALANCED_NODE Node);

/* adapter.c flushes the TLB/store buffer after (re)mapping framebuffer pages
 * using the x86 intrinsics __invlpg/_mm_mfence. Provide ARM64 equivalents:
 * a full system DSB for the fence (cache maintenance completes only at a DSB,
 * not a DMB), and a broadcast TLB + DSB/ISB for the mapping invalidation
 * (heavier than a single-page invalidate, but correct and only used on the
 * one-time framebuffer mapping path). */
#if defined(_M_ARM64) || defined(_ARM64_)
/* Macros (not functions) so they do not clash with the weak __invlpg/_mm_mfence
 * prototypes the compiler intrinsics header declares. */
#undef _mm_mfence
#undef _mm_clflush
#undef __invlpg
#define _mm_mfence() __asm__ __volatile__("dsb sy" ::: "memory")
#define _mm_clflush(Va) __asm__ __volatile__("dc civac, %0" :: "r"(Va) : "memory")
#define __invlpg(Va) \
    do { (void)(Va); __asm__ __volatile__("dsb sy\n\ttlbi vmalle1is\n\tdsb sy\n\tisb" ::: "memory"); } while (0)
#endif

/* ---- Debug helpers ----------------------------------------------------- */
/*
 * Use the full path <libernt/debug.h> to avoid accidentally finding the
 * local dxgkrnl "debug.h" via the angle-bracket search path.
 * The local "debug.h" must come after <libernt/debug.h> because it uses
 * DPRINT / DPRINT1 macros defined by the system header.
 */
#define NDEBUG
#include <libernt/debug.h>
#include "debug.h"

/* Pool tag for display/vidpn-related allocations */
#define TAG_DXGK_DISPLAY 'DxgD'

/*
 * Helper macro to access miniport callbacks from either the full WDDM
 * layout (.s) or the DOD layout (.dod) depending on UseDodLayout.
 */
#define DXGK_CB(Adapter, Field) \
    ((Adapter)->MiniportContext->UseDodLayout \
        ? (Adapter)->MiniportContext->InitData.dod.Field \
        : (Adapter)->MiniportContext->InitData.s.Field)

/*
 * DXGK_CB_FULL — access a callback that only exists in the full WDDM
 * DRIVER_INITIALIZATION_DATA (.s), not in KMDDOD_INITIALIZATION_DATA (.dod).
 * Returns NULL for DOD adapters.  Always yields the full-WDDM typed pointer.
 */
#define DXGK_CB_FULL(Adapter, Field) \
    ((Adapter)->MiniportContext->UseDodLayout \
        ? (__typeof__((Adapter)->MiniportContext->InitData.s.Field))NULL \
        : (Adapter)->MiniportContext->InitData.s.Field)

typedef struct _DXGKVMM_ALLOCATION DXGKVMM_ALLOCATION, *PDXGKVMM_ALLOCATION;
typedef struct _DXGKVMM_RESOURCE DXGKVMM_RESOURCE, *PDXGKVMM_RESOURCE;

/* ========================================================================
 * Pool tags
 * ====================================================================== */
#define TAG_DXGK_MINIPORT   'MxgD'   /* DXGM - per-miniport context      */
#define TAG_DXGK_ADAPTER    'AxgD'   /* DXGA - per-adapter context        */
#define TAG_DXGK_DEVICE     'VxgD'   /* DXGV - per-device context         */
#define TAG_DXGK_CONTEXT    'CxgD'   /* DXGC - per-context                */
#define TAG_DXGK_ALLOC      'LxgD'   /* DXGL - per-allocation             */
#define TAG_DXGK_PROCESS    'PxgD'   /* DXGP - per-process state          */
#define TAG_DXGK_THREAD     'ExgD'
#define TAG_DXGK_SYNC       'YxgD'   /* DXGY - sync objects               */
#define TAG_DXGK_REGISTRY   'RxgD'   /* DXGR - registry path buffer       */
#define TAG_DXGK_RESOURCES  'SxgD'   /* DXGS - segment/child descriptors  */
#define TAG_DXGK_SUBMITDMA  'QxgD'   /* DXGQ - tracked submit DMA buffers */
#define TAG_DXGK_HANDLE     'HxgD'   /* DXGH - typed D3DKMT handle entry   */
#define TAG_DXGK_CAPTURE    'UxgD'   /* DXGU - captured user buffers       */
#define TAG_DXGK_SWAPCHAIN  'WxgD'   /* DXGW - swap chain metadata         */
#define TAG_DXGK_OVERLAY    'OxgD'   /* DXGO - hardware overlays           */
#define DXGKP_MAX_USER_PRIVATE_DATA (1024U * 1024U)
#define DXGKP_MAX_CAPTURE_ALLOCATIONS 4096U

NTSTATUS NTAPI DxgkpCopyFromUserBuffer(_Out_writes_bytes_(BufferSize) PVOID KernelBuffer, _In_reads_bytes_(BufferSize) CONST VOID *SourceBuffer, _In_ SIZE_T BufferSize, _In_ KPROCESSOR_MODE AccessMode);
NTSTATUS NTAPI DxgkpCopyToUserBuffer(_Out_writes_bytes_(BufferSize) PVOID DestinationBuffer, _In_reads_bytes_(BufferSize) CONST VOID *KernelBuffer, _In_ SIZE_T BufferSize, _In_ KPROCESSOR_MODE AccessMode);
NTSTATUS NTAPI DxgkpProbeOutputBuffer(_Out_writes_bytes_(BufferSize) PVOID DestinationBuffer, _In_ SIZE_T BufferSize, _In_ KPROCESSOR_MODE AccessMode);
NTSTATUS NTAPI DxgkpCaptureUserBuffer(_In_reads_bytes_opt_(BufferSize) CONST VOID *SourceBuffer, _In_ SIZE_T BufferSize, _In_ KPROCESSOR_MODE AccessMode, _In_ ULONG PoolTag, _Outptr_result_bytebuffer_maybenull_(BufferSize) PVOID *CapturedBuffer);
NTSTATUS NTAPI DxgkpCreateContextWithAccessMode(_Inout_ D3DKMT_CREATECONTEXT *CreateContext, _In_ KPROCESSOR_MODE EmbeddedBufferMode);
NTSTATUS NTAPI DxgkpCreateAllocationWithAccessMode(_Inout_ D3DKMT_CREATEALLOCATION *CreateAllocation, _In_ KPROCESSOR_MODE EmbeddedBufferMode, _In_ KPROCESSOR_MODE SystemMemoryMode);
NTSTATUS NTAPI DxgkpCreateAllocation2WithAccessMode(_Inout_ D3DKMT_CREATEALLOCATION *CreateAllocation, _In_ KPROCESSOR_MODE EmbeddedBufferMode, _In_ KPROCESSOR_MODE SystemMemoryMode);
NTSTATUS NTAPI DxgkpSetVidPnSourceOwnerWithAccessMode(_In_ D3DKMT_SETVIDPNSOURCEOWNER *SetVidPnSourceOwner, _In_ KPROCESSOR_MODE EmbeddedBufferMode);

/* ========================================================================
 * Forward declarations
 * ====================================================================== */
typedef struct _DXGKRNL_MINIPORT_CONTEXT  DXGKRNL_MINIPORT_CONTEXT;
typedef struct _DXGKRNL_MINIPORT_CONTEXT *PDXGKRNL_MINIPORT_CONTEXT;

typedef struct _DXGKRNL_ADAPTER           DXGKRNL_ADAPTER;
typedef struct _DXGKRNL_ADAPTER          *PDXGKRNL_ADAPTER;

typedef struct _DXGKRNL_DEVICE            DXGKRNL_DEVICE;
typedef struct _DXGKRNL_DEVICE           *PDXGKRNL_DEVICE;

typedef struct _DXGKRNL_CONTEXT           DXGKRNL_CONTEXT;
typedef struct _DXGKRNL_CONTEXT          *PDXGKRNL_CONTEXT;

typedef struct _DXGKRNL_OVERLAY           DXGKRNL_OVERLAY;
typedef struct _DXGKRNL_OVERLAY          *PDXGKRNL_OVERLAY;

typedef struct _DXGKRNL_ALLOCATION        DXGKRNL_ALLOCATION;
typedef struct _DXGKRNL_ALLOCATION       *PDXGKRNL_ALLOCATION;

typedef struct _DXGKRNL_PROCESS           DXGKRNL_PROCESS;
typedef struct _DXGKRNL_PROCESS          *PDXGKRNL_PROCESS;

/* Fence values of one process in 64-byte slots of one page; DxgkSyncFenceStorageLock protects every field. */
#define DXGK_FENCE_STORAGE_SLOT_SIZE 0x40
#define DXGK_FENCE_STORAGE_SLOTS     (PAGE_SIZE / DXGK_FENCE_STORAGE_SLOT_SIZE)

typedef struct _DXGKRNL_FENCE_STORAGE_PAGE
{
    LIST_ENTRY                  Link;
    PDXGKRNL_PROCESS            Process;
    PEPROCESS                   UserProcess;
    PVOID                       KernelVa;
    PMDL                        Mdl;
    PVOID                       UserVa;
    ULONGLONG                   GpuVa;
    ULONG64                     UsedSlots;
} DXGKRNL_FENCE_STORAGE_PAGE, *PDXGKRNL_FENCE_STORAGE_PAGE;

C_ASSERT(DXGK_FENCE_STORAGE_SLOTS == 8 * sizeof(ULONG64));

typedef struct _DXGKRNL_SUBMIT_DMA_BUFFER DXGKRNL_SUBMIT_DMA_BUFFER;
typedef struct _DXGKRNL_SUBMIT_DMA_BUFFER *PDXGKRNL_SUBMIT_DMA_BUFFER;

typedef struct _DXGKRNL_DEVICE_WORK
{
    DXGK_DEVICE_WORK_ITEM       CoreItem;
    PDXGKRNL_DEVICE             Device;
    volatile LONG              ReferenceCount;
    volatile LONG              CompletionStatus;
} DXGKRNL_DEVICE_WORK, *PDXGKRNL_DEVICE_WORK;

typedef enum _DXGKRNL_DMA_BACKING_KIND
{
    DxgkDmaBackingInvalid = 0,
    DxgkDmaBackingContiguousMemory,
    DxgkDmaBackingVidMm
} DXGKRNL_DMA_BACKING_KIND;

typedef struct _DXGKRNL_DMA_BUFFER
{
    LIST_ENTRY                  CacheListEntry;
    PDXGKRNL_ADAPTER           OwnerAdapter;
    /* Non-NULL for a virtual DMA buffer. The backing holds the device
     * reference; the cache key keeps GPUVA address spaces isolated. */
    PDXGKRNL_DEVICE            OwnerDevice;
    PVOID                       VirtualAddress;
    ULONG                       Capacity;
    ULONG                       SubmissionStartOffset;
    ULONG                       SubmissionEndOffset;
    /* Original allocation constraint. Segment-backed DMA buffers are pooled
     * only with requests carrying the same segment set. */
    ULONG                       SegmentSet;
    UINT                        SegmentId;
    PHYSICAL_ADDRESS            SegmentAddress;
    DXGKRNL_DMA_BACKING_KIND    BackingKind;
    struct _DXGKVMM_ALLOCATION *BackingAllocation;
    struct _DXGKVMM_VIRTUAL_DMA_BACKING *VirtualBacking;
    D3DGPU_VIRTUAL_ADDRESS      GpuVirtualAddress;
    /* Driver-resident paging-buffer private data (zeroed per use); the
     * miniport advances through it in BuildPagingBuffer. */
    PVOID                       PrivateData;
    ULONG                       PrivateDataSize;
    ULONG                       PrivateDataUsed;
    BOOLEAN                     PagingPoolOwned;
    PMDL                        PagingApertureMdl;
} DXGKRNL_DMA_BUFFER, *PDXGKRNL_DMA_BUFFER;

/*
 * DXGKARGCB_MAPPHYSICALMEMORY
 *
 * Private legacy raw-physical mapping helper.  This is not the WDDM 2.9
 * physical-memory-object ABI published by the DXGKRNL_INTERFACE.
 */
typedef struct _DXGKARGCB_MAPPHYSICALMEMORY
{
    PHYSICAL_ADDRESS    PhysicalAddress; /* in:  physical address to map      */
    SIZE_T              NumberOfBytes;   /* in:  byte count                   */
    MEMORY_CACHING_TYPE CacheType;       /* in:  cache attribute              */
    PVOID               pVirtualAddress; /* out: kernel VA                    */
} DXGKARGCB_MAPPHYSICALMEMORY, *PDXGKARGCB_MAPPHYSICALMEMORY;

/*
 * DXGKARGCB_UNMAP_PHYSICAL_MEMORY
 *
 * Argument structure for DxgkCbUnmapPhysicalMemory.
 */
typedef struct _DXGKRNL_LEGACY_ARGCB_UNMAP_PHYSICAL_MEMORY
{
    PVOID   pVirtualAddress;    /* in: kernel VA returned by MapPhysicalMemory */
    SIZE_T  NumberOfBytes;      /* in: byte count                              */
} DXGKRNL_LEGACY_ARGCB_UNMAP_PHYSICAL_MEMORY,
 *PDXGKARGCB_UNMAP_PHYSICAL_MEMORY;

/*
 * PDXGKCB_* callback typedefs and DXGK_INTERFACE are defined in dispmprt.h
 * (included above via dxgkrnl_private.h → dispmprt.h).  Do not redefine them
 * here to avoid duplicate-type conflicts.
 */

/*
 * DISPLAY_ADAPTER_HW_ID — UID passed to DxgkDdiSetPowerState to
 * target the adapter as a whole rather than a child display.
 */
#ifndef DISPLAY_ADAPTER_HW_ID
#define DISPLAY_ADAPTER_HW_ID  0xFFFEFFFFUL
#endif

/*
 * Minimum byte offset of the last required field.  We use this when
 * validating a miniport-supplied DriverInitDataSize: if the size is at
 * least this large the miniport has declared all WDDM 1.0 callbacks.
 */
#define DXGKRNL_DRIVER_INIT_DATA_MIN_SIZE \
    (FIELD_OFFSET(DRIVER_INITIALIZATION_DATA, DxgkDdiSetDisplayPrivateDriverFormat) + \
     sizeof(PDXGKDDI_SET_DISPLAY_PRIVATE_DRIVER_FORMAT))

/* ========================================================================
 * Adapter lifecycle states
 * ====================================================================== */
typedef enum _DXGKRNL_ADAPTER_STATE
{
    DxgkAdapterStateUninitialized  = 0,
    DxgkAdapterStateStopped,      /* AddDevice succeeded; Start not yet called */
    DxgkAdapterStateStarting,     /* Start is in progress; wait for completion */
    DxgkAdapterStateStarted,      /* DxgkDdiStartDevice succeeded             */
    DxgkAdapterStateStopping,     /* Stop admission and drain outstanding work */
    DxgkAdapterStateSurpriseRemoved, /* IRP_MN_SURPRISE_REMOVAL received       */
    DxgkAdapterStateRemoved,      /* IRP_MN_REMOVE_DEVICE received             */
} DXGKRNL_ADAPTER_STATE;

typedef enum _DXGKRNL_MMS2_ADAPTER_STATE
{
    DxgkMms2AdapterAbsent = 0,
    DxgkMms2AdapterCreated,
    DxgkMms2AdapterStarted,
    DxgkMms2AdapterBeginPending,
    DxgkMms2AdapterStopping,
    DxgkMms2AdapterStopped
} DXGKRNL_MMS2_ADAPTER_STATE;

typedef enum _DXGKRNL_MINIPORT_REGISTRATION_STATE
{
    DxgkMiniportRegistrationEmpty = 0,
    DxgkMiniportRegistrationInitializing,
    DxgkMiniportRegistrationRegistered,
    DxgkMiniportRegistrationUninitializing
} DXGKRNL_MINIPORT_REGISTRATION_STATE;

/* ========================================================================
 * DXGKRNL_MINIPORT_CONTEXT
 *
 * Allocated as a DriverObjectExtension for the miniport's DRIVER_OBJECT
 * (see IoAllocateDriverObjectExtension).  Its lifetime is bounded by the
 * miniport's driver lifetime.
 * ====================================================================== */
struct _DXGKRNL_MINIPORT_CONTEXT
{
    /*
     * Copy of the miniport's callback table captured at DxgkInitialize
     * time.  We keep a full copy rather than a pointer because the
     * caller may use a stack-allocated struct.
     */
    /* Use a large buffer so WDDM 2.0+ miniports' full callback tables fit
     * even when dxgkrnl is compiled with a Vista-era struct definition. */
    union {
        DRIVER_INITIALIZATION_DATA      s;      /* Full WDDM driver layout */
        KMDDOD_INITIALIZATION_DATA      dod;    /* DOD driver layout */
        UCHAR                           Raw[1024];
    } InitData;

    /* Byte count safely captured from the version-specific readable prefix. */
    ULONG                       InitDataSize;

    /* TRUE if this miniport is a Display-Only Driver (DOD). */
    BOOLEAN                     IsDisplayOnlyDriver;

    /* TRUE if InitData was filled as KMDDOD_INITIALIZATION_DATA layout
     * (via DxgkInitializeDisplayOnlyDriver).  FALSE means the full
     * DRIVER_INITIALIZATION_DATA layout is used (via DxgkInitialize). */
    BOOLEAN                     UseDodLayout;

    /* TRUE for the in-box basic-display fallback miniport (softgpu) —
     * the LiberNT equivalent of Windows' MSBDD.  The fallback only holds
     * the boot display until a real miniport acquires POST display
     * ownership, at which point dxgkrnl stops it (see
     * DxgkCbAcquirePostDisplayOwnership).  OS-side policy knob only; no
     * miniport-visible contract is attached to it. */
    BOOLEAN                     IsBasicDisplayFallback;
    BOOLEAN                     BasicDisplayNegotiatesModes;
    BOOLEAN                     IsBasicRenderAdapter;

    /*
     * Copy of the miniport's RegistryPath (NUL-terminated buffer
     * allocated from NonPagedPool with TAG_DXGK_REGISTRY).
     */
    UNICODE_STRING              RegistryPath;

    /*
     * List of DXGKRNL_ADAPTER instances created by DxgkpAddDevice
     * for this miniport.  Protected by AdapterListLock at DIRQL;
     * alternatively acquired as a FAST_MUTEX at PASSIVE_LEVEL for
     * operations that do not run under interrupt context.
     */
    KSPIN_LOCK                  AdapterListLock;
    LIST_ENTRY                  AdapterListHead;
    ULONG                       AdapterCount;

    /* The extension itself is owned by the I/O manager and survives
     * DxgkUnInitialize, so a failed or explicitly undone registration can
     * reuse it safely. */
    ULONG                       Signature;
    volatile LONG               RegistrationState;
    EX_RUNDOWN_REF              RegistrationRundown;
};

typedef struct _DXGKRNL_SUBMIT_DMA_BUFFER
{
    LIST_ENTRY                  ListEntry;
    DXGK_TRACKED_WORK_CORE      TrackedWork;
    ULONG                       SubmissionFenceId;
    ULONG64                     RefreshPresentId;
    D3DDDI_FLIPINTERVAL_TYPE     FlipInterval;
    PDXGKRNL_DMA_BUFFER         DmaBuffer;
    PDXGKRNL_DEVICE             Device;
    PDXGKRNL_CONTEXT            Context;
    HANDLE                      SourceAllocationHandle;
    HANDLE                      RefreshAllocationHandle;
    PDXGKVMM_ALLOCATION         SourceAllocation;
    PDXGKVMM_ALLOCATION         RefreshAllocation;
    PDXGKVMM_ALLOCATION         SourceOpenBindingReference;
    PDXGKVMM_ALLOCATION         DestinationOpenBindingReference;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID RefreshVidPnSourceId;
    ULONG_PTR                   ScanoutWindow;
    ULONG64                     CompositorGeneration;
    BOOLEAN                     CddPresent;
    RECT                        RefreshDstRect;
    BOOLEAN                     RefreshSharedPrimaryOnRetire;
    BOOLEAN                     ProgramSourceScanoutOnRetire;
    BOOLEAN                     UsesSharedSurface;
    BOOLEAN                     SharedSurfaceRundownHeld;
    ULONG64                     SharedSurfaceGeneration;
    BOOLEAN                     SourceIsSharedPrimary;
    BOOLEAN                     SourceIsSharedShadow;
    BOOLEAN                     TimeoutExempt;
    ULONG                       SourceWidth;
    ULONG                       SourceHeight;
    ULONG                       SourcePitch;
    ULONG                       RefreshWidth;
    ULONG                       RefreshHeight;
    PDXGKVMM_ALLOCATION        *PresentBindingReferenceList;
    UINT                        PresentBindingReferenceCount;
    PDXGKVMM_ALLOCATION        *OpenBindingReferenceList;
    UINT                        OpenBindingReferenceCount;
    PDXGKVMM_ALLOCATION        *AllocationReferenceList;
    PBOOLEAN                    AllocationWriteList;
    UINT                        AllocationReferenceCount;
    /* Paging packets need object lifetime without pretending the allocation
     * is render-admitted at its not-yet-committed placement. */
    PDXGKVMM_ALLOCATION        *LifetimeAllocationReferenceList;
    UINT                        LifetimeAllocationReferenceCount;
    ULONG                       NodeOrdinal;
    ULONG                       EngineOrdinal;
    PDXGKRNL_ADAPTER            Adapter;
    volatile LONG               ReservationActive;
    /* ResetFenceIdentities invalidates ownership from older epochs. */
    BOOLEAN                     FenceIdentityOwned;
    ULONG                       FenceIdentityEpoch;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    /* PASSIVE retire worker outcome; failed GPU work must never publish. */
    BOOLEAN                     CleanupAsCompleted;
#endif
    PDXGKRNL_DEVICE_WORK        DeviceWork;
    BOOLEAN                     DeviceWorkSupplied;
    BOOLEAN                     PresentPending;
    DXGK_SUBMISSION_ACCOUNTING  SubmissionAccounting;

    /* Optional monitored-fence signal fired when this submission's
     * GPU fence retires (WDDM signal-on-completion semantics for
     * hardware without GPU-writable fence values). */
    PVOID                       SignalSyncObjectReference;
    ULONG64                     SignalFenceValue;
    /* Owner of the fence when the packet itself belongs to no device. */
    PDXGKRNL_DEVICE             SignalDevice;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    /* The DMA stream writes the value; retirement retains lifetime only. */
    BOOLEAN                     SignalWrittenByGpu;
#endif
} DXGKRNL_SUBMIT_DMA_BUFFER, *PDXGKRNL_SUBMIT_DMA_BUFFER;

/*
 * Per-node completed-fence tracking cap (independent GPU engine queues can
 * complete out of global fence order).  WDDM exposes node-affinity and
 * pending-node sets as ULONG masks, so every node representable by those
 * contracts must have backing scheduler/accounting state.  The public DDI
 * topology can describe more nodes, but the mask-based paths cap a physical
 * adapter at 32.
 */
#define DXGK_MAX_TRACKED_NODES 32

/*
 * Per-node execution accounting.  The rules live in node_stats_core.h, which
 * has no dxgkrnl types so they can be exercised on their own; dxgkrnl adds
 * only the clock and the arrays.
 */
typedef DXGK_NODE_STATS  DXGKRNL_NODE_STATISTICS;
typedef PDXGK_NODE_STATS PDXGKRNL_NODE_STATISTICS;

/* Per-source present accounting cap.  A source past this is still presented
 * to; only its per-process present counters stop being kept. */
#define DXGK_MAX_TRACKED_VIDPN_SOURCES 8

/* Upper bound on miniport-declared GPU page-table levels. */
#define DXGK_MAX_PAGE_TABLE_LEVELS 6
#define DXGK_SUBMITTED_FENCE_IDENTITY_CAPACITY 8192
#define DXGK_SUBMITTED_FENCE_PUBLISHED_BIT 0x8000000000000000ULL
#define DXGK_SUBMITTED_FENCE_TOMBSTONE ((LONG64)-1)

/*
 * One pending-count slot per live WDDM 2.2 periodic notification makes the
 * fixed ISR-to-DPC table lossless for distinct NotificationIDs.  Repeated
 * interrupts for one ID coalesce into that slot's 64-bit count.
 */
#define DXGKRNL_PERIODIC_NOTIFICATION_CAPACITY \
    DXGK_PERIODIC_INTERRUPT_CORE_CAPACITY

#define DXGKP_TDR_LEVEL_OFF 0
#define DXGKP_TDR_LEVEL_BUGCHECK 1
#define DXGKP_TDR_LEVEL_RECOVER_VGA 2
#define DXGKP_TDR_LEVEL_RECOVER 3
#define DXGKP_TDR_DEBUG_BREAK 0
#define DXGKP_TDR_DEBUG_IGNORE_TIMEOUT 1
#define DXGKP_TDR_DEBUG_RECOVER_NO_PROMPT 2
#define DXGKP_TDR_DEBUG_RECOVER_UNCONDITIONAL 3
#define DXGKP_TDR_HISTORY_CAPACITY 64

typedef struct _TDR_CONFIG
{
    ULONG TdrDelay;
    ULONG TdrDdiDelay;
    ULONG TdrLevel;
    ULONG TdrLimitCount;
    ULONG TdrLimitTime;
    ULONG TdrDebugMode;
    ULONG TdrTestMode;
} TDR_CONFIG, *PTDR_CONFIG;

extern TDR_CONFIG g_TdrConfig;
BOOLEAN DxgkpBootLogHoldsDisplay(VOID);
BOOLEAN DxgkpScreenLogRequested(VOID);
BOOLEAN DxgkBootScreenDrawsToCopy(VOID);

NTSTATUS
DxgkDetachBootScreen(
    _In_ PHYSICAL_ADDRESS ApertureBase,
    _In_ ULONG AperturePageSize,
    _In_ ULONG FirstPage,
    _In_ ULONG PageCount);

/* Direct counters include every committed tracked submission.  The public
 * virtgpu escape path also precharges queued PREPARED work against these
 * initial admission limits; other producers are not quota-gated yet. */
#define DXGK_DEVICE_MAX_INFLIGHT 256
/* Aggregate initial admission cap across all devices of one process/adapter. */
#define DXGK_PROCESS_MAX_INFLIGHT 512
#define DXGK_PROCESS_MAX_QUEUED_BYTES (64 * 1024 * 1024)

typedef enum _DXGK_CONTEXT_ORDER_ROOM
{
    DxgkContextOrderRoomSync,
    DxgkContextOrderRoomWork,
    DxgkContextOrderRoomPresent
} DXGK_CONTEXT_ORDER_ROOM;

#define DXGKP_PRESENT_RECT_COUNT DXGK_PRESENT_CORE_MAX_SUBRECTS

/*
 * One runtime power component as declared by the miniport through
 * DXGKQAITYPE_POWERCOMPONENTINFO, plus the state dxgkrnl keeps for it while
 * the Power Framework drives its F-state.
 *
 * RequestedFState is DXGKP_POWER_FSTATE_NONE when no transition is pending.
 * A transition requested at raised IRQL is deferred to a work item, because
 * DxgkDdiSetPowerComponentFState is a PASSIVE_LEVEL DDI.
 */
#define DXGKP_POWER_FSTATE_NONE (-1)

/* No component of the required type was declared. */
#define DXGKP_POWER_COMPONENT_NONE 0xFFFFFFFFu

typedef struct _DXGKRNL_POWER_COMPONENT
{
    DXGK_POWER_RUNTIME_COMPONENT Info;
    volatile LONG                RequestedFState;
    volatile LONG                LastFState;
    volatile LONG                Active;
} DXGKRNL_POWER_COMPONENT, *PDXGKRNL_POWER_COMPONENT;

/* ========================================================================
 * DXGKP_ACPI_EVENTS
 *
 * Subscriptions that feed DxgkDdiNotifyAcpiEvent (acpievent.c).  Held in the
 * adapter rather than allocated, so a source that calls back late still
 * finds valid memory and is turned away by Rundown.
 * ====================================================================== */
/* VidPN sources whose gamma is tracked (matches DXGKP_MAX_SOURCES). */
/* Paths one commit can time (DXGKP_MAX_PATHS). */
#define DXGKP_MAX_COMMITTED_TARGETS 16
/* Sources and methods per source kept from the committed VidPN; the same
 * bounds as the VidPN object's (DXGKP_MAX_SOURCES,
 * DXGKP_MAX_MULTISAMPLING_METHODS in vidpn.h). */
#define DXGKP_COMMITTED_MSAA_SOURCES  16
/* Targets whose advanced colour state is kept. */
#define DXGKP_ADVANCED_COLOR_TARGETS  16
#define DXGKP_COMMITTED_MSAA_METHODS  32
/* Swizzling ranges arbitrated per adapter; a miniport may report more. */
#define DXGKP_MAX_SWIZZLING_RANGES 32
/* MPO return info names a failing plane in 4 bits: at most 16 layers. */
#define DXGKP_MPO_MAX_LAYERS 16
#define DXGKP_GAMMA_SOURCES 16
#define DXGKP_SCAN_STATE_SOURCES 16

typedef struct _DXGKP_SOURCE_SCAN_STATE
{
    ULONG64 Generation;
    ULONG Width;
    ULONG Height;
    D3DDDIFORMAT Format;
    D3DDDI_ROTATION Rotation;
    BOOLEAN HasPath;
    BOOLEAN PathLost;
} DXGKP_SOURCE_SCAN_STATE, *PDXGKP_SOURCE_SCAN_STATE;

typedef struct _DXGKP_ACPI_EVENTS
{
    BOOLEAN                     Subscribed;
    BOOLEAN                     AcpiNotificationsRegistered;
    EX_RUNDOWN_REF              Rundown;
    KSPIN_LOCK                  Lock;           /* guards Queue */
    LIST_ENTRY                  Queue;          /* DXGKP_ACPI_EVENT_RECORD */
    PIO_WORKITEM                WorkItem;
    volatile LONG               WorkQueued;     /* a delivery pass is queued */
    PVOID                       AcPowerSettingHandle;
    PVOID                       LidPowerSettingHandle;
    PVOID                       HwProfileNotificationEntry; /* dock/undock */
    volatile LONG               LastLidState;   /* -1 none delivered yet */
    ACPI_INTERFACE_STANDARD2    AcpiInterface;  /* valid while registered */
} DXGKP_ACPI_EVENTS, *PDXGKP_ACPI_EVENTS;

/* ========================================================================
 * DXGKRNL_ADAPTER
 *
 * Stored in the FDO's DeviceExtension.  Lifetime: AddDevice → RemoveDevice.
 * ====================================================================== */
#define DXGKRNL_MAX_SOURCE_PRIMARIES 16

/* The primary a further source of an extended desktop scans out; the desktop source uses the adapter's shared primary */
typedef struct _DXGKRNL_SOURCE_PRIMARY
{
    HANDLE                      AllocationHandle;
    D3DKMT_HANDLE               ResourceHandle;
    D3DKMT_HANDLE               GlobalShareHandle;
    ULONG                       Width;
    ULONG                       Height;
    D3DDDIFORMAT                Format;
    BOOLEAN                     ScannedOut;
} DXGKRNL_SOURCE_PRIMARY, *PDXGKRNL_SOURCE_PRIMARY;

/* What the miniport says about its hardware pointer; the sizes are zero without one */
typedef struct _DXGKRNL_POINTER_CAPS
{
    BOOLEAN                     Supported;
    ULONG                       MaxWidth;
    ULONG                       MaxHeight;
} DXGKRNL_POINTER_CAPS, *PDXGKRNL_POINTER_CAPS;

typedef struct _DXGKRNL_SOURCE_POINTER
{
    LONG                        X;
    LONG                        Y;
    BOOLEAN                     Visible;
    BOOLEAN                     ShapeValid;
} DXGKRNL_SOURCE_POINTER, *PDXGKRNL_SOURCE_POINTER;

typedef struct _DXGKP_RETIRED_SHADOW_FB
{
    struct _DXGKP_RETIRED_SHADOW_FB *Next;
    PVOID                       Fb;
    LONG                        MapCount;
} DXGKP_RETIRED_SHADOW_FB, *PDXGKP_RETIRED_SHADOW_FB;

/* How a v-sync notification identified the flip it latched: by address
 * (DXGK_INTERRUPT_CRTC_VSYNC) or by present id (..._WITH_MULTIPLANE_OVERLAY2).
 * Flip completion checks whichever the hardware actually reports. */
typedef struct _DXGKP_VSYNC_SAMPLE
{
    DECLSPEC_ALIGN(8) volatile LONG64 Address;
    DECLSPEC_ALIGN(8) volatile LONG64 PresentId;
    volatile LONG               ReportsAddress;
    volatile LONG               ReportsPresentId;
} DXGKP_VSYNC_SAMPLE, *PDXGKP_VSYNC_SAMPLE;

/*
 * DxgkpQueryDriverCaps
 *
 * DXGKQAITYPE_DRIVERCAPS query into a caller buffer of
 * DXGKP_DRIVERCAPS_QUERY_SIZE bytes.  The generous size absorbs
 * WDK-size DXGK_DRIVERCAPS writes from miniports built against newer
 * headers (WDDM 2.x/3.x additions); only the head of the structure —
 * stable since Vista and mirrored exactly by our DXGK_DRIVERCAPS — may
 * be interpreted.
 */
#define DXGKP_DRIVERCAPS_QUERY_SIZE 1024

struct _DXGKRNL_ADAPTER
{
    /* Back-pointer to the per-miniport driver context. */
    PDXGKRNL_MINIPORT_CONTEXT   MiniportContext;

    /*
     * PnP device object trio.
     *   FunctionalDeviceObject  — FDO created by dxgkrnl in AddDevice.
     *   PhysicalDeviceObject    — PDO supplied by the bus driver.
     *   LowerDeviceObject       — result of IoAttachDeviceToDeviceStack.
     */
    PDEVICE_OBJECT              FunctionalDeviceObject;
    PDEVICE_OBJECT              PhysicalDeviceObject;
    PDEVICE_OBJECT              LowerDeviceObject;

    /*
     * Runtime power management.  PoFxHandle is non-NULL once the miniport's
     * component table has been registered with the Power Framework; every
     * F-state transition then originates from PoFx, never from dxgkrnl
     * pinning components on its own.
     */
    POHANDLE                    PoFxHandle;
    PDXGKRNL_POWER_COMPONENT    PowerComponents;
    ULONG                       PowerComponentCount;
    /* Singleton components Windows tracks by type while building the table.
     * The D3-transition component holds a permanent active reference unless
     * it declares exactly two F-states. */
    ULONG                       PowerD3TransitionComponent;
    ULONG                       PowerMemoryRefreshComponent;
    BOOLEAN                     PowerD3TransitionTwoStates;
    volatile LONG               PowerManagementStarted;
    BOOLEAN                     RuntimePowerManagement;
    UNICODE_STRING              GraphicsPowerInterfaceName;
    BOOLEAN                     GraphicsPowerInterfaceEnabled;
    BOOLEAN                     GraphicsPowerInterfacePending;
    BOOLEAN                     SharedPowerOpen;
    KSPIN_LOCK                  SharedPowerLock;
    LIST_ENTRY                  SharedPowerRegistrations;
    WORK_QUEUE_ITEM             PowerFStateWorkItem;
    volatile LONG               PowerFStateWorkQueued;
    /* Held by a queued F-state worker until its final component-table access,
     * which follows the release of the queue slot. */
    EX_RUNDOWN_REF              PowerFStateRundownRef;
    EX_RUNDOWN_REF              PowerHandleRundownRef;  /* Miniport calls that use PoFxHandle */

    /*
     * Full registry path of the display adapter's PnP software key
     * (Control\\Class\\{ClassGuid}\\NNNN).  DXGK_DEVICE_INFO requires this
     * per-adapter path; the RegistryPath passed to the miniport DriverEntry
     * names the service key and is a different registry namespace.
     */
    UNICODE_STRING              DeviceRegistryPath;

    /*
     * Opaque per-device context returned by DxgkDdiAddDevice and passed
     * back as the first argument to every subsequent miniport DDI call.
     */
    PVOID                       MiniportDeviceContext;

    /* Closed immediately before the final DxgkDdiRemoveDevice callback.
     * Teardown paths must release OS tracking without calling the miniport
     * once this gate is closed. */
    KMUTEX                      MiniportCallbackMutex;
    volatile LONG               MiniportCallbacksValid;

    /* Nonblocking gate for ordinary KMD DDIs. Level-3 lifecycle and timeout
     * recovery serialize ordinary callbacks; the separate interrupt gate lets
     * ResetFromTimeout preserve the documented ISR/DPC execution contract. */
    KMUTEX                      KmdExclusiveMutex;
    KMUTEX                      KmdTransactionMutex;
    KMUTEX                      Level3TransitionMutex;
    volatile LONG               KmdCallsBlocked;
    volatile LONG               EngineResetActive;
    volatile LONG               KmdActiveCalls;
    volatile LONG               KmdMonitorPowerWindow;
    volatile PVOID              KmdExclusiveOwnerThread;
    volatile PVOID              KmdTransactionOwnerThread;
    volatile LONG               KmdTransactionDepth;
    PVOID                       KmdTraceBeginCaller, KmdTraceEndCaller;
    HANDLE                      KmdTraceOwnerPid;
    volatile PVOID              Level3TransitionOwnerThread;
    volatile LONG               Level3TransitionDepth;
    volatile LONG               InterruptCallbacksBlocked;
    volatile LONG               InterruptActiveCalls;

    KSPIN_LOCK                  SchedulerClassLock;
    PVOID                       SchedulerClassOwner;
    ULONG                       SchedulerClassDepth;
    BOOLEAN                     SchedulerClassKickPending;
    KEVENT                      SchedulerClassAvailable;
    volatile LONG               SchedulerClassKickQueued;
    WORK_QUEUE_ITEM             SchedulerClassKickWorkItem;

    /* Counts physically live VidMm allocations/resources, including deferred shared backings. */
    volatile LONG               VidMmBackingCount;
    KEVENT                      VidMmBackingsDrainedEvent;
    volatile LONG               VidMmDestroyWorkerCount;
    volatile LONG               VidMmDestroyQueuesBlocked;
    KEVENT                      VidMmDestroyWorkersDrainedEvent;
    /* Devices that a worker is finishing, and the event that tells there are none. Protected by AdapterMutex. */
    ULONG                       DeviceFinisherCount;
    KEVENT                      DeviceFinishersDrainedEvent;

    /* Current adapter lifecycle state. */
    DXGKRNL_ADAPTER_STATE       State;

    /* Administrative dxgmms2 ownership; AdapterMutex protects state/reason. */
    DXGMMS2_ADAPTER_HANDLE      Mms2Adapter;
    DXGKRNL_MMS2_ADAPTER_STATE Mms2State;
    DXGMMS2_STOP_REASON         Mms2StopReason;
    DXGMMS2_SCHEDULER_TIMELINE_INTERFACE_V1 Mms2Timeline;
    volatile LONG               Mms2TimelineValid;
    volatile LONG               Mms2TimelineCallsOpen;
    volatile LONG               Mms2TimelineActiveCalls;
    /* Serializes fence-table resets with reservations and late releases. */
    volatile LONG               SubmittedFenceIdentityEpoch;
    volatile LONG               SubmittedFenceIdentityResetting;
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Mms2ContextStreamInterface;

    /* dxgmms2 owns the scheduler run queues; this is the typed contract
     * dxgkrnl admits packets through and claims dispatches from. */
    DXGMMS2_SCHEDULER_INTERFACE_V1 Mms2SchedulerInterface;
    volatile LONG               Mms2SchedulerValid;
    /* Subsystems dxgmms2 reported as fully owned at StartAdapter, and the
     * highest WDDM version it reported as completely implemented. */
    ULONGLONG                   Mms2EnabledSubsystems;
    ULONG                       Mms2HighestCompleteWddmVersion;
    /* Video-memory ownership contract: the segment commit ledger and every
     * live placement live in dxgmms2 behind this interface. */
    DXGMMS2_VIDMM_INTERFACE_V1  Mms2VidMmInterface;
    volatile LONG               Mms2VidMmValid;
    volatile LONG               Mms2ContextStreamValid;

    /* Serializes start against stop, remove, and boot-display handover. */
    KEVENT                      AdapterStartCompletedEvent;
    ULONG                       AdapterStartGeneration;
    ULONG                       AdapterStartCompletedGeneration;
    NTSTATUS                    AdapterStartStatus;
    KEVENT                      PnpStartIdleEvent;
    volatile LONG               PnpStartFailed;

    /*
     * A real miniport can stop BasicDisplay while acquiring the firmware
     * framebuffer, then fail later in StartDevice. Retain the stopped
     * fallback FDO until the claimant either commits or rolls back that
     * handoff. The referenced device object pins PostDisplayFallbackAdapter.
     */
    DXGK_POST_DISPLAY_HANDOFF_CORE PostDisplayHandoffCore;
    PDXGKRNL_ADAPTER           PostDisplayFallbackAdapter;
    PDEVICE_OBJECT             PostDisplayFallbackDeviceObject;
    BOOLEAN                    PostDisplayFallbackRemoveRundownHeld;
    volatile LONG              PostDisplayTakeOverDeferred;
    volatile LONG              DisplaysAddedPending;

    /*
     * Native dxgkrnl disables its Basic Display fallback while a real
     * adapter takes over. Our fallback is a separate, synthetic
     * ROOT\BASICDISPLAY PDO, so suppress that devnode in device UI while it
     * is disabled and expose it again if rollback restarts it.
     */
    volatile LONG               BasicDisplayUiSuppressed;
    BOOLEAN                     IsBasicDisplayFallback;
    volatile LONG               MiniportStartFailed;
    volatile LONG               DeviceFailed;
    BOOLEAN                     StartDeferred;
    PCM_RESOURCE_LIST           DeferredResources;
    PCM_RESOURCE_LIST           DeferredTranslatedResources;

    /* Serializes concurrent PnP and boot-display handover stop requests. */
    KEVENT                      AdapterStopCompletedEvent;
    volatile LONG               AdapterStopInProgress;
    ULONG                       AdapterStopGeneration;
    ULONG                       AdapterStopCompletedGeneration;
    LONG                        AdapterStopIntentCount;
    NTSTATUS                    AdapterStopStatus;

    /* Blocks new user-mode work and drains references before stop/remove. */
    EX_RUNDOWN_REF              RundownRef;
    volatile LONG               RundownStarted;

    /* Device create/destroy owners that may temporarily hold a device off
     * DeviceListHead. Stop closes admission, drains these owners, and only
     * then takes its final device-list snapshot. */
    volatile LONG               DeviceLifecycleActiveOperations;
    KEVENT                      DeviceLifecycleOperationsDrainedEvent;

    /* Pins the FDO, lower stack pointer, and callback context until remove. */
    EX_RUNDOWN_REF              RemoveRundownRef;
    volatile LONG               RemoveRundownStarted;

    /* Pins adapter-owned state used by reverse callbacks through the final
     * DxgkDdiRemoveDevice call. */
    EX_RUNDOWN_REF              ReverseCallbackRundownRef;
    volatile LONG               ReverseCallbackRundownStarted;

    /* TRUE only after the final DxgkDdiRemoveDevice ownership boundary. */
    BOOLEAN                     MiniportRemoveDeviceComplete;

    /*
     * Stable identities assigned once when the adapter FDO is created.
     * DXGK_START_INFO publishes both values to the miniport, while the LUID
     * is also used by the D3DKMT adapter-open and enumeration paths.
     */
    GUID                        AdapterGuid;
    WCHAR                       VideoId[40];
    DXGK_WDDMVERSION            DriverWddmVersion;
    ULONG                       BlockListFlags;
    BOOLEAN                     BlockListInitialized;
    BOOLEAN                     KernelBlockListTooLarge;
    BOOLEAN                     RuntimeBlockListTooLarge;
    PWCHAR                      KernelBlockList;
    ULONG                       KernelBlockListBytes;
    PWCHAR                      RuntimeBlockList;
    ULONG                       RuntimeBlockListBytes;
    LONG                        ExcludeAccessActive;
    LONG                        BridgeAccessExcluded;
    BOOLEAN                     LinkQuiescentInterfaceValid;
    PCI_EXPRESS_LINK_QUIESCENT_INTERFACE LinkQuiescentInterface;
    BOOLEAN                     RootPortInterfaceValid;
    PCI_EXPRESS_ROOT_PORT_INTERFACE RootPortInterface;
    PVOID                       FrameBufferSaveSection;
    ULONGLONG                   FrameBufferSaveSize;
    PVOID                       FrameBufferSaveView;
    PMDL                        FrameBufferSaveMdl;
    DXGK_ADL                   *FrameBufferSaveAdl;
    DXGKDDI_FEATURE_INTERFACE   KmdFeatureInterface;
    BOOLEAN                     KmdFeatureInterfaceValid;
    FAST_MUTEX                  KmdFeatureCacheLock;
    ULONGLONG                   KmdFeatureCached;
    DXGKARG_QUERYFEATURESUPPORT KmdFeatureCache[DXGK_DRIVER_FEATURE_MAX];
    UCHAR                       DriverFeatureSupportState[DXGK_DRIVER_FEATURE_MAX];
    LUID                        AdapterLuid;

    /*
     * Topology reported by DxgkDdiStartDevice:
     *   NumberOfVideoPresentSources — display output count.
     *   NumberOfChildren            — child device count (monitors, etc.).
     */
    ULONG                       NumberOfVideoPresentSources;
    ULONG                       NumberOfChildren;

    /*
     * Child descriptor array, Pool-allocated with TAG_DXGK_RESOURCES.
     * Filled in during DxgkDdiQueryChildRelations; NULL until then.
     * Count matches NumberOfChildren.
     */
    PDXGK_CHILD_DESCRIPTOR      ChildDescriptors;
    struct _DXGK_CHILD_CONNECTION_RECORD *ChildConnectionRecords;
    ULONG                       ChildConnectionRecordCount;
    DECLSPEC_ALIGN(8) volatile LONG64 ChildEnumerationEpoch;
    volatile LONG               ChildRelationsEnumerated;
    ULONG                       IntegratedDisplayCount;
    ULONG                       IntegratedDisplayUids[DXGK_MAX_INTEGRATED_DISPLAYS];
    UINT                        IntegratedDisplayOrientations[DXGK_MAX_INTEGRATED_DISPLAYS];

    /*
     * Runtime segment array (PDXGKRNL_SEGMENT), Pool-allocated with
     * TAG_VIDMM_SEGMENT by DxgkVidMmInitializeAdapter.  Typed PVOID to
     * avoid a circular header dependency on vidmm.h; cast to
     * PDXGKRNL_SEGMENT by vidmm.c callers.  NULL until adapter start.
     * Count is stored in SegmentCount.
     */
    PVOID                       Segments;           /* PDXGKRNL_SEGMENT */
    ULONG                       SegmentCount;

    /*
     * GPU engine / node count.
     * Filled from DXGKQAITYPE_DRIVERCAPS.GpuEngineTopology; it is unrelated
     * to runtime-power component enumeration and governs scheduling policy.
     */
    ULONG                       NodeCount;

    /*
     * Per-node execution accounting, indexed by node ordinal.  Adapter start
     * refuses any topology with more nodes than DXGK_MAX_TRACKED_NODES, so
     * NodeCount never indexes past this array and the accounting path never
     * has to allocate at DISPATCH_LEVEL.
     */
    /* Serializes packet charges and timestamped snapshots for the adapter,
     * its processes and system work. Never acquired from the miniport ISR. */
    KSPIN_LOCK                 NodeStatisticsLock[DXGK_MAX_TRACKED_NODES];
    DXGKRNL_NODE_STATISTICS     NodeStatistics[DXGK_MAX_TRACKED_NODES];

    /*
     * The share of the above that belongs to dxgkrnl's own work rather than
     * to any client process: paging and other contextless submissions.  It
     * is a subset of NodeStatistics, not a separate clock.
     */
    DXGKRNL_NODE_STATISTICS     SystemNodeStatistics[DXGK_MAX_TRACKED_NODES];

    /*
     * Performance-counter frequency captured once at adapter start, so the
     * DISPATCH_LEVEL accounting path never has to ask for it and every
     * conversion of RunningTicks uses the same divisor.
     */
    LONG64                      PerformanceFrequency;

    /* Adapter-wide counters answered by D3DKMTQueryStatistics(ADAPTER). */
    volatile LONG               TdrDetectedCount;
    volatile LONG               VsyncInterruptEnabled;
    volatile LONG               VsyncEnableDeferred;
    DXGK_VSYNC_POWER_CORE       VsyncPower;
    volatile LONG               VsyncEnableBlocked;
    KMUTEX                      VsyncControlMutex;
    WORK_QUEUE_ITEM             VsyncPowerWorkItem;

    /* Stable head fields cached from DXGKQAITYPE_DRIVERCAPS. */
    PHYSICAL_ADDRESS            HighestAcceptableAddress;
    ULONGLONG                   ApertureSegmentCommitLimit;
    DXGK_SCHEDULINGCAPS         SchedulingCaps;
    DXGK_FLIPCAPS              FlipCaps;

    /* GPU MMU declaration cached from DXGKQAITYPE_GPUMMUCAPS at start.
     * Valid only when the miniport reports a nonzero virtual address
     * width; physical-mode adapters leave this invalid and every GPUVA
     * mapping path stays truthfully refused. */
    DXGK_GPUMMUCAPS             GpuMmuCaps;
    BOOLEAN                     GpuMmuCapsValid;

    /* End of the low GPU addresses the miniport asked for with its context allocations, zero when it has not. */
    volatile LONG64             GpuVaDriverWindow;

    /* Miniport-declared page-table geometry, index 0 = leaf level. */
    DXGK_PAGE_TABLE_LEVEL_DESC  PageTableLevels[DXGK_MAX_PAGE_TABLE_LEVELS];
    BOOLEAN                     PageTableLevelsValid;

    /* Cached while hardware is present.  A running-device surprise-removal
     * IRP must not query capabilities after the adapter has disappeared. */
    BOOLEAN                     SupportSurpriseRemoval;
    BOOLEAN                     SupportPerEngineTdr;
    BOOLEAN                     HybridDiscrete;
    BOOLEAN                     HybridIntegrated;
    BOOLEAN                     SupportMultiPlaneOverlay;
    UINT                        MaxOverlayPlanes;
    BOOLEAN                     IndependentVidPnVSyncControl;
    BOOLEAN                     SupportContextlessPresent;
    BOOLEAN                     DisplayableSupport;
    ULONG                       DriverCapsWddmVersion;
    FAST_MUTEX                  DriverCapsLock;
    NTSTATUS                    DriverCapsStatus;
    union
    {
        DXGK_DRIVERCAPS         Caps;
        UCHAR                   Buffer[DXGKP_DRIVERCAPS_QUERY_SIZE];
    } DriverCaps;
    BOOLEAN                     SurpriseRemovalHandled;

    /*
     * Interrupt state registered by dxgkrnl on behalf of the miniport.
     * InterruptMessageTable owns message-based connections; InterruptObject
     * owns a line-based connection and aliases message zero for synchronized
     * reverse callbacks.
     */
    PKINTERRUPT                 InterruptObject;
    PIO_INTERRUPT_MESSAGE_INFO  InterruptMessageTable;
    KSPIN_LOCK                  InterruptMessageLock;
    BOOLEAN                     InterruptMessageBased;
    ULONG                       InterruptMessageCount;

    /* Saved interrupt resource info for deferred connection. */
    ULONG                       InterruptVector;
    KIRQL                       InterruptLevel;
    KAFFINITY                   InterruptAffinity;
    BOOLEAN                     InterruptShared;
    KINTERRUPT_MODE             InterruptMode;

    /*
     * SpinLock protecting the ISR ↔ DPC notification path.
     * Acquired at DIRQL inside the ISR; must be acquired at DIRQL
     * in any code that touches interrupt-sensitive fields.
     */
    KSPIN_LOCK                  InterruptLock;
    /*
     * Lossless bounded handoff for interrupt type 14.  One slot exists per
     * allowed live periodic NotificationID and repeated pulses coalesce into
     * PendingCount.  All fields are protected by InterruptLock.
     */
    DXGK_PERIODIC_INTERRUPT_CORE PeriodicInterruptCore;
    BOOLEAN                     PeriodicInterruptOverflowReported;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    /* Type-11 notifications coalesce by node until the adapter DPC evaluates
     * the GPU-written regular monitored-fence pages. */
    volatile LONG               MonitoredFencePendingNodes;
#endif

    /*
     * DPC object queued by the ISR to defer miniport DPC work.
     * Calls MiniportContext->InitData.DxgkDdiDpcRoutine.
     */
    KDPC                        DpcObject;
    KDPC                        NotifyDpcObject;

    /*
     * Bounded interrupt-path tracing state used to debug init-time stalls.
     * These counters are reset at each DxgkAdapterStart and sampled from
     * the ISR / QueueDpc / DPC paths to avoid unbounded serial log spam.
     */
    volatile LONG               InterruptCount;
    volatile LONG               QueueDpcCount;
    volatile LONG               DpcCount;
    volatile LONG               NotifyInterruptTypeCount[32];
    volatile LONG               LastDmaCompletedFence;
    volatile LONG64             LastDmaCompletedCounter;
    /* TDR diagnostics: interrupt-time stamps and interrupts that produced
     * no scheduler notification (miniport-internal or unclaimed). */
    volatile LONG               NotifyTotalCount;
    volatile LONG64             LastIsrTime100ns;
    volatile LONG64             LastDmaNotifyTime100ns;
    volatile LONG               OtherIsrCount;
    volatile LONG64             LastOtherIsrTime100ns;
    volatile LONG               LastOtherIsrMessage;
    volatile LONG               UnhandledIsrCount;
    /* TDR diagnostics: runtime power component callback activity. */
    volatile LONG               PowerActiveCalls;
    volatile LONG               PowerIdleCalls;
    volatile LONG               PowerLatencyCalls;
    volatile LONG               PowerResidencyCalls;
    volatile LONG               PowerControlRequestCalls;
    /* Reverse-callback mappings taken, so a failed start says how far it got. */
    volatile LONG               MapMemoryCallCount;
    volatile LONG               PowerFStateCompleteCalls;
    DXGK_PHYSICALADAPTERCAPS    PhysicalAdapterCaps;
    BOOLEAN                     PhysicalAdapterCapsValid;
    volatile LONG               ContextAllocationCreateCount;
    volatile LONG               ContextAllocationMapCount;
    volatile LONG               ContextAllocationUpdateCount;
    /* Reverse-callback requests a failed start would otherwise leave
     * unexplained: ACPI evaluations, service queries, POST ownership. */
    volatile LONG               AcpiEvalCount;
    volatile LONG               QueryServicesCount;
    BOOLEAN                     MpoStretchSupported[16];
    BOOL                        MpoHudSupported;
    LIST_ENTRY                  SpbResourceList;
    FAST_MUTEX                  SpbResourceLock;
    volatile LONG               PostDisplayAcquireCount;
    /* KMTQAITYPE_UMOPENGLINFO answer cached after the first successful
     * registry query; the adapter's ICD registration does not change while
     * it is started and the query is on the ICD's per-present path. */
    D3DKMT_OPENGLINFO           CachedOpenGlInfo[2];
    volatile LONG               OpenGlInfoCached[2];
    DECLSPEC_ALIGN(8) volatile LONG64 UserModeDriverState;
    /* TDR diagnostics: paging-buffer build accounting per operation type. */
    volatile LONG               PagingBuildCount[16];
    volatile LONG               PagingZeroByteBuildCount[16];
    volatile LONG64             PagingBuildBytes[16];
    volatile LONG               PagingPacketCount[16];

    volatile LONG               PowerLastActiveComponent;
    volatile LONG               PowerLastIdleComponent;
    volatile LONG64             PowerLastActiveTime100ns;
    volatile LONG64             PowerLastIdleTime100ns;
    volatile LONG64             LastMiniportDpcCompletedCounter;
    volatile LONG               LastPageFaultFence;
    volatile LONGLONG           LastPageFaultPrimitiveSequence;
    volatile LONG               LastPageFaultPipelineStage;
    volatile LONG               LastPageFaultBindTableEntry;
    volatile LONG               LastPageFaultFlags;
    volatile LONGLONG           LastPageFaultVirtualAddress;
    volatile LONG               LastPageFaultNode;
    volatile LONG               LastPageFaultEngine;
    volatile LONG               LastPageFaultLevel;
    volatile LONG               LastPageFaultErrorCode;
    volatile LONG64             LastPageFaultProcessHandle;
    ULONGLONG                   InterruptTraceEpoch100ns;

    /*
     * Synchronisation event used by DxgkCbSynchronizeExecution to
     * coordinate between PASSIVE_LEVEL callers and the interrupt ISR.
     */

    /*
     * Mutex serialising all PASSIVE_LEVEL adapter state mutations
     * (device-list modifications, resource assignments, etc.).
     */
    KMUTEX                     AdapterMutex;
    /* Processes holding a stable power request; a leaf lock so process teardown can take it. */
    KMUTEX                     StablePowerMutex;
    LONG                       StablePowerReferences;

    /* Serializes replacement of the active VidPn and every adapter-level
     * reader that does not already hold an explicit VidPn reference.  The
     * shared-primary mutex is always acquired before this mutex. */
    KMUTEX                     VidPnMutex;

    /* Vista overlay DDIs form one non-reentrant callback class. */
    KMUTEX                     OverlayMutex;

    /* Serializes PASSIVE-level shared-primary/shadow lazy lifecycle. Readers
     * retain one coherent generation through SharedSurfaceRundown; writers
     * drain it before replacing handles, geometry, or ShadowFb backing. */
    KMUTEX                     SharedPrimaryMutex;
    EX_RUNDOWN_REF              SharedSurfaceRundown;
    ULONG64                     SharedSurfaceGeneration;
    ULONG                       SharedSurfaceMutationDepth;
    DXGKP_SOURCE_SCAN_STATE     SourceScanStates[DXGKP_SCAN_STATE_SOURCES];
    volatile LONG               SharedSurfaceAvailable;

    /*
     * Dxgkrnl-owned copies of the PCI resource lists supplied with
     * IRP_MN_START_DEVICE. Both pointers are NULL before Start and after Stop;
     * reverse callbacks must never retain pointers into the completed IRP.
     */
    PCM_RESOURCE_LIST           AllocatedResources;     /* raw (bus-relative)  */
    PCM_RESOURCE_LIST           TranslatedResources;    /* translated (system) */

    /* Parent-owned interface for this adapter's PCI configuration space. */
    BUS_INTERFACE_STANDARD      PciBusInterface;
    BOOLEAN                     PciBusInterfaceValid;

    /*
     * Power state tracking.
     */
    DEVICE_POWER_STATE          DevicePowerState;
    SYSTEM_POWER_STATE          SystemPowerState;
    BOOLEAN                     KmtRequestsHeld;
    BOOLEAN                     SleptInD0;
    BOOLEAN                     DisplayRestorePending;
    BOOLEAN                     DisplayModeLost;

    /* What a wake could not finish is tried again later, for a limited time. */
    KSPIN_LOCK                  RecoveryLock;
    KTIMER                      RecoveryTimer;
    KDPC                        RecoveryDpc;
    WORK_QUEUE_ITEM             RecoveryWorkItem;
    volatile LONG               RecoveryActive;
    ULONG                       RecoveryStops;
    ULONG                       RecoveryTries;
    BOOLEAN                     RecoveryAgain;

    /*
     * Child PDO linked list.  One entry per child device returned by
     * DxgkDdiQueryChildRelations.  Entries are DXGK_CHILD_PDO_EXTENSION
     * nodes linked via their ListEntry field.
     *
     * Protected by ChildListLock, an ordinary spin lock: take it only with
     * KeAcquireSpinLock, never as a queued spin lock.
     */
    KSPIN_LOCK                  ChildListLock;
    LIST_ENTRY                  ChildListHead;
    ULONG                       ChildPdoCount;
    PVOID                       DisplayPowerSettingHandle;
    volatile LONG               ConsoleDisplayOff;

    /*
     * List of DXGKRNL_DEVICE instances created against this adapter.
     * Protected by AdapterMutex at PASSIVE_LEVEL.
     */
    LIST_ENTRY                  DeviceListHead;

    /*
     * VidPN (Video Present Network) handle for this adapter.
     * Created at DxgkAdapterStart time; destroyed at DxgkAdapterStop.
     * Typed PVOID to avoid pulling vidpn.h into this header; cast to
     * PDXGKP_VIDPN by vidpn.c callers.  NULL until adapter start.
     */
    PVOID                       VidPn;              /* PDXGKP_VIDPN */

    /*
     * Shared primary resource exposed to win32k/cdd for full WDDM
     * adapters. Created lazily from the miniport's standard
     * shared-primary allocation data and opened through the D3DKMT
     * GetSharedPrimaryHandle/OpenResource path.
     */
    D3DKMT_HANDLE               SharedPrimaryResourceHandle;
    D3DKMT_HANDLE               SharedPrimaryGlobalShareHandle;
    HANDLE                      SharedPrimaryAllocationHandle;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SharedPrimaryVidPnSourceId;
    ULONG                       SharedPrimaryWidth;
    ULONG                       SharedPrimaryHeight;
    D3DDDIFORMAT                SharedPrimaryFormat;
    BOOLEAN                     SharedPrimaryIsGopBacked;
    /* Guarded by SharedPrimaryMutex */
    DXGKRNL_SOURCE_PRIMARY      SourcePrimaries[DXGKRNL_MAX_SOURCE_PRIMARIES];
    D3DKMT_HANDLE               SharedShadowResourceHandle;
    D3DKMT_HANDLE               SharedShadowGlobalShareHandle;
    HANDLE                      SharedShadowAllocationHandle;
    ULONG                       SharedShadowWidth;
    ULONG                       SharedShadowHeight;
    ULONG                       SharedShadowPitch;
    D3DDDIFORMAT                SharedShadowFormat;

    /*
     * Shadow framebuffer tracking for DOD (Display Only Driver) present path.
     * ShadowFb is the kernel VA of the NonPagedPool shadow framebuffer that
     * cdd renders into. ShadowFbPitch is the byte stride and
     * ShadowFbSize is the total byte count.
     * Set during IOCTL_VIDEO_MAP_VIDEO_MEMORY; cleared at adapter stop.
     */
    PVOID                       ShadowFb;
    ULONG                       ShadowFbPitch;
    ULONG                       ShadowFbSize;
    BOOLEAN                     ShadowFbPoolOwned;
    volatile LONG               ShadowFbMapCount;
    PDXGKP_RETIRED_SHADOW_FB    RetiredShadowFbs;
    HANDLE                      RetiredShadowAllocationHandle;
    D3DKMT_HANDLE               RetiredShadowResourceHandle;
    PVOID                       RetiredShadowAllocationFb;

    /*
     * Desktop geometry. VidPnCommitted denotes a hardware topology;
     * HeadlessDesktop denotes a detached source with no scanout target.
     */
    ULONG                       CommittedWidth;
    ULONG                       CommittedHeight;
    ULONG                       InheritedDesktopWidth;
    ULONG                       InheritedDesktopHeight;
    BOOLEAN                     VidPnCommitted;
    BOOLEAN                     HeadlessDesktop;
    BOOLEAN                     DisplayCommitFailed;
    BOOLEAN                     MonitorEventValid;
    ULONG                       MonitorEventChildUid;
    ULONG64                     MonitorEventConnectSequence;
    DXGK_HOTPLUG_OUTPUT_ORDER   OutputOrders[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS];
    DXGK_HOTPLUG_OUTPUT_ORDER   OutputOrderInUse;
    BOOLEAN                     OutputOrdersLoaded;
    BOOLEAN                     OutputOrdersChanged;
    struct _DXGKP_DISPLAY_MODE_CACHE *DisplayModeCache;
    struct _DXGKP_DISPLAY_MODE_CACHE *SourceModeCaches[DXGKRNL_MAX_SOURCE_PRIMARIES];
    struct _DXGKP_DISPLAY_MODE_CACHE *OffDesktopModeCaches[DXGKRNL_MAX_SOURCE_PRIMARIES];
    /* The outputs that sources off the desktop would drive, as of a rebuild; the sources with one, and those whose modes the driver refused to list */
    LONG64                      OffDesktopTargetGeneration;
    ULONG                       OffDesktopTargets[DXGKRNL_MAX_SOURCE_PRIMARIES];
    ULONG                       OffDesktopTargetMask;
    ULONG                       OffDesktopRefusedMask;
    /* The connection that each source showed or would show as of a rebuild, 0 without one, and the sources that were off */
    ULONG64                     SourceConnectSequences[DXGKRNL_MAX_SOURCE_PRIMARIES];
    ULONG                       OffDesktopRebuiltMask;
    ULONG                       DisplayModeGeneration;
    DECLSPEC_ALIGN(8) volatile LONG64 HotPlugGeneration;
    LONG64                      HotPlugRebuiltGeneration;
    volatile LONG               HotPlugWorkActive;
    WORK_QUEUE_ITEM             HotPlugWorkItem;
    volatile LONG               ConnectorChangePending;
    BOOLEAN                     HotPlugDetectEnabled;

    /*
     * Link re-training after SetTimingsFromVidPn reports
     * LinkConfigurationFailed.  Attempts counts consecutive failures and is
     * cleared by a mode set whose link came up; Pending records a retry that
     * could not be queued because the adapter had not finished starting.
     */
    volatile LONG               LinkRetrainAttempts;
    volatile LONG               LinkRetrainPending;
    /* Sources (bit per VidPN source) whose link is being configured: the
     * driver reported LinkConfigurationStarted and not yet Succeeded or
     * Failed.  Scan-out is stopped there, so flips cannot complete. */
    volatile LONG               LinkConfiguringSources;
    /* Bumped on every link-configuration transition, so a v-blank wait can
     * tell that a configuration began and ended while it slept. */
    volatile LONG               LinkConfigGeneration;

    /*
     * Gamma per VidPN source, as last applied through D3DKMTSetGammaRamp.
     * The buffer is allocated once, at the largest ramp size, and overwritten
     * in place: committed VidPN paths point at it, so it must stay valid for
     * the adapter's life.  It is handed to the driver with every mode set,
     * which would otherwise reset the source to identity.
     */
    PVOID                       SourceGammaBuffer[DXGKP_GAMMA_SOURCES];
    D3DDDI_GAMMARAMP_TYPE       SourceGammaType[DXGKP_GAMMA_SOURCES];
    SIZE_T                      SourceGammaSize[DXGKP_GAMMA_SOURCES];
    PDXGKRNL_DEVICE             SourceGammaDevice[DXGKP_GAMMA_SOURCES];

    /*
     * Advanced colour (HDR), per target.  Requested is what the user asked
     * for and survives mode sets; Active, Encoding and BitsPerColor are what
     * the last commit drove.  HdrActiveSources (bit per VidPN source) lets
     * the flip path see, without the lock, which sources scan out to an HDR
     * signal.  Guarded by AdvancedColorLock.
     */
    KSPIN_LOCK                  AdvancedColorLock;
    struct
    {
        D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId;
        BOOLEAN                 Requested;
        BOOLEAN                 Active;
        UCHAR                   Encoding;       /* DISPLAYCONFIG_COLOR_ENCODING */
        UCHAR                   BitsPerColor;
    }                           AdvancedColor[DXGKP_ADVANCED_COLOR_TARGETS];
    ULONG                       AdvancedColorCount;
    volatile LONG               HdrActiveSources;

    /* Colorimetry last reported through SetTargetAdjustedColorimetry(2), so
     * it is reported again only when it changes. */
    BOOLEAN                     ReportedColorimetryValid;
    D3DDDI_VIDEO_PRESENT_TARGET_ID ReportedColorimetryTarget;
    DXGK_COLORIMETRY            ReportedColorimetry;

    /* Timing firmware left running, as the driver described it in answer to
     * DXGK_RFVR_FIRMWARE at start.  Used only by the first commit. */
    BOOLEAN                     FirmwareTimingValid;
    D3DDDI_VIDEO_PRESENT_TARGET_ID FirmwareTargetId;
    D3DKMDT_VIDEO_SIGNAL_INFO   FirmwareTargetTiming;
    D3DKMDT_WIRE_FORMAT_AND_PREFERENCE FirmwareWireFormat;
    BOOLEAN                     SystemDisplayEnabled;
    D3DDDIFORMAT                SystemDisplayColorFormat;

    /* POST display info from DxgkCbAcquirePostDisplayOwnership. */
    ULONG                       PostDisplayWidth;
    ULONG                       PostDisplayHeight;
    PHYSICAL_ADDRESS            PostDisplayPhysicalAddress;
    ULONG                       PostDisplayPitch;
    PVOID                       PostDisplayVirtualAddress;
    SIZE_T                      PostDisplayMappingSize;

    /* Software VBlank source used only by display-only miniports. */
    KTIMER                      PresentTimer;
    KDPC                        PresentDpc;
    BOOLEAN                     PresentTimerActive;
    BOOLEAN                     PresentTimerParked;
    ULONGLONG                   PresentTimerOrigin;
    KMUTEX                      PresentLifecycleMutex;

    /*
     * Hardware-pointer bridge state: the display driver's XPDM pointer
     * IOCTLs (IOCTL_VIDEO_SET_POINTER_ATTR/POSITION/ENABLE/DISABLE) are
     * translated onto the miniport's DxgkDdiSetPointerShape/Position DDIs
     * in display.c.  Capabilities come from the miniport's
     * DxgkDdiQueryAdapterInfo(DXGKQAITYPE_DRIVERCAPS), queried once.
     * All state is written from the display IOCTL dispatch at PASSIVE_LEVEL.
     */
    KSPIN_LOCK                  PointerCapsLock;        /* guards the next three; never held across a miniport call */
    BOOLEAN                     PointerCapsQueried;
    ULONG                       PointerCapsChanges;     /* counts what DxgkCbNotifyCursorSupportChange reported */
    DXGKRNL_POINTER_CAPS        PointerCaps;
    /* One pointer per VidPn source, driven by that source's display device */
    DXGKRNL_SOURCE_POINTER      Pointers[DXGKRNL_MAX_SOURCE_PRIMARIES];

    /*
     * Set when the miniport was already stopped through
     * DxgkDdiStopDeviceAndReleasePostDisplayOwnership (boot display
     * handover).  DxgkAdapterStop then skips the duplicate
     * DxgkDdiStopDevice call.
     */
    BOOLEAN                     MiniportDeviceStopped;

    /*
     * TDR watchdog: a 1 Hz timer watches the oldest tracked submission;
     * when it stops making progress for DXGKP_TDR_STUCK_TICKS ticks a
     * work item drives DxgkDdiResetFromTimeout/RestartFromTimeout.
     */
    KTIMER                      TdrTimer;
    KDPC                        TdrDpc;
    WORK_QUEUE_ITEM             TdrWorkItem;
    volatile LONG               TdrWorkQueued;
    ULONG                       TdrWorkFence;
    ULONG                       TdrWorkCompletedFence;
    LONG64                      TdrWorkCompletedPreemptions;
    ULONG                       TdrWorkPreemption;
    ULONG                       TdrWorkNode;
    ULONG                       TdrWorkEngine;
    /* Set when an OS-handled timed operation expires: the next TDR pass
     * resets the adapter whether or not a submission is stuck. */
    volatile LONG               TdrResetRequested;
    /* Evictions whose freed memory is still reachable through old GPU mappings. */
    volatile LONG               StaleMappingRetries;
    volatile LONG               StaleMappingsUntilReset;
    volatile LONG               HeldPlacements;
    /* The requested reset gives the display back after a debugger stop, so it is no GPU failure */
    volatile LONG               TdrStopScreenReset;
    ULONG                       TdrLastObservedFence;
    ULONG                       TdrLastObservedNode;
    ULONG                       TdrLastObservedEngine;
    ULONG                       TdrLastObservedCompletedFence;
    LONG64                      TdrLastObservedPreemptions;
    ULONG                       TdrStuckTicks;
    ULONGLONG                   TdrLastProgressTime100ns;
    volatile LONG               TdrTimerActive;
    volatile LONG               TdrTimerParked;
    ULONG                       TdrIdleTicks;
    KSPIN_LOCK                  TdrTimerLock;
    volatile LONG               TdrOwnershipUncertain;
    volatile LONG               TdrCompletionNotificationsEnabled;
    TDR_CONFIG                  TdrConfig;
    KSPIN_LOCK                  TdrHistoryLock;
    ULONGLONG                   TdrRecoveryTimestamps[DXGKP_TDR_HISTORY_CAPACITY];
    ULONG                       TdrRecoveryWriteIndex;
    ULONG                       TdrRecoveryEntryCount;
    KTIMER                      TdrDdiTimer;
    KDPC                        TdrDdiDpc;
    volatile LONG               TdrDdiTimerArmed;

    /*
     * Miniport CRTC_VSYNC notifications are recorded by the ISR and consumed
     * by the adapter DPC for the ordinary presentation queues.
     */
    volatile LONG               VsyncPending;
    volatile LONG               ScanoutModeChangePending;
    volatile LONG               DeferredVisibleSourceMask;
    volatile LONG               OffDesktopSourceMask;
    DECLSPEC_ALIGN(8) volatile LONG64 OffDesktopSourceSize[32];
    ULONG                       ScanoutModeChangeWidth[32];
    ULONG                       ScanoutModeChangeHeight[32];
    /* The ISR records the effective scan address independently of the
     * dynamically allocated present queues. Queue teardown can therefore
     * close admission without racing a DIRQL callback. */
    DECLSPEC_ALIGN(8) volatile LONG64 VsyncScanoutSequence[32];
    /* Mode sets the miniport accepted for each source. */
    DECLSPEC_ALIGN(8) volatile LONG64 ScanoutModeSetGeneration[32];
    DECLSPEC_ALIGN(8) volatile LONG64 ScanoutSourceSize[32];
    volatile LONG               ScanoutSourceFormat[32];
    /* What each v-sync notification reported.  The sequence selects the
     * sample of the latest v-sync with its low bit; the ISR writes the other
     * one before the sequence advances. */
    DXGKP_VSYNC_SAMPLE          VsyncSamples[32][2];
    DECLSPEC_ALIGN(8) volatile LONG64 VsyncTargetSourceMap[32];

    /*
     * Overlay planes the miniport asked, in a v-sync notification, to hear
     * about once their new configuration took effect
     * (DXGKCB_NOTIFY_MPO_VSYNC_FLAGS.PostPresentNeeded).  The ISR records a
     * layer bit and its present id; the source's v-sync worker calls
     * DxgkDdiPostMultiPlaneOverlayPresent at PASSIVE_LEVEL.
     */
    /*
     * Targets the miniport currently has timings for (the paths of the last
     * successful SetTimingsFromVidPn/CommitVidPn).  A later commit reports
     * each as modified or removed, and new ones as added.  Written by the
     * commit under the KMD transaction.
     */
    D3DDDI_VIDEO_PRESENT_TARGET_ID CommittedTargetIds[DXGKP_MAX_COMMITTED_TARGETS];
    ULONG                       CommittedTargetCount;
    BOOLEAN                     CommittedLinkFailed[DXGKP_MAX_COMMITTED_TARGETS];

    /* Multisampling methods the miniport assigned to each source of the
     * committed VidPN (pfnAssignMultisamplingMethodSet), for
     * D3DKMTGetMultisampleMethodList.  Guarded by CommittedMultisampleLock. */
    KSPIN_LOCK                  CommittedMultisampleLock;
    D3DDDI_MULTISAMPLINGMETHOD  CommittedMultisamplingMethods[DXGKP_COMMITTED_MSAA_SOURCES]
                                                             [DXGKP_COMMITTED_MSAA_METHODS];
    ULONG                       CommittedMultisamplingMethodCount[DXGKP_COMMITTED_MSAA_SOURCES];

    volatile LONG               MpoPostPresentPending;      /* sources, for the DPC */
    volatile LONG               MpoPostPresentLayers[32];
    volatile LONG               MpoPostPresentTarget[32];
    volatile LONG               MpoPostPresentAdapterMask[32];
    DECLSPEC_ALIGN(8) volatile LONG64 MpoPostPresentId[32][DXGKP_MPO_MAX_LAYERS];
    /*
     * Swizzling ranges (DXGK_DRIVERCAPS.NumberOfSwizzlingRanges): CPU
     * apertures through which the miniport shows a swizzled allocation
     * linear.  SwizzlingRangeOwner[i] is the allocation holding range i.
     * SwizzlingRangeLock serializes DxgkDdiAcquire/ReleaseSwizzlingRange and
     * the table.
     */
    ULONG                       SwizzlingRangeCount;
    struct _DXGKVMM_ALLOCATION *SwizzlingRangeOwner[DXGKP_MAX_SWIZZLING_RANGES];
    KMUTEX                      SwizzlingRangeLock;

    /* Sources whose overlay configuration the miniport withdrew
     * (DxgkCbMultiPlaneOverlayDisabled).  Overlay presents there are
     * refused until the compositor has flipped a composed frame. */
    volatile LONG               MpoDisabledSources;

    /*
     * Tracks DMA buffers that remain owned by the miniport until it signals
     * DXGK_INTERRUPT_DMA_COMPLETED for their submission fence.
     */
    KSPIN_LOCK                  SubmitDmaLock;
    SINGLE_LIST_ENTRY           WithdrawnDma;
    ULONG                       NodeWithdrawnThrough[DXGK_MAX_TRACKED_NODES];
    LIST_ENTRY                  SubmitDmaListHead;
    LIST_ENTRY                  SubmitDmaRetireListHead;
    LIST_ENTRY                  DmaBufferDestroyListHead;
    FAST_MUTEX                  RetiredBackingLock;
    LIST_ENTRY                  RetiredBackingListHead;
    SIZE_T                      RetiredBackingBytes;
    SINGLE_LIST_ENTRY           RetiredPageTables;
    KSPIN_LOCK                  DmaBufferCacheLock;
    LIST_ENTRY                  DmaBufferCacheListHead;
    ULONG                       DmaBufferCacheCount;
    ULONG                       DmaBufferCacheBytes;
    volatile LONG               DmaBufferCacheStopping;
    WORK_QUEUE_ITEM             SubmitDmaRetireWorkItem;
    volatile LONG               SubmitDmaRetireWorkQueued;
    volatile LONG               SubmitDmaRetireActiveWorkers;
    KEVENT                      SubmitDmaRetireDrainedEvent;
    volatile LONG               SubmitDmaStopping;
    volatile LONG               SubmitDmaActiveReservations;
    KEVENT                      SubmitDmaReservationsDrainedEvent;
    volatile LONG               NextSubmissionFenceId;
    KMUTEX                      SubmissionOrderMutex;
    volatile LONG               RetryAfterSubmission;
    volatile ULONG              LastCompletedSubmissionFenceId;
    volatile ULONG              NodeLastSubmittedFenceId[DXGK_MAX_TRACKED_NODES];
    volatile ULONG              NodeLastCompletedFenceId[DXGK_MAX_TRACKED_NODES];
    /* Memory-lifetime boundary: successful completion or confirmed abort.
     * Never use this to signal a client fence or report successful execution. */
    volatile ULONG              NodeLastTerminalFenceId[DXGK_MAX_TRACKED_NODES];
    volatile ULONG              NodeResetSubmittedFenceId[DXGK_MAX_TRACKED_NODES];
    volatile LONG64             NextRedirectionFenceId;
    volatile LONG64             SubmittedFenceIdentities[DXGK_SUBMITTED_FENCE_IDENTITY_CAPACITY];

    /*
     * Per-VidPnSource present queues.
     *
     * PresentQueues is a pool-allocated array of DXGKRNL_PRESENT_QUEUE
     * structures (one per VidPn source).  Typed PVOID to avoid pulling
     * present.h into this header; cast to PDXGKRNL_PRESENT_QUEUE by
     * present.c callers.  NULL until DxgkPresentInit.
     * PresentQueueCount stores the number of entries in the array.
     */
    PVOID                       PresentQueues;      /* PDXGKRNL_PRESENT_QUEUE */
    ULONG                       PresentQueueCount;
    KMUTEX                      CddPresentMutex;
    D3DKMT_HANDLE               CddDeviceHandle;
    D3DKMT_HANDLE               CddContextHandle;
    D3DKMT_HANDLE               CddShadowBindingHandle;
    D3DKMT_HANDLE               CddPrimaryBindingHandle;
    ULONG64                     CddBindingGeneration;
    struct _DXGKRNL_CDD_CAPTURE *CddCapture;
    BOOLEAN CddCaptureUnsupported;
    BOOLEAN                     GdiHardwareAcceleration;
    BOOLEAN                     SupportSoftwareDeviceBitmaps;
    /* Set by an adapter reset and by a miniport Present that rejects the
     * persistent CDD bindings: the KMD's device-specific opens are gone and
     * the next Present must recreate them. */
    volatile LONG               CddBindingsStale;
    NTSTATUS                    PresentQueueInitializationStatus;
    volatile LONG               PresentQueueStopping;
    volatile LONG               VBlankResetActive;
    volatile LONG               PresentQueueActiveCalls;
    volatile LONG64             VBlankResetGeneration;
    KEVENT                      PresentQueueCallsDrainedEvent;
    KEVENT                      PresentStopEvent;

    /*
     * Video Scheduler (VidSch) context for this adapter.
     * Typed PVOID to avoid pulling vidsch.h into this header; cast to
     * PVIDSCH_CONTEXT by vidsch.c callers.  NULL for DOD adapters or
     * until VidSchInitialize is called.
     */
    PVOID                       VidSchContext;       /* PVIDSCH_CONTEXT */
    volatile LONG               VidSchStopping;
    volatile LONG               VidSchActiveCalls;

    /* Native VidSch creates a general system device followed by a paging
     * system device and its context.  BuildPagingBuffer receives the
     * miniport context handle in hSystemContext, and MultiEngineAware paging
     * DMA is submitted through that same context.  These objects are outside
     * DeviceListHead: they span every client process and are destroyed only
     * after client paging work has drained. */
    HANDLE                      SchedulingSystemDevice;
    PDXGKRNL_DEVICE             PagingSystemDevice;
    PDXGKRNL_CONTEXT            PagingSystemContext;

    FAST_MUTEX                  PageTablePoolLock;
    struct _DXGKP_GPUVA_TABLE_POOL * volatile PageTablePools;
    ULONG                       PageTablePoolSegmentId;
    BOOLEAN                     PagingProcessInitializing;
    volatile LONG               PagingVirtualReady;
    volatile LONG               PagingApertureReady;
    volatile LONG               PagingAperturePoolCount;
    KSPIN_LOCK                  PagingBufferPoolLock;
    LIST_ENTRY                  PagingBufferPoolList;
    KEVENT                      PagingBufferPoolEvent;
    /* Set by the completion DPC after it retires a node fence; waiters clear it before checking. */
    KEVENT                      FenceProgressEvent;
    /* Newest page-table packet that was queued without a wait. */
    volatile LONG               QueuedPageTableFenceId;

    /*
     * GUID_DISPLAY_DEVICE_ARRIVAL device interface.
     * Registered in DxgkpAddDevice, enabled in DxgkAdapterStart,
     * disabled and freed in DxgkAdapterRemove.
     */
    UNICODE_STRING              DeviceInterfaceName;
    BOOLEAN                     DeviceInterfaceEnabled;
    UNICODE_STRING              DisplayAdapterInterfaceName;
    BOOLEAN                     DisplayAdapterInterfaceEnabled;
    WCHAR                       DisplayDeviceName[24];
    struct _DXGKP_DISPLAY_BRIDGE *DisplayBridge;

    /* ACPI and power-state event subscriptions (acpievent.c). */
    DXGKP_ACPI_EVENTS           AcpiEvents;
    BOOLEAN                     SleepDisableHeld;

    /*
     * Linkage in the per-miniport AdapterListHead AND in the global
     * DxgkAdapterGlobalListHead.
     */
    LIST_ENTRY                  MiniportAdapterListEntry;
    LIST_ENTRY                  GlobalAdapterListEntry;
};

C_ASSERT((FIELD_OFFSET(DXGKRNL_ADAPTER, SubmittedFenceIdentities) & (sizeof(LONG64) - 1)) == 0);
C_ASSERT((FIELD_OFFSET(DXGKRNL_ADAPTER, VBlankResetGeneration) & (sizeof(LONG64) - 1)) == 0);
C_ASSERT((FIELD_OFFSET(DXGKRNL_ADAPTER, VsyncSamples) & (sizeof(LONG64) - 1)) == 0);
C_ASSERT((sizeof(DXGKP_VSYNC_SAMPLE) & (sizeof(LONG64) - 1)) == 0);
C_ASSERT((FIELD_OFFSET(DXGKRNL_ADAPTER, VsyncScanoutSequence) & (sizeof(LONG64) - 1)) == 0);
C_ASSERT((FIELD_OFFSET(DXGKRNL_ADAPTER, VsyncTargetSourceMap) & (sizeof(LONG64) - 1)) == 0);
C_ASSERT((DXGK_SUBMITTED_FENCE_IDENTITY_CAPACITY & (DXGK_SUBMITTED_FENCE_IDENTITY_CAPACITY - 1)) == 0);

/* Convenience macro: cast a PDEVICE_OBJECT to its DXGKRNL_ADAPTER extension. */
#define DXGKRNL_ADAPTER_FROM_DEVOBJ(DevObj) \
    ((PDXGKRNL_ADAPTER)((DevObj)->DeviceExtension))

/* A destroyed allocation goes through these before its memory is given back. */
typedef enum _DXGKVMM_RETIREMENT_STATE
{
    DxgkVmmRetirementNone = 0,
    DxgkVmmRetirementHeld,     /* behind work that was queued before the request */
    DxgkVmmRetirementDeferred, /* the work has ended, but the adapter admits no destroy worker */
    DxgkVmmRetirementCounted,  /* admitted: draining the workers waits for it */
    DxgkVmmRetirementStates
} DXGKVMM_RETIREMENT_STATE;

/* ========================================================================
 * DXGKRNL_DEVICE — Per-D3D logical device
 *
 * Created via D3DKMT_CREATEDEVICE, destroyed by D3DKMT_DESTROYDEVICE.
 * Multiple devices can exist simultaneously per adapter.
 * Allocated from NonPagedPool with TAG_DXGK_DEVICE.
 * ====================================================================== */
#define DXGKP_PRESENT_STATS_SOURCES 16

typedef struct _DXGKRNL_FENCE_WAIT
{
    DXGK_SYNC_WAIT_CORE_REQUEST CoreRequest;
    DXGK_SYNC_WAIT_CORE_TARGET Target;
    struct _DXGKRNL_DEVICE *Device;
    PVOID Object;
} DXGKRNL_FENCE_WAIT, *PDXGKRNL_FENCE_WAIT;

#define DXGK_GPUVA_UPDATE_QUEUE_LIMIT 128

typedef struct _DXGKRNL_GPUVA_UPDATE_QUEUE
{
    FAST_MUTEX Lock;
    LIST_ENTRY Pending;
    ULONG QueuedOperations;
    BOOLEAN Applying;
    KEVENT Room;
} DXGKRNL_GPUVA_UPDATE_QUEUE, *PDXGKRNL_GPUVA_UPDATE_QUEUE;

/* Linked on DXGKRNL_PROCESS->GpuVaPendingUpdateList, all fields protected by GpuVaLock while it is. */
typedef struct _DXGKRNL_GPUVA_PENDING_UPDATE
{
    LIST_ENTRY Link;
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations;
    UINT NumOperations;
} DXGKRNL_GPUVA_PENDING_UPDATE, *PDXGKRNL_GPUVA_PENDING_UPDATE;

struct _DXGKRNL_DEVICE
{
    /* Back-pointer to the owning adapter. */
    PDXGKRNL_ADAPTER            Adapter;

    volatile LONG               PresentStatsCount[DXGKP_PRESENT_STATS_SOURCES];
    volatile LONG64             PresentStatsRefresh[DXGKP_PRESENT_STATS_SOURCES];
    volatile LONG64             PresentStatsQpc[DXGKP_PRESENT_STATS_SOURCES];

    /* Owner-scoped typed generation handle returned to user mode. */
    D3DKMT_HANDLE               Handle;

    /* Creation flags (D3DKMT_CREATEDEVICEFLAGS). */
    D3DKMT_CREATEDEVICEFLAGS    Flags;

    /* Direct tracked-submission count.  Quota-gated work is charged while
     * PREPARED; other work is charged at commit and all work releases at its
     * terminal transition. */
    volatile LONG               InFlightSubmissions;

    /* Persistent KMT execution result. TDR marks existing devices RESET; new
     * devices start ACTIVE and stopped adapters are reported as STOPPED. */
    volatile LONG               ExecutionState;

    /* Creating process (identity only, for per-process budget
     * aggregation across this process's devices). */
    PEPROCESS                   OwnerProcess;

    /* OwnerProcess's GPU scheduling priority class, cached for packet
     * admission and refreshed when any process changes its class. */
    volatile LONG               PriorityClass;
    volatile LONG               PriorityClassGeneration;

    /* Shared per-process/per-adapter WDDM 2.0 GPU state. */
    PDXGKRNL_PROCESS            ProcessRecord;

    /* Destroying closes admission; TeardownClaimed elects one final owner. */
    volatile LONG               ReferenceCount;
    volatile LONG               Destroying;
    volatile LONG               TeardownClaimed;
    volatile LONG               TeardownReferencesDrained;
    volatile LONG               MiniportDestroyPending;
    volatile LONG               TeardownOsCleanupComplete;
    KEVENT                      ReferencesDrainedEvent;

    /* Native WaitForIdle is a per-device snapshot, not an adapter-wide
     * timeout. Records stay sequence-ordered from accepted admission through
     * their final completion or cancellation boundary. */
    DXGK_DEVICE_WORK_LEDGER     WorkLedger;

    /* WDDM 2.x FromCpu waits share one nonpaged, DPC-safe completion boundary. */
    DXGK_SYNC_WAIT_CORE_REGISTRY SyncWaitRegistry;

    DXGKRNL_GPUVA_UPDATE_QUEUE  GpuVaUpdateQueue;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    /* Last valid WDDM 2.0 page-fault report for D3DKMTGetDeviceState. */
    KSPIN_LOCK                  PageFaultLock;
    volatile LONG               PageFaultValid;
    D3DKMT_DEVICEPAGEFAULT_STATE PageFaultState;
#endif

    /* SetQueuedLimit and every queued-present admission/release use this one
     * lock-backed state so limit changes cannot race a reservation. */
    DXGK_DEVICE_PRESENT_LIMIT    PresentLimit;

    /*
     * Vista-era contextless presents use the obsolete pInfo output from
     * DxgkDdiCreateDevice.  Copy it during device creation; never retain the
     * miniport-owned pointer beyond that callback.
     */
    DXGK_DEVICEINFO              LegacyDeviceInfo;
    BOOLEAN                      LegacyDeviceInfoValid;
    BOOLEAN                      GdiDevice;

    /*
     * Miniport-side device handle returned from DxgkDdiCreateDevice.
     * Passed back as hDevice in per-device DDI calls.
     */
    HANDLE                      hMiniportDevice;

    /*
     * Linkage in Adapter->DeviceListHead.
     * Protected by Adapter->AdapterMutex.
     */
    LIST_ENTRY                  DeviceListEntry;

    /*
     * Linkage in ProcessRecord->DeviceListHead.  This is separate from the
     * adapter linkage because adapter teardown temporarily repurposes its list
     * entry while process-wide paging work still needs stable membership.
     * Protected by ProcessRecord->ProcessMutex.
     */
    DXGK_PROCESS_DEVICE_LINK    ProcessDeviceLink;

    /*
     * List of DXGKRNL_CONTEXT objects created against this device.
     * Protected by DeviceMutex.
     */
    LIST_ENTRY                  ContextListHead;

    /* Wakes ordered waits for publishers above APC_LEVEL, which cannot take DeviceMutex. */
    volatile LONG               StreamWakeQueued;
    WORK_QUEUE_ITEM             StreamWakeWorkItem;

    /* Queued once, by the transition from active into an error state. */
    WORK_QUEUE_ITEM             FailureWorkItem;

    /*
     * List of D3DKMT_SYNCHRONIZATIONOBJECT handles created against this
     * device.  Protected by DeviceMutex.
     */
    LIST_ENTRY                  SyncObjListHead;

    /* Live hardware overlays. Protected by DeviceMutex. */
    LIST_ENTRY                  OverlayListHead;

    FAST_MUTEX                  DeviceMutex;

    /* Open of the window surface this device last Blt-presented to by window; protected by WindowBltMutex. */
    KMUTEX                      WindowBltMutex;
    ULONG                       WindowBltShare;
    D3DKMT_HANDLE               WindowBltResource;
    D3DKMT_HANDLE               WindowBltAllocation;

    /* Device on the paired BasicRender that owns what this display-only device opened there. */
    volatile LONG               RenderPartner;

    /* Destroy batches of this device in each retirement state, under the lock of the destroy batches.
     * The event is set on every change; the device stays until no batch is admitted. */
    ULONG                       RetirementCounts[DxgkVmmRetirementStates];
    KEVENT                      RetirementEvent;
    /* Destroyed, but its memory stands behind queued work: the last destroy batch finishes it. Protected by AdapterMutex. */
    BOOLEAN                     LeftToDestroyBatches;
    WORK_QUEUE_ITEM             FinishWorkItem;
};

/* A published overlay owns its device and displayed-allocation references. */
struct _DXGKRNL_OVERLAY
{
    PDXGKRNL_DEVICE             Device;
    PEPROCESS                   OwnerProcess;
    D3DKMT_HANDLE               Handle;
    HANDLE                      hMiniportOverlay;
    PDXGKVMM_ALLOCATION         Allocation;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    KMUTEX                      OperationMutex;
    volatile LONG               ReferenceCount;
    volatile LONG               Destroying;
    volatile LONG               TeardownClaimed;
    volatile LONG               MiniportDestroyPending;
    KEVENT                      ReferencesDrainedEvent;
    LIST_ENTRY                  DeviceOverlayListEntry;
};

/* ========================================================================
 * DXGKRNL_CONTEXT — Per-D3D execution context (GPU command stream)
 *
 * Created via D3DKMT_CREATECONTEXT, destroyed by D3DKMT_DESTROYCONTEXT.
 * Allocated from NonPagedPool with TAG_DXGK_CONTEXT.
 * ====================================================================== */
struct _DXGKRNL_CONTEXT
{
    /* Back-pointer to the owning device. */
    PDXGKRNL_DEVICE             Device;

    /* Owner-scoped typed generation handle returned to user mode. */
    D3DKMT_HANDLE               Handle;

    /*
     * GPU engine routing supplied by the caller at creation time.
     *   NodeOrdinal    — zero-based GPU node index.
     *   EngineAffinity — bitmask of engines within that node.
     */
    UINT                        NodeOrdinal;
    UINT                        EngineAffinity;
    volatile LONG               SchedulingPriority;
    volatile LONG               AbsoluteSchedulingPriority;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 1300)
    volatile LONG               InProcessSchedulingPriority;
#endif

    /* TRUE when created through D3DKMTCreateContextVirtual. */
    BOOLEAN                     VirtualAddressing;

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    /* Serialized by the context stream worker. A reset invalidates the
     * miniport association even when VidMm retains the same root address. */
    BOOLEAN                     RootPageTablePublished;
    BOOLEAN                     GpuMmuNodeKnown;
    /* Fault attribution: the last submission on this context whose batch
     * head carried STATE_BASE_ADDRESS with modify-enable for each base
     * (diag sequence and value; 0 = never seen).  A fault at a small
     * address with an inherited base is explained by which submission,
     * and whether it was this context, last established that base. */
    struct
    {
        LONG64                  Sequence;
        ULONGLONG               Address;
    }                           LastBase[5]; /* general, surface, dynamic, indirect, instruction */
    LONG64                      SubmissionCount;   /* virtual submissions on this context */
    LONG64                      BaseCommandCount;  /* STATE_BASE_ADDRESS seen in their scanned prefix */
    BOOLEAN                     GpuMmuNode;
    D3DGPU_PHYSICAL_ADDRESS      PublishedRootPageTableAddress;
    UINT                        PublishedRootPageTableEntries;
    ULONG                       PublishedRootPageTableEpoch;
#endif


    /* Original UMD flags; these are not bit-compatible with KMD context flags. */
    D3DDDI_CREATECONTEXTFLAGS   UserModeCreateFlags;

    /* One dxgmms2 ordered stream exists for every public context. The lock,
     * operation list, scheduler-ready entry, and drain state form the
     * nonpaged client serialization boundary. */
    DXGMMS2_CONTEXT_STREAM_HANDLE Mms2ContextStream;
    KMUTEX                      StreamAdmissionMutex;
    /* Admission runs without the mutex above; teardown uses this to observe
     * that no admission is still in flight before it cancels the stream. */
    EX_RUNDOWN_REF              StreamAdmissionRundown;
    KSPIN_LOCK                  StreamLock;
    LIST_ENTRY                  StreamOperationList;
    LIST_ENTRY                  StreamReadyEntry;
    ULONGLONG                   TraceReadyStart;
    LONG                        TraceReadyEpoch;
    volatile LONG               StreamWorkerQueued;
    LIST_ENTRY                  PageTableIdleEntry;
    volatile LONG               StreamWaitOperationCount;
    volatile LONG               StreamFixedFenceCount;
    volatile LONG               StreamStopping;
    KEVENT                      StreamDrainedEvent;
    KEVENT                      StreamRoomEvent;

    /*
     * The list owns one reference. Virtual scheduler packets acquire an
     * additional reference until the hardware fence retires. Destruction
     * first removes the context from the handle namespace, then waits for
     * those packet references to drain before calling the miniport. The
     * retained device reference also drains a competing parent teardown.
     */
    volatile LONG               ReferenceCount;
    volatile LONG               Destroying;
    volatile LONG               TeardownClaimed;
    volatile LONG               TeardownReferencesDrained;
    volatile LONG               MiniportDestroyPending;
    KEVENT                      ReferencesDrainedEvent;

    /*
     * Miniport-side context handle returned from DxgkDdiCreateContext.
     */
    HANDLE                      hMiniportContext;

    /* DMA geometry and capabilities returned by DxgkDdiCreateContext. */
    DXGK_CONTEXTINFO            ContextInfo;

    /*
     * Render ring.  dxgkrnl owns the command buffer, allocation list, and
     * patch-location list that D3DKMTRender consumes, maps them into the
     * creating process once, and republishes the same mapping after every
     * submission: DxgkDdiRender has already translated the contents into the
     * kernel DMA buffer by then, so the ring is free for the next frame.
     */
    KMUTEX                      RenderLock;
    PVOID                       RenderRingKernel;
    PVOID                       RenderRingUser;
    PMDL                        RenderRingMdl;
    SIZE_T                      RenderRingBytes;
    PEPROCESS                   RenderRingProcess;
    ULONG                       RenderCommandBufferSize;
    ULONG                       RenderAllocationListSize;
    ULONG                       RenderPatchLocationListSize;
    ULONG                       RenderAllocationListOffset;
    ULONG                       RenderPatchLocationListOffset;

    /*
     * Linkage in Device->ContextListHead.
     * Protected by Device->DeviceMutex.
     */
    LIST_ENTRY                  ContextListEntry;
};

/* ========================================================================
 * DXGKRNL_ALLOCATION — GPU memory allocation descriptor
 *
 * One instance per VIDMM allocation, from creation through eviction and
 * eventual destruction.
 * Allocated from NonPagedPool with TAG_DXGK_ALLOC.
 * ====================================================================== */
struct _DXGKRNL_ALLOCATION
{
    /* Allocation size in bytes as reported by the miniport. */
    SIZE_T                      Size;

    /* Required base alignment in bytes (must be a power of two). */
    ULONG                       Alignment;

    /* Miniport-supplied allocation attribute flags. */
    DXGK_ALLOCATIONINFOFLAGS    Flags;

    /*
     * Physical base address when the allocation is committed to a segment.
     * QuadPart == 0 when the allocation is not currently resident.
     */
    PHYSICAL_ADDRESS            PhysicalAddress;

    /*
     * Segment identifier (1-based index into Adapter->SegmentDescriptors).
     * 0 means the allocation is not currently resident.
     */
    UINT                        SegmentId;

    /*
     * Miniport-side allocation handle returned from DxgkDdiCreateAllocation.
     * Passed back in per-allocation DDI calls.
     */
    HANDLE                      hMiniportAllocation;

    /*
     * Linkage in DXGKRNL_PROCESS->AllocationListHead.
     * Protected by DXGKRNL_PROCESS->ProcessMutex.
     */
    LIST_ENTRY                  AllocationListEntry;
};

/* ========================================================================
 * DXGKRNL_GPUVA_RANGE — Tracks one GPU VA region in a process address space
 *
 * Each range represents a contiguous region of GPU virtual address space
 * that is either reserved (no backing allocation) or mapped to an
 * allocation.  Ranges are linked in ascending GpuVirtualAddress order.
 * ====================================================================== */
typedef enum _DXGKRNL_GPUVA_STATE
{
    GpuVaStateFree      = 0,    /* Not allocated (should not be in list) */
    GpuVaStateReserved  = 1,    /* Reserved, no backing allocation       */
    GpuVaStateMapped    = 2,    /* Mapped to an allocation               */
} DXGKRNL_GPUVA_STATE;

typedef struct _DXGKRNL_GPUVA_BINDING
{
    volatile LONG               ReferenceCount;
    D3DKMT_HANDLE               Handle;
    PDXGKVMM_ALLOCATION         LogicalAllocation;
    PDXGKVMM_ALLOCATION         BackingAllocation;
} DXGKRNL_GPUVA_BINDING, *PDXGKRNL_GPUVA_BINDING;

/* Tree n holds the gaps with 4096 << n bytes, but not twice as many, from their first reservation boundary on. */
#define DXGKRNL_GPUVA_GAP_CLASSES   52

typedef struct _DXGKRNL_GPUVA_GAP
{
    RTL_BALANCED_NODE           TreeNode;
    D3DGPU_VIRTUAL_ADDRESS      Start;
    D3DGPU_VIRTUAL_ADDRESS      End;
    ULONG                       Class;
    BOOLEAN                     Linked;
} DXGKRNL_GPUVA_GAP, *PDXGKRNL_GPUVA_GAP;

typedef struct _DXGKRNL_GPUVA_RANGE
{
    /* GPU virtual address of the start of this range. */
    D3DGPU_VIRTUAL_ADDRESS      GpuVirtualAddress;

    /* Size of this range in bytes. */
    ULONGLONG                   SizeInBytes;

    /* State: reserved or mapped. */
    DXGKRNL_GPUVA_STATE         State;

    /*
     * When State == GpuVaStateMapped: handle of the backing allocation.
     * When State == GpuVaStateReserved: NULL.
     */
    HANDLE                      hAllocation;

    /* Stable logical identity and physical backing ownership while mapped. */
    PDXGKRNL_GPUVA_BINDING      Binding;

    /* Byte offset within the allocation where this mapping starts. */
    ULONGLONG                   AllocationOffset;

    /* Logical WDDM 2.x mapping protection retained for update/copy operations. */
    D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection;
    UINT64                      DriverProtection;

    /* Original reservation identity, preserved across logical range splits. */
    D3DGPU_VIRTUAL_ADDRESS      ReservationBase;
    ULONGLONG                   ReservationSize;
    UINT64                      ReservationDriverProtection;

    /*
     * DxgkCbReserveGpuVirtualAddressRange creates process-lifetime ranges
     * owned by the miniport.  User-mode may map within such a reservation
     * only when the miniport explicitly opted in during CreateProcess, and
     * may never free the reservation itself.
     */
    BOOLEAN                     DriverReserved;
    BOOLEAN                     AllowUserModeMapping;
    BOOLEAN                     MapAllocated;
    PVOID                       OrphanOwner;
    ULONGLONG                   OrphanTime;

    /*
     * Linkage in DXGKRNL_PROCESS->GpuVaRangeList (ascending VA order).
     * Protected by DXGKRNL_PROCESS->GpuVaLock.
     */
    LIST_ENTRY                  RangeListEntry;

    /* Linkage in DXGKRNL_PROCESS->GpuVaRangeTree while on that list. */
    RTL_BALANCED_NODE           RangeTreeNode;

    DXGKRNL_GPUVA_GAP           Gap;

} DXGKRNL_GPUVA_RANGE, *PDXGKRNL_GPUVA_RANGE;

/* Pool tag for GPU VA range objects. */
#define TAG_DXGK_GPUVA     'GVxD'   /* DXVG - GPU VA range */

/*
 * One submitted-but-unretired command start anchored at a GPU virtual
 * address.  A pinned span cannot be unmapped or freed: the miniport is
 * still executing out of it.
 *
 * The pin deliberately does NOT live on DXGKRNL_GPUVA_RANGE.  Every mapping
 * transaction rebuilds the ranges it touches from clones (GpuVaCloneSpan /
 * GpuVaReplaceSpan), so a count stored on a range object is silently reset
 * by the next map next to it, which both loses the protection and makes the
 * matching unpin underflow.  Pins are a property of the submission, so they
 * are tracked separately and survive any reshaping of the range list.
 *
 * Linked on DXGKRNL_PROCESS->GpuVaPinList, protected by GpuVaLock.
 */
typedef struct _DXGKRNL_GPUVA_PIN
{
    LIST_ENTRY                  PinListEntry;
    D3DGPU_VIRTUAL_ADDRESS      GpuVirtualAddress;
    ULONGLONG                   SizeInBytes;
    ULONG                       Count;
} DXGKRNL_GPUVA_PIN, *PDXGKRNL_GPUVA_PIN;

/* Pool tag for GPU VA submission pins. */
#define TAG_DXGK_GPUVA_PIN 'NVxD'   /* DXVN - GPU VA submission pin */

/*
 * Software GPU page table (GpuMmu, DXGK_PAGETABLEUPDATE_CPU_VIRTUAL mode).
 * KernelVa is the miniport-declared native page-table allocation. Entries is
 * the separate portable DXGK_PTE descriptor array passed to
 * DxgkDdiBuildPagingBuffer; the miniport translates those descriptors into its
 * native entries. Non-leaf tables also keep kernel-side child pointers so the
 * CPU walk never reverse-maps physical addresses.
 * All tables of a process live on DXGKRNL_PROCESS->GpuVaPageTableList,
 * protected by GpuVaLock.
 */
#define DXGKP_GPU_PAGE_64K          0x10000UL
#define DXGKP_GPU_PAGES_PER_64K     (DXGKP_GPU_PAGE_64K / PAGE_SIZE)
#define DXGKP_GPU_PAGES_PER_LEAF    512
#define DXGKP_GPU_64K_PER_LEAF      (DXGKP_GPU_PAGES_PER_LEAF / DXGKP_GPU_PAGES_PER_64K)
#define DXGKP_GPU_LARGE_PAGE        (DXGKP_GPU_PAGES_PER_LEAF * PAGE_SIZE)

typedef struct _DXGKVMM_HOST_APERTURE_RUN
{
    ULONG                       FirstPage;
    ULONG                       PageCount;
    PVOID                       Va;
} DXGKVMM_HOST_APERTURE_RUN, *PDXGKVMM_HOST_APERTURE_RUN;

typedef struct _DXGKRNL_GPUVA_PAGE_TABLE
{
    LIST_ENTRY                  PageTableListEntry;
    SINGLE_LIST_ENTRY           RetiredListEntry;
    ULONG                       UnfinishedPagingFenceId;

    LIST_ENTRY                  ChangedListEntry;
    BOOLEAN                     Changed;

    /* Position in GpuVaPageTableList, which only grows before teardown. */
    ULONG                       Index;

    /* 0 = leaf (maps 4KB pages), PageTableLevelCount-1 = root. */
    ULONG                       Level;

    /* First GPU VA covered by this table. */
    ULONGLONG                   CoverageBase;

    /* Native page-table storage and its first physical address. Bytes is the
     * miniport-declared allocation size for this level. */
    PVOID                       KernelVa;
    ULONG                       Bytes;
    ULONG                       EntryCount;
    MEMORY_CACHING_TYPE         CacheType;
    PHYSICAL_ADDRESS            Physical;

    /* GPU-visible placement. Segment zero uses a system physical address;
     * a declared segment is addressed by SegmentOffset. */
    ULONG                       SegmentId;
    ULONGLONG                   SegmentOffset;
    PMDL                        SegmentMdl;
    HANDLE                      MiniportDeviceHandle;

    PVOID                       ShadowVa;
    DXGKVMM_HOST_APERTURE_RUN   HostApertureRun;

    /* Portable update descriptors; not overlaid on native table storage. */
    DXGK_PTE                    *Entries;

    /*
     * Placing the table is a paging submission and therefore PASSIVE_LEVEL
     * work, while tables are allocated under GpuVaLock; PlacementPending
     * carries a table from allocation to the next flush, which places it
     * before anything is published to the miniport.
     */
    BOOLEAN                     PlacementPending;

    /* Parent table entry that points at this one, so a placement completed
     * after the link was made can correct the address. */
    struct _DXGKRNL_GPUVA_PAGE_TABLE *Parent;
    ULONG                       ParentIndex;

    /* The first KMD update must initialize the complete implicit table. */
    BOOLEAN                     InitialUpdatePending;

    /* Entries changed since the last flush; empty when the end index is 0. */
    ULONG                       DirtyStartIndex;
    ULONG                       DirtyEndIndex;

    BOOLEAN                     Pages64K;
    ULONG                       Chunk64K[DXGKP_GPU_PAGES_PER_LEAF / 32];
    ULONG                       ChunkLarge[DXGKP_GPU_PAGES_PER_LEAF / 32];

    /* With dual page tables a leaf has a second table for its 64 KB pages. Slots64K are the pages the GPU reads from there. */
    struct _DXGKRNL_GPUVA_PAGE_TABLE *Table64K;
    ULONG                       Slots64K;
    BOOLEAN                     Is64KTable;
    BOOLEAN                     Uses4K;
    BOOLEAN                     LargePage;

    /* The 64 KB half of a level-1 table with dual page tables, else NULL. */
    DXGK_PTE                    *Entries64KB;

    D3DGPU_VIRTUAL_ADDRESS      PagingVa;
    BOOLEAN                     FromPool;

    /* Child table pointers (non-leaf only, EntryCount entries), else NULL. */
    struct _DXGKRNL_GPUVA_PAGE_TABLE **Children;

} DXGKRNL_GPUVA_PAGE_TABLE, *PDXGKRNL_GPUVA_PAGE_TABLE;

/* Pool tag for GPU page table objects. */
#define TAG_DXGK_GPUVA_PT  'PVxD'   /* DXVP - GPU VA page table */

/* ========================================================================
 * DXGKRNL_PROCESS — Per-process GPU state
 *
 * One instance per user-mode process that has opened a GPU adapter handle.
 * Created on first D3DKMT call from the process; cleaned up when the
 * process exits or closes all GPU handles.
 * Allocated from NonPagedPool with TAG_DXGK_PROCESS.
 *
 * The WDDM 2.0 build keeps per-process GPU virtual-address state here.
 * ====================================================================== */
struct _DXGKRNL_PROCESS
{
    /* Referenced owning process object and immutable adapter identity. */
    PEPROCESS                   Process;
    PDXGKRNL_ADAPTER            Adapter;
    /* The adapter's paging process: same EPROCESS as the System record, own GPU VA space. */
    BOOLEAN                     PagingProcess;
    /* 4 KB, 64 KB and large pages are mixed as each allocation allows. */
    BOOLEAN                     DualPageTables;

    /*
     * Shared adapter-handle/device ownership and serialized KMD process DDI
     * state. LifetimeEvent wakes every opener after CreateProcess or
     * DestroyProcess has completed.
     */
    DXGK_PROCESS_LIFETIME_CORE  Lifetime;
    KEVENT                      LifetimeEvent;

    /* Linkage in the global (process, adapter) identity table. */
    LIST_ENTRY                  GlobalProcessListEntry;

    /* Direct aggregate for tracked submissions across every device owned by
     * this process on this adapter, including detached devices still retained
     * by queued or committed tracker entries. */
    volatile LONG               InFlightSubmissions;

    /* Kernel memory of the work, waits and signals queued on the contexts of this process. */
    volatile LONG64             QueuedOrderBytes;

    /* D3DKMTSetStablePowerState requests of this process, under the adapter StablePowerMutex. */
    LONG                        StablePowerReferences;

    /*
     * This process's share of each node's execution clock.  Indexed by node
     * ordinal, which the adapter has already bounded to the array size, so
     * the accounting path at DISPATCH_LEVEL needs neither an allocation nor
     * a lifetime of its own.
     */
    DXGKRNL_NODE_STATISTICS     NodeStatistics[DXGK_MAX_TRACKED_NODES];

    /*
     * This process's presents per VidPN source: what it handed to the
     * scheduler and what came back.  The difference is what is still queued,
     * which is the only way to report a queue depth per process without
     * walking the queue under its lock from a query path.
     */
    volatile LONG               PresentsSubmitted[DXGK_MAX_TRACKED_VIDPN_SOURCES];
    volatile LONG               PresentsRetired[DXGK_MAX_TRACKED_VIDPN_SOURCES];

    /*
     * Kernel handle to the owning process, opened with
     * ObOpenObjectByPointer and kept open for the structure's lifetime.
     */
    HANDLE                      ProcessHandle;

    /*
     * List of DXGKRNL_DEVICE objects created by this process.
     * Protected by ProcessMutex.
     */
    LIST_ENTRY                  DeviceListHead;

    /* Process-adapter statistics begin with the first successfully published
     * device and remain available while this process record is retained.
     * Protected by ProcessMutex; device teardown does not clear it. */
    BOOLEAN                     HasCreatedDevice;

    /*
     * List of DXGKRNL_ALLOCATION objects directly owned by this process.
     * Protected by ProcessMutex.
     */
    LIST_ENTRY                  AllocationListHead;

    FAST_MUTEX                  ProcessMutex;

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
    /* ---- WDDM 2.0: Per-process GPU VA space management --------------- */

    /*
     * Miniport-side process handle returned by DxgkDdiCreateProcess.
     * Passed back to DxgkDdiDestroyProcess on cleanup.
     */
    HANDLE                      hMiniportProcess;
    BOOLEAN                     MiniportProcessCreated;

    /*
     * Page-table writes are made under GpuVaLock, but describing them to the
     * miniport means a paging submission, which is PASSIVE_LEVEL work and
     * must not run while the lock raises IRQL.  The span touched under the
     * lock is accumulated here and flushed once the lock is released.
     */
    /* DXGKRNL_FENCE_STORAGE_PAGE.Link entries, under DxgkSyncFenceStorageLock. */
    LIST_ENTRY                  FenceStoragePageList;
    BOOLEAN                     PageTableUpdatePending;
    D3DGPU_VIRTUAL_ADDRESS      PageTableUpdateStart;
    D3DGPU_VIRTUAL_ADDRESS      PageTableUpdateEnd;
    /* A rejected flush is described again over its whole span. */
    BOOLEAN                     PageTableResendSpan;
    /*
     * Serializes the snapshot/submit/retire transaction for the pending
     * page-table span.  This must remain a KMUTEX: the synchronous paging
     * submission below it runs at PASSIVE_LEVEL.
     */
    KMUTEX                      PageTableFlushMutex;
    /* Last page-table packet nobody waited for to its end, under PageTableFlushMutex. */
    ULONG                       PageTableFenceId;
    /* Counts the recorded page-table changes, under GpuVaLock. */
    volatile LONG               PageTableUpdateSequence;
    KSPIN_LOCK                  PageTableIdleLock;
    LIST_ENTRY                  PageTableIdleWaiters;
    volatile LONG               PageTableIdleHold;
    volatile LONG               PageTableIdleDispatching;
    PVOID                       PageTableIdleOpenEngine;

    /*
     * Root page table (a DXGKRNL_GPUVA_PAGE_TABLE, dxgkrnl-managed).
     * Created lazily on the first GPU VA map.
     */
    HANDLE                      hRootPageTable;

    /*
     * Physical address of the root page table.
     * Programmed into each context via DxgkDdiSetRootPageTable.
     */
    D3DGPU_PHYSICAL_ADDRESS     RootPageTableAddress;

    /*
     * Number of entries in the root page table.
     * Determined by DxgkDdiGetRootPageTableSize.
     */
    UINT                        RootPageTableEntries;

    /* TRUE only after dxgkrnl has built and submitted real GPU PTE updates. */
    BOOLEAN                     RootPageTableProgrammed;

    /*
     * Software GPU page tables (CPU_VIRTUAL update mode).
     * hRootPageTable points at the root DXGKRNL_GPUVA_PAGE_TABLE.
     * Protected by GpuVaLock.
     */
    LIST_ENTRY                  GpuVaPageTableList;
    LIST_ENTRY                  GpuVaChangedTableList;
    ULONG                       GpuVaChangedTableCount;
    ULONG                       GpuVaPageTableCount;
    ULONGLONG                   GpuVaPageTableBytes;
    ULONGLONG                   GpuVaPageTableBudget;
    BOOLEAN                     GpuVaPageTableRefused;

    /*
     * GPU VA range list: sorted doubly-linked list of DXGKRNL_GPUVA_RANGE.
     * Protected by GpuVaLock.
     */
    LIST_ENTRY                  GpuVaRangeList;
    /* The same ranges, indexed by address. */
    RTL_RB_TREE                 GpuVaRangeTree;
    DXGKRNL_GPUVA_GAP           GpuVaLowestGap;
    RTL_RB_TREE                 GpuVaGapTrees[DXGKRNL_GPUVA_GAP_CLASSES];
    /*
     * Live submission pins (DXGKRNL_GPUVA_PIN), unordered.
     * Protected by GpuVaLock.
     */
    LIST_ENTRY                  GpuVaPinList;
    /* Updates that wait for their fence (DXGKRNL_GPUVA_PENDING_UPDATE). Protected by GpuVaLock. */
    LIST_ENTRY                  GpuVaPendingUpdateList;
    /* High-water mark for new GPU VA assignments: freed ranges are not
     * reused while untouched space remains, so a stale translation of a
     * freed range can never alias a live mapping. */
    D3DGPU_VIRTUAL_ADDRESS      GpuVaBumpHint;
    /* Diagnostics: bindless surface-state base from the last STATE_BASE_ADDRESS seen at submit. */
    D3DGPU_VIRTUAL_ADDRESS      LastBindlessSurfaceBase;
    /* Diagnostics: binding table pool base from the last 3DSTATE_BINDING_TABLE_POOL_ALLOC seen at submit. */
    D3DGPU_VIRTUAL_ADDRESS      LastBindingTablePoolBase;
    FAST_MUTEX                  GpuVaLock;
    ULONG                       GpuVaRangeCount;
    ULONG                       GpuVaRangeLimit;

    /*
     * Total bytes of GPU VA space reserved or mapped by this process.
     * Used for per-process residency budget enforcement.
     */
    ULONGLONG                   GpuVaTotalReserved;
    ULONGLONG                   GpuVaTotalMapped;

    /*
     * WDDM 2.0 residency budget.
     * ResidencyBudget is the maximum bytes that should be resident.
     * ResidentBytes tracks the current resident set size.
     * ResidencyBudgetEvent is signalled when ResidentBytes exceeds the budget.
     */
    ULONGLONG                   ResidencyBudget;
    ULONGLONG                   ResidentBytes;
    KEVENT                      ResidencyBudgetEvent;

    /*
     * MakeResident reference counts per allocation (implicit via alloc list).
     * A MakeResident/Evict call pair increments/decrements the reference count;
     * the allocation is only evicted when the count reaches zero.
     */

#endif
};

/* ========================================================================
 * DXGKRNL_SYNC_OBJECT — GPU synchronisation object
 *
 * Represents a fence, semaphore, or mutex used to synchronise GPU/CPU work.
 * Created by D3DKMTCreateSynchronizationObject, destroyed by
 * D3DKMTDestroySynchronizationObject.
 * Allocated from NonPagedPool with TAG_DXGK_SYNC.
 * ====================================================================== */
typedef struct _DXGKRNL_SYNC_OBJECT
{
    D3DKMT_HANDLE               Handle;
    D3DKMT_HANDLE               hDevice;
    PDXGKRNL_DEVICE             Device;
    PEPROCESS                   OwnerProcess;
    D3DDDI_SYNCHRONIZATIONOBJECTINFO Info;
    D3DDDI_SYNCHRONIZATIONOBJECT_TYPE PublicType;
    D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags;
    volatile LONG               RefCount;
    volatile LONG               Destroying;
    /* Direct destroy and device cleanup race for this final-owner claim. */
    volatile LONG               TeardownClaimed;
    volatile LONG64             FenceValue;
    /* The highest monitored fence value a context signal was admitted for. */
    volatile LONG64             FenceQueuedValue;
    volatile LONG               TdrAffected;
    volatile LONG               MutexOwned;
    volatile LONG64             SemaphoreCount;
    ULONG                       SemaphoreLimit;
    PVOID volatile              MutexQueuedOwner;
    volatile LONG64             SemaphoreQueuedCount;
    /* Admitted semaphore waits in admission order; only the oldest may take the count. */
    KSPIN_LOCK                  SemaphoreWaitLock;
    LIST_ENTRY                  SemaphoreWaitQueue;
    PKEVENT                     CpuNotificationEvent;
    BOOLEAN                     CpuNotificationEventReferenced;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 3000)
    /*
     * WDDM 3.0 SignalByKmd CPU notification ownership.  hKmdCpuEvent is
     * supplied by DxgkDdiCreateCpuEvent and remains private to the miniport.
     * KmdCpuEventCreated is claimed exactly once before invoking
     * DxgkDdiDestroyCpuEvent.
     */
    HANDLE                      hKmdCpuEvent;
    volatile LONG               KmdCpuEventCreated;
    EX_RUNDOWN_REF              KmdCpuEventRundown;
    LIST_ENTRY                  KmdCpuEventListEntry;
#endif
    KEVENT                      CpuEvent;
    LIST_ENTRY                  SyncObjListEntry;
    LIST_ENTRY                  DeviceSyncObjListEntry;

    /*
     * WDDM 2.0 monitored fence: a nonpaged page holding the 64-bit fence
     * value, mapped read-only into the creating process so user mode can
     * poll it without an ioctl (D3DDDI_SYNCHRONIZATIONOBJECTINFO2
     * MonitoredFence.FenceValueCPUVirtualAddress).  Signal paths write the
     * page through MonitoredValueKernelVa.
     */
    PVOID                       MonitoredValueKernelVa;
    PMDL                        MonitoredValueMdl;
    PVOID                       MonitoredValueUserVa;
    PEPROCESS                   MonitoredValueProcess;

    /* GPU VA of the value page in the creating process's address space
     * (CPU_VIRTUAL GpuMmu adapters only), 0 when not mapped. */
    D3DGPU_VIRTUAL_ADDRESS      MonitoredValueGpuVa;
    /* The storage page whose slot holds the value; NULL when the fence owns a page of its own. */
    PDXGKRNL_FENCE_STORAGE_PAGE FenceStoragePage;
    ULONG                       FenceStorageSlot;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    UINT                        MonitoredEngineAffinity;
    EX_RUNDOWN_REF              MonitoredInterruptRundown;
    ULONG                       MonitoredInterruptSequence;
#endif

    /*
     * Legacy sharing.  A supported legacy object that asked for Shared gets
     * a private global share handle and an alias to the authoritative state.
     * A monitored fence created with NtSecuritySharing is shared through an
     * NT handle instead; opening it creates the same kind of alias.
     */
    D3DKMT_HANDLE               GlobalShareHandle;
    BOOLEAN                     Shareable;
    struct _DXGKRNL_SYNC_OBJECT *BackingSyncObject;
    LIST_ENTRY                  GlobalShareListEntry;
    LIST_ENTRY                  ViewListHead;
    LIST_ENTRY                  ViewListEntry;
    volatile LONG               ViewCount;
    LIST_ENTRY                  StreamWaiterListHead;
    /* A shared object's state lives in a core that belongs to no device; every holder, the creator included, holds a view of it. */
    PDXGKRNL_ADAPTER            CoreAdapter;
    LUID                        CoreAdapterLuid;
    PDXGK_SYNC_WAIT_CORE_REGISTRY CoreWaitRegistry;
    struct _DXGKRNL_SYNC_OBJECT *HomeView;
    volatile LONG               MonitoredPageQuarantined;

    /*
     * WDDM 2.2 periodic monitored fence.  The KMD owns one notification
     * handle for the requested target/time; interrupt 14 resolves the stable
     * NotificationID through the protected registry below.
     */
    BOOLEAN                     Periodic;
    D3DDDI_VIDEO_PRESENT_TARGET_ID PeriodicVidPnTargetId;
    UINT64                      PeriodicTime;
    DXGK_PERIODIC_NOTIFICATION_CORE PeriodicNotification;
    EX_RUNDOWN_REF              PeriodicNotificationRundown;
    KSPIN_LOCK                  PeriodicSignalLock;
    LIST_ENTRY                  PeriodicListEntry;
} DXGKRNL_SYNC_OBJECT, *PDXGKRNL_SYNC_OBJECT;

/* A context stream that waits for a shared fence, on whichever device. */
typedef struct _DXGKRNL_SYNC_STREAM_WAITER
{
    LIST_ENTRY Link;
    PDXGKRNL_DEVICE Device;
} DXGKRNL_SYNC_STREAM_WAITER, *PDXGKRNL_SYNC_STREAM_WAITER;

#include "context_sync.h"

/* ========================================================================
 * Global state (defined in dxgkrnl.c, declared extern here)
 * ====================================================================== */

/*
 * DxgkAdapterGlobalListHead / DxgkAdapterGlobalListLock
 *
 * System-wide list of all active DXGKRNL_ADAPTER instances across all
 * registered miniports.  Linked via GlobalAdapterListEntry.
 *
 * The spinlock is used at DIRQL in the ISR path; all PASSIVE_LEVEL
 * callers should use the per-adapter AdapterMutex instead.
 */
extern KSPIN_LOCK   DxgkAdapterGlobalListLock;
extern LIST_ENTRY   DxgkAdapterGlobalListHead;

VOID
DxgkStartDeferredAdapters(VOID);

BOOLEAN
DxgkpIsPostDisplayOwner(
    _In_ PDXGKRNL_ADAPTER Adapter);

/* Display devices of another adapter were published: win32k extends the desktop to the ones with a monitor */
VOID
DxgkNotifyDesktopDisplaysAdded(VOID);

DXGK_POST_DISPLAY_ROLE
DxgkpPostDisplayRole(
    _In_ PDXGKRNL_ADAPTER Adapter);

/*
 * GDxgControlDeviceObject
 *
 * The \Device\DxgKrnl device object used to service D3DKMT IOCTLs from
 * user-mode (dxgi.dll, ICD shims, etc.).  Created in DriverEntry.
 */
extern PDEVICE_OBJECT   GDxgControlDeviceObject;
extern volatile LONG    GDxgControlDeviceState;

NTSTATUS
DxgkpEnsureControlDevice(VOID);

/* ========================================================================
 * Function prototypes — dxgkrnl.c  (module entry point and exports)
 * ====================================================================== */

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT  DriverObject,
    _In_ PUNICODE_STRING RegistryPath);

VOID
DxgkpInitializeCoreInterface(VOID);

NTSTATUS
DxgkpEnsureGlobalInitialization(VOID);

/*
 * DxgkInitialize / DxgkInitializeEx
 *
 * Called from the miniport's DriverEntry.  They:
 *   1. Validate the callback table.
 *   2. Allocate and populate a DXGKRNL_MINIPORT_CONTEXT.
 *   3. Hook the miniport DriverObject (AddDevice, PnP, Power, Unload).
 */
NTSTATUS
APIENTRY
DxgkInitialize(
    _In_ PDRIVER_OBJECT              DriverObject,
    _In_ PUNICODE_STRING             RegistryPath,
    _In_ PDRIVER_INITIALIZATION_DATA DriverInitializationData);

NTSTATUS
APIENTRY
DxgkInitializeEx(
    _In_ PDRIVER_OBJECT              DriverObject,
    _In_ PUNICODE_STRING             RegistryPath,
    _In_ ULONG                       DriverInitDataSize,
    _In_ PDRIVER_INITIALIZATION_DATA DriverInitializationData);

NTSTATUS
APIENTRY
DxgkUnInitialize(
    _In_ PDRIVER_OBJECT DriverObject);

/* DxgkCb* callbacks published through DXGKRNL_INTERFACE. */

VOID
APIENTRY
DxgkCbNotifyInterrupt(
    _In_ HANDLE DeviceHandle,
    IN_CONST_PDXGKARGCB_NOTIFY_INTERRUPT_DATA NotifyInterruptData);

VOID
APIENTRY
DxgkCbNotifyDpc(
    _In_ HANDLE DeviceHandle);

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_4)
NTSTATUS
APIENTRY
DxgkCbAllocateContiguousMemory(
    IN_CONST_HANDLE hAdapter,
    INOUT_PDXGKARGCB_ALLOCATECONTIGUOUSMEMORY pAllocateContiguousMemory);

NTSTATUS
APIENTRY
DxgkCbFreeContiguousMemory(
    IN_CONST_HANDLE hAdapter,
    IN_CONST_PDXGKARGCB_FREECONTIGUOUSMEMORY pFreeContiguousMemory);

NTSTATUS
APIENTRY
DxgkCbAllocatePagesForMdl(
    IN_CONST_HANDLE hAdapter,
    INOUT_PDXGKARGCB_ALLOCATEPAGESFORMDL pAllocatePagesForMdl);

NTSTATUS
APIENTRY
DxgkCbFreePagesFromMdl(
    IN_CONST_HANDLE hAdapter,
    IN_CONST_PDXGKARGCB_FREEPAGESFROMMDL pFreePagesFromMdl);
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_9)
NTSTATUS
APIENTRY
DxgkCbCreatePhysicalMemoryObject(
    IN_OUT_PDXGKARGCB_CREATE_PHYSICAL_MEMORY_OBJECT pArgs);

VOID
APIENTRY
DxgkCbDestroyPhysicalMemoryObject(
    IN_CONST_PDXGKARGCB_DESTROY_PHYSICAL_MEMORY_OBJECT pArgs);

NTSTATUS
APIENTRY
DxgkCbMapPhysicalMemory(
    IN_OUT_PDXGKARGCB_MAP_PHYSICAL_MEMORY pArgs);

VOID
APIENTRY
DxgkCbUnmapPhysicalMemory(
    IN_CONST_PDXGKARGCB_UNMAP_PHYSICAL_MEMORY pArgs);

NTSTATUS
APIENTRY
DxgkCbAllocateAdl(
    IN_OUT_PDXGKARGCB_ALLOCATE_ADL pArgs);

VOID
APIENTRY
DxgkCbFreeAdl(
    IN_CONST_PDXGKARGCB_FREE_ADL pArgs);

NTSTATUS
APIENTRY
DxgkCbOpenPhysicalMemoryObject(
    IN_OUT_PDXGKARGCB_OPEN_PHYSICAL_MEMORY_OBJECT pArgs);

VOID
APIENTRY
DxgkCbClosePhysicalMemoryObject(
    IN_CONST_PDXGKARGCB_CLOSE_PHYSICAL_MEMORY_OBJECT pArgs);
#endif

NTSTATUS
APIENTRY
DxgkCbGetDeviceInformation(
    _In_  HANDLE              DeviceHandle,
    _Out_ PDXGK_DEVICE_INFO   DeviceInformation);

NTSTATUS
APIENTRY
DxgkCbIndicateChildStatus(
    _In_ HANDLE              DeviceHandle,
    _In_ PDXGK_CHILD_STATUS  ChildStatus);

NTSTATUS
APIENTRY
DxgkCbSynchronizeExecution(
    _In_  HANDLE                  DeviceHandle,
    _In_  PKSYNCHRONIZE_ROUTINE   SynchronizeRoutine,
    _In_  PVOID                   Context,
    _In_  ULONG                   MessageNumber,
    _Out_ PBOOLEAN                ReturnValue);

NTSTATUS
DxgkSynchronizeScanoutExecution(
    _In_  PDXGKRNL_ADAPTER        Adapter,
    _In_  PKSYNCHRONIZE_ROUTINE   SynchronizeRoutine,
    _In_  PVOID                   Context,
    _Out_ PBOOLEAN                ReturnValue);

/* WDDM 1.0 memory-mapping callback (individual parameters, not struct). */
NTSTATUS
APIENTRY
DxgkCbMapMemory(
    _In_  HANDLE              DeviceHandle,
    _In_  PHYSICAL_ADDRESS    TranslatedAddress,
    _In_  ULONG               Length,
    _In_  BOOLEAN             InIoSpace,
    _In_  BOOLEAN             MapToUserMode,
    _In_  MEMORY_CACHING_TYPE CacheType,
    _Out_ PVOID              *VirtualAddress);

/* WDDM 1.0 unmap callback (simpler signature than WDDM 2.9 variant). */
NTSTATUS
APIENTRY
DxgkCbUnmapMemory(
    _In_ HANDLE DeviceHandle,
    _In_ PVOID  VirtualAddress);

/* Queue the adapter DPC from ISR context. */
BOOLEAN
APIENTRY
DxgkCbQueueDpc(
    _In_ HANDLE DeviceHandle);

/* Read from PCI configuration space or expansion ROM. */
NTSTATUS
APIENTRY
DxgkCbReadDeviceSpace(
    _In_  HANDLE  DeviceHandle,
    _In_  ULONG   DataType,
    _In_  PVOID   Buffer,
    _In_  ULONG   Offset,
    _In_  ULONG   Length,
    _Out_ PULONG  BytesRead);

/* Write to PCI configuration space. */
NTSTATUS
APIENTRY
DxgkCbWriteDeviceSpace(
    _In_  HANDLE  DeviceHandle,
    _In_  ULONG   DataType,
    _In_  PVOID   Buffer,
    _In_  ULONG   Offset,
    _In_  ULONG   Length,
    _Out_ PULONG  BytesWritten);

NTSTATUS
APIENTRY
DxgkCbAcquirePostDisplayOwnership(
    _In_ HANDLE DeviceHandle,
    _Out_ PDXGK_DISPLAY_INFORMATION DisplayInformation);

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_2)
NTSTATUS
APIENTRY
DxgkCbAcquirePostDisplayOwnership2(
    _In_ HANDLE DeviceHandle,
    _Out_ PDXGK_DISPLAY_INFORMATION DisplayInformation,
    _Out_ PDXGK_DISPLAY_OWNERSHIP_FLAGS Flags);
#endif

/* ========================================================================
 * Function prototypes — adapter.c
 * ====================================================================== */

/* Installed into miniport DriverObject->DriverExtension->AddDevice */
DRIVER_ADD_DEVICE DxgkpAddDevice;

/* Installed into miniport DriverObject->MajorFunction[IRP_MJ_PNP] */
DRIVER_DISPATCH DxgkpMiniportPnpDispatch;

/* Installed into miniport DriverObject->MajorFunction[IRP_MJ_POWER] */
DRIVER_DISPATCH DxgkpMiniportPowerDispatch;

/* Installed into miniport DriverObject->DriverUnload */
DRIVER_UNLOAD DxgkpDriverUnload;

/* Per-adapter lifecycle helpers */
NTSTATUS
DxgkAdapterStart(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PCM_RESOURCE_LIST AllocatedResources,
    _In_ PCM_RESOURCE_LIST TranslatedResources);

NTSTATUS
DxgkAdapterStop(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkRearmVsyncInterrupt(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVsyncPowerDemand(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVsyncPowerIdle(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkAdvancedColorSourceActive(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

NTSTATUS
DxgkAdvancedColorEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Packet,
    _In_ ULONG Size);

NTSTATUS
DxgkTargetInfoEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Packet,
    _In_ ULONG Size);

NTSTATUS
DxgkTargetEnumEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Packet,
    _In_ ULONG Size);

NTSTATUS
DxgkTargetMonitorEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size);

NTSTATUS
DxgkSourceDeviceEscape(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(Size) PVOID Packet,
    _In_ ULONG Size);

NTSTATUS
DxgkCollectAdapterDiagnosticInfo(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGK_DIAGNOSTICINFO_TYPE Type);

VOID
DxgkAdapterRemove(
    _In_ PDXGKRNL_ADAPTER Adapter);

/* PASSIVE_LEVEL teardown-DDI gate. A TRUE acquire holds the mutex until the
 * matching release; FALSE means RemoveDevice owns or crossed the boundary. */
BOOLEAN
DxgkAcquireMiniportCallback(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkAcquireMiniportCallbackFromReservedKmdCall(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkReleaseMiniportCallback(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkEnterSchedulerClass(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkTryEnterSchedulerClassAtDpc(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkDeferSchedulerClassKick(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkLeaveSchedulerClass(
    _In_ PDXGKRNL_ADAPTER Adapter);

#define DXGKP_BLOCKLIST_GPU_PV_ALL           0x00000080
#define DXGKP_BLOCKLIST_GPU_P_ALL            0x00000100
#define DXGKP_BLOCKLIST_GPU_PV_HIGH_SECURITY 0x00000200
#define DXGKP_BLOCKLIST_DISABLE_MPO          0x00000400
#define DXGKP_BLOCKLIST_DISABLE_HWSCH        0x00000800

VOID
DxgkpQueryDriverWddmDeviceCaps(
    _Inout_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkpInitializeBlockList(
    _Inout_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGK_WDDMVERSION WddmVersion);

VOID
DxgkpDestroyBlockList(
    _Inout_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkpReadBlockList(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_updates_bytes_(BufferSize) D3DKMT_BLOCKLIST_INFO *Info,
    _In_ ULONG BufferSize,
    _In_ BOOLEAN Kernel);

BOOLEAN
DxgkReserveKmdCall(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkReleaseReservedKmdCall(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkAcquireKmdCall(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkAcquireKmdCallForDispatch(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkReleaseKmdCall(
    _In_ PDXGKRNL_ADAPTER Adapter);

FORCEINLINE
BOOLEAN
DxgkResetHoldsMiniport(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PVOID Owner = InterlockedCompareExchangePointer((PVOID volatile *)&Adapter->KmdExclusiveOwnerThread, NULL, NULL);

    return VidSchPolicyResetHoldsMiniport(InterlockedCompareExchange(&Adapter->TdrWorkQueued, 0, 0) != 0,
                                          Owner,
                                          (PVOID)PsGetCurrentThread());
}

VOID
DxgkBeginKmdExclusive(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkEndKmdExclusive(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN ReopenAdmission);

BOOLEAN
DxgkBeginKmdTransaction(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkBeginKmdTransactionWithin(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG TimeoutMs);

#define DXGKP_CHILD_IO_LEVEL_TWO_WAIT_MS 5000

BOOLEAN
DxgkBeginKmdTransactionAfterReset(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkBeginKmdTransactionAcrossEngineReset(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkBeginKmdTransactionPastMonitorPower(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkEndKmdTransaction(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkYieldKmdTransactionForContextRoom(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ DXGK_CONTEXT_ORDER_ROOM Room,
    _In_ ULONGLONG Deadline,
    _Inout_ PBOOLEAN TransactionHeld);

#if (LIBERNT_WDDM_TARGET_LEVEL >= 3200)
NTSTATUS
DxgkQueryFeatureState(
    _In_opt_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGK_FEATURE_ID FeatureId,
    _Out_ DXGK_ISFEATUREENABLED_RESULT *Result);

VOID
DxgkAcquireKmdFeatureInterface(
    _Inout_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkReleaseKmdFeatureInterface(
    _Inout_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkQueryFeatureInterfaceAvailability(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGK_FEATURE_ID FeatureId,
    _In_ DXGK_FEATURE_VERSION Version);
#endif

VOID
DxgkAcquireLevel3Transition(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkReleaseLevel3Transition(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkAcquireInterruptCallback(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkReleaseInterruptCallback(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkBlockInterruptCallbacks(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkUnblockInterruptCallbacks(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkpQueryPageTableLevelDesc(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG LevelIndex,
    _Out_ DXGK_PAGE_TABLE_LEVEL_DESC *Desc);

NTSTATUS
DxgkpQueryGpuMmuCaps(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ DXGK_GPUMMUCAPS *Caps);

/*
 * Publish new values for a batch of monitored fences and wake anything waiting
 * on them.  A GPU-side signal must go through here rather than writing the
 * fence values itself: the shared value page and the CPU-side wait registry are
 * both updated here, and a signal that skipped it would leave a
 * WaitForSynchronizationObjectFromCpu waiter asleep on a fence that had already
 * reached its value.
 */
NTSTATUS
DxgkSyncPublishFenceBatch(
    _In_reads_(ObjectCount) PDXGKRNL_SYNC_OBJECT *Objects,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_ BOOLEAN AllowFenceRewind,
    _In_ BOOLEAN PublicCpuSignal);

NTSTATUS
DxgkpQueryDriverCaps(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_writes_bytes_(DXGKP_DRIVERCAPS_QUERY_SIZE) PDXGK_DRIVERCAPS Caps);

NTSTATUS
DxgkpGetDriverCaps(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_writes_bytes_(DXGKP_DRIVERCAPS_QUERY_SIZE) PDXGK_DRIVERCAPS Caps);

/* ========================================================================
 * Function prototypes — pnp.c
 * ====================================================================== */

NTSTATUS
NTAPI
DxgkDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp);

NTSTATUS
NTAPI
DxgkDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp);

/* ========================================================================
 * Function prototypes — vidmm.c  (video memory manager)
 * ====================================================================== */

/*
 * DxgkVidMmInitializeAdapter / DxgkVidMmTeardownAdapter
 *
 * Adapter-level segment init/teardown.  Called from DxgkAdapterStart /
 * DxgkAdapterStop in adapter.c.  vidmm.h has the detailed prototypes for
 * internal vidmm.c helpers; these two are the only entry points visible to
 * adapter.c.
 */
NTSTATUS
DxgkVidMmInitializeAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVidMmTeardownAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter);

/*
 * DxgkVidMmCreateAllocation — create a GPU allocation (internal).
 *
 * Signature matches the implementation in vidmm.c:
 *   Adapter   — owning adapter
 *   DeviceCtx — optional DXGKRNL_DEVICE pointer (may be NULL)
 *   AllocInfo — filled DXGK_ALLOCATIONINFO (from miniport)
 *   OutHandle — receives opaque HANDLE for the allocation
 */
NTSTATUS
DxgkVidMmCreateAllocation(
    _In_      PDXGKRNL_ADAPTER       Adapter,
    _In_opt_  PDXGKRNL_DEVICE        Device,
    _In_      DXGK_ALLOCATIONINFO   *AllocInfo,
    _In_opt_  CONST VOID            *CreatePrivateDriverData,
    _In_      UINT                   CreatePrivateDriverDataSize,
    _In_opt_  HANDLE                 ResourceHandle,
    _In_      DXGK_CREATEALLOCATIONFLAGS CreateFlags,
    _In_      D3DDDI_VIDEO_PRESENT_SOURCE_ID PrimaryVidPnSourceId,
    _Out_     PHANDLE                OutHandle,
    _Out_opt_ PHANDLE                OutResourceHandle);

/*
 * DxgkVidMmDestroyAllocation — destroy a GPU allocation by handle.
 */
NTSTATUS
DxgkVidMmDestroyAllocation(
    _In_ PDXGKRNL_ADAPTER   Adapter,
    _In_ HANDLE             AllocationHandle);

PDXGKVMM_RESOURCE
DxgkVidMmCreateResourceWrapper(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_opt_ HANDLE          MiniportHandle,
    _In_ D3DKMT_HANDLE       GlobalShareHandle,
    _In_ BOOLEAN              Shareable,
    _In_reads_bytes_opt_(PrivateRuntimeDataSize)
            CONST VOID      *PrivateRuntimeData,
    _In_    UINT             PrivateRuntimeDataSize,
    _In_reads_bytes_opt_(ResourcePrivateDriverDataSize)
            CONST VOID      *ResourcePrivateDriverData,
    _In_    UINT             ResourcePrivateDriverDataSize);

NTSTATUS
DxgkVidMmAttachAllocationToResource(
    _In_ PDXGKVMM_RESOURCE Resource,
    _In_ PDXGKVMM_ALLOCATION Allocation);

NTSTATUS
DxgkpVidMmDestroyResourceWrapper(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_RESOURCE Resource);

NTSTATUS
DxgkVidMmMapAllocationCpu(
    _In_  PDXGKVMM_ALLOCATION Allocation,
    _Out_ PVOID              *OutVa);

NTSTATUS
DxgkVidMmMapAllocationUser(
    _In_  PDXGKVMM_ALLOCATION Allocation,
    _In_  D3DKMT_HANDLE       DeviceHandle,
    _Out_ PVOID              *OutVa);

VOID
DxgkVidMmUnmapAllocationCpu(
    _In_ PDXGKVMM_ALLOCATION Allocation);

BOOLEAN
DxgkVidMmUnmapAllocationUser(
    _In_ PDXGKVMM_ALLOCATION Allocation);

NTSTATUS
DxgkVidMmEnsureAllocationApertureMapped(
    _In_ PDXGKVMM_ALLOCATION Allocation);

LARGE_INTEGER
DxgkVidMmGetAllocationPrimaryAddress(
    _In_ PDXGKVMM_ALLOCATION Allocation);

NTSTATUS
DxgkCreateAllocation(
    _Inout_ D3DKMT_CREATEALLOCATION *pCreateAllocation);

NTSTATUS
DxgkCreateAllocation2(
    _Inout_ D3DKMT_CREATEALLOCATION *pCreateAllocation);

NTSTATUS
DxgkDestroyAllocation(
    _In_ CONST D3DKMT_DESTROYALLOCATION *pDestroyAllocation);

NTSTATUS
DxgkDestroyAllocationWithFlags(
    _In_ CONST D3DKMT_DESTROYALLOCATION *pDestroyAllocation,
    _In_ D3DDDICB_DESTROYALLOCATION2FLAGS Flags);

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
/* ========================================================================
 * Function prototypes — gpuva.c  (GPU virtual address management, WDDM 2.0)
 * ====================================================================== */

/*
 * GPU VA process lifecycle — called from adapter/context code.
 */
NTSTATUS
DxgkGpuVaCreateProcess(
    _In_  PDXGKRNL_ADAPTER  Adapter,
    _In_  PDXGKRNL_PROCESS  Process);

VOID
DxgkGpuVaReapRetiredPageTables(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN Force);

VOID
DxgkGpuVaDestroyProcess(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process);

/*
 * GPU VA range management — core operations.
 */
NTSTATUS
DxgkGpuVaReserve(
    _In_  PDXGKRNL_PROCESS         Process,
    _In_  D3DGPU_VIRTUAL_ADDRESS   BaseAddress,
    _In_  D3DGPU_VIRTUAL_ADDRESS   MinAddress,
    _In_  D3DGPU_VIRTUAL_ADDRESS   MaxAddress,
    _In_  ULONGLONG                SizeInBytes,
    _In_  D3DDDIGPUVIRTUALADDRESS_RESERVATION_TYPE ReservationType,
    _In_  UINT64                   DriverProtection,
    _Out_ D3DGPU_VIRTUAL_ADDRESS  *OutAddress);

NTSTATUS
DxgkGpuVaReserveDriverRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS BaseAddress,
    _In_ ULONGLONG SizeInBytes,
    _In_ ULONG Alignment,
    _In_ BOOLEAN AllowUserModeMapping,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress);

NTSTATUS
DxgkGpuVaFree(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS BaseAddress,
    _In_ ULONGLONG              SizeInBytes);

NTSTATUS
DxgkGpuVaMap(
    _In_ PDXGKRNL_ADAPTER       Adapter,
    _In_ PDXGKRNL_PROCESS       Process,
    _In_opt_ PDXGKVMM_ALLOCATION    Allocation,
    _In_ D3DKMT_HANDLE          hAllocation,
    _In_ ULONGLONG              AllocationOffset,
    _In_ D3DGPU_VIRTUAL_ADDRESS BaseAddress,
    _In_ D3DGPU_VIRTUAL_ADDRESS MinAddress,
    _In_ D3DGPU_VIRTUAL_ADDRESS MaxAddress,
    _In_ ULONGLONG              SizeInBytes,
    _In_ D3DDDIGPUVIRTUALADDRESS_PROTECTION_TYPE Protection,
    _In_ UINT64                 DriverProtection,
    _In_ D3DGPU_VIRTUAL_ADDRESS PlannedAddress,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress);

BOOLEAN
DxgkGpuVaPageTableReady(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process);

NTSTATUS
DxgkGpuVaPreparePageTable(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE MiniportDeviceHandle);

BOOLEAN
DxgkGpuVaValidateRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size);

BOOLEAN
DxgkGpuVaPinRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size);

BOOLEAN
DxgkGpuVaPinCommandStart(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _Out_ PBOOLEAN Pinned);

VOID
DxgkGpuVaUnpinRange(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size);

BOOLEAN
DxgkGpuVaPinAllocationRange(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address,
    _In_ ULONGLONG Size);

BOOLEAN
DxgkGpuVaFindAllocationMapping(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ HANDLE AllocationHandle,
    _In_ ULONGLONG Size,
    _In_ D3DGPU_VIRTUAL_ADDRESS CreationAddress,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress);

NTSTATUS
DxgkGpuVaTrackUpdate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending);

VOID
DxgkGpuVaForgetUpdate(
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending);

NTSTATUS
DxgkGpuVaApplyUpdate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGKRNL_GPUVA_PENDING_UPDATE Pending);

NTSTATUS
DxgkGpuVaMapFencePage(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process,
    _In_ PVOID             KernelVa,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutAddress);

NTSTATUS
DxgkGpuVaUnmapFencePage(
    _In_ PDXGKRNL_PROCESS       Process,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address);

VOID
DxgkGpuVaInvalidateAllocation(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKVMM_ALLOCATION LogicalAllocation);

BOOLEAN
DxgkGpuVaRefreshAllocation(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKVMM_ALLOCATION Allocation);

VOID
DxgkGpuVaReleaseOrphans(
    _In_ struct _DXGKRNL_PROCESS *Process,
    _In_ PVOID Owner);

/*
 * GPU VA residency management (WDDM 2.0).
 */
NTSTATUS
DxgkGpuVaMakeResident(
    _In_    PDXGKRNL_ADAPTER   Adapter,
    _In_    PDXGKRNL_PROCESS   Process,
    _In_opt_ PDXGKRNL_DEVICE   Device,
    _In_    D3DKMT_HANDLE      hPagingSyncObject,
    _Inout_opt_ volatile LONG64 *PagingFenceCounter,
    _In_reads_(NumAllocations) CONST D3DKMT_HANDLE *AllocationList,
    _In_    ULONG              NumAllocations,
    _In_    BOOLEAN            CantTrimFurther,
    _In_    BOOLEAN            MustSucceed,
    _Out_   ULONG             *OutCompleted,
    _Out_   ULONGLONG         *OutNumBytesToTrim,
    _Out_   ULONGLONG         *OutPagingFenceValue);

NTSTATUS
DxgkGpuVaEvict(
    _In_    PDXGKRNL_ADAPTER   Adapter,
    _In_    PDXGKRNL_PROCESS   Process,
    _In_opt_ PDXGKRNL_DEVICE   Device,
    _In_reads_(NumAllocations) CONST D3DKMT_HANDLE *AllocationList,
    _In_    ULONG              NumAllocations,
    _In_    BOOLEAN            EvictOnlyIfNecessary,
    _Out_   ULONGLONG         *OutNumBytesToTrim);

/*
 * Root page table management.
 */
BOOLEAN
DxgkGpuVaRootPageTableNeedsUpdate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_CONTEXT Context);

NTSTATUS
DxgkGpuVaInitializePageTablePool(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkGpuVaMarkProcessTablesLost(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_PROCESS Process);

VOID
DxgkMarkAdapterProcessTablesLost(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkRefreshAllocationMappings(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ BOOLEAN Flush);

NTSTATUS
DxgkGpuVaRestorePagingProcess(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkGpuVaReleasePageTablePool(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkGpuVaQueryNodeGpuMmuSupport(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ UINT NodeOrdinal,
    _Out_ PBOOLEAN Supported);

NTSTATUS
DxgkAcquirePagingDmaBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

NTSTATUS
DxgkTakePagingDmaBufferAtLeast(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Bytes,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

VOID
DxgkQueueEngineKick(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkGpuVaSetRootPageTable(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ PDXGKRNL_PROCESS  Process,
    _In_ PDXGKRNL_CONTEXT  Context);

SIZE_T
DxgkGpuVaGetRootPageTableSize(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ UINT              NumberOfPte,
    _In_ UINT              PhysicalAdapterIndex);

/*
 * CPU host aperture mapping.
 */
NTSTATUS
DxgkGpuVaMapCpuHostAperture(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ HANDLE            hAllocation,
    _In_ WORD              SegmentId,
    _In_ UINT64            NumberOfPages,
    _In_ UINT32           *pCpuHostAperturePages,
    _In_ UINT64           *pMemorySegmentPages);

NTSTATUS
DxgkGpuVaUnmapCpuHostAperture(
    _In_ PDXGKRNL_ADAPTER  Adapter,
    _In_ UINT64            NumberOfPages,
    _In_ UINT32           *pCpuHostAperturePages,
    _In_ WORD              SegmentId);
#endif

/* ========================================================================
 * Function prototypes — context.c
 * ====================================================================== */

#include "handles.h"

NTSTATUS
NTAPI
DxgkCreateDevice(
    _Inout_ D3DKMT_CREATEDEVICE *pCreateDevice);

NTSTATUS
NTAPI
DxgkDestroyDevice(
    _In_ D3DKMT_DESTROYDEVICE *pDestroyDevice);

NTSTATUS
NTAPI
DxgkCreateContext(
    _Inout_ D3DKMT_CREATECONTEXT *pCreateContext);

NTSTATUS
NTAPI
DxgkCreateContextVirtual(
    _Inout_ D3DKMT_CREATECONTEXTVIRTUAL *pCreateContext);

NTSTATUS
DxgkCreateCddContext(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ D3DKMT_CREATECONTEXT *CreateContext);

NTSTATUS
DxgkReferenceVirtualContextByHandle(
    _In_ D3DKMT_HANDLE Handle,
    _In_ PEPROCESS OwnerProcess,
    _Out_ PDXGKRNL_ADAPTER *OutAdapter,
    _Out_ PDXGKRNL_DEVICE *OutDevice,
    _Out_ PDXGKRNL_CONTEXT *OutContext);

NTSTATUS
DxgkReferenceOwnedDeviceByHandle(
    _In_ D3DKMT_HANDLE Handle,
    _In_ PEPROCESS OwnerProcess,
    _Out_ PDXGKRNL_ADAPTER *OutAdapter,
    _Out_ PDXGKRNL_DEVICE *OutDevice);

VOID
DxgkContextOrderRetire(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ const DXGMMS2_CONTEXT_RETIREMENT_V1 *Retirement);

NTSTATUS
DxgkContextOrderAdmitWait(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ DXGK_CONTEXT_SYNC_OPERATION SyncOperation,
    _In_reads_(ObjectCount) const D3DKMT_HANDLE *ObjectHandles,
    _In_ ULONG ObjectCount,
    _In_ UINT64 FenceValue,
    _In_reads_opt_(ObjectCount) CONST UINT64 *FenceValueArray,
    _In_ KPROCESSOR_MODE AccessMode);

NTSTATUS
DxgkContextOrderAdmitSignal(
    _In_reads_(ContextCount) PDXGKRNL_CONTEXT const *Contexts,
    _In_ ULONG ContextCount,
    _In_ DXGK_CONTEXT_SYNC_OPERATION SyncOperation,
    _In_reads_opt_(ObjectCount) const D3DKMT_HANDLE *ObjectHandles,
    _In_ ULONG ObjectCount,
    _In_ ULONG SignalFlags,
    _In_ UINT64 PayloadValue,
    _In_reads_opt_(ObjectCount) CONST UINT64 *PayloadValueArray,
    _In_ KPROCESSOR_MODE AccessMode);

typedef NTSTATUS
(NTAPI *PDXGK_CONTEXT_ORDER_COMPLETION_ROUTINE)(
    _Inout_ PVOID CallbackContext);

typedef VOID
(NTAPI *PDXGK_CONTEXT_ORDER_COMPLETION_RELEASE_ROUTINE)(
    _Inout_ PVOID CallbackContext,
    _In_ NTSTATUS CompletionStatus);

NTSTATUS
DxgkContextOrderAdmitCompletion(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _Inout_ PVOID CallbackContext,
    _In_ PDXGK_CONTEXT_ORDER_COMPLETION_ROUTINE CompletionRoutine,
    _In_ PDXGK_CONTEXT_ORDER_COMPLETION_RELEASE_ROUTINE ReleaseRoutine);

VOID
DxgkContextOrderWakeDevice(
    _Inout_ PDXGKRNL_DEVICE Device);

VOID
DxgkContextOrderQueueDeviceWake(
    _Inout_ PDXGKRNL_DEVICE Device);

VOID
DxgkStablePowerNotify(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN Enabled);

BOOLEAN
DxgkIsProcessExiting(
    _In_ PEPROCESS Process);

NTSTATUS
DxgkAcquireProcessRecord(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PEPROCESS Process,
    _Out_ PDXGKRNL_PROCESS *OutProcessRecord);

NTSTATUS
DxgkAcquirePagingProcessRecord(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PDXGKRNL_PROCESS *OutProcessRecord);

NTSTATUS
DxgkCreateCddDevice(
    _Inout_ D3DKMT_CREATEDEVICE *CreateDevice);

NTSTATUS
DxgkValidateCreatingProcessHandle(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ HANDLE ProcessHandle,
    _Out_ PDXGKRNL_PROCESS *OutProcessRecord);

NTSTATUS
DxgkReferenceProcessRecordByAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PEPROCESS Process,
    _Out_ PDXGKRNL_PROCESS *OutProcessRecord);

VOID
DxgkDereferenceProcessRecord(
    _In_opt_ PDXGKRNL_PROCESS ProcessRecord);

VOID
DxgkDereferenceContext(
    _In_ PDXGKRNL_CONTEXT Context);

BOOLEAN
DxgkReferenceContext(
    _In_ PDXGKRNL_CONTEXT Context);

LONG
DxgkContextSchedulingPriority(
    _In_ PDXGKRNL_CONTEXT Context);

BOOLEAN
DxgkReferenceDevice(
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
DxgkReferenceProcessPagingDevice(
    _In_ PDXGKRNL_PROCESS ProcessRecord,
    _Out_ PDXGKRNL_DEVICE *OutDevice,
    _Out_ PHANDLE OutMiniportDevice);

VOID
DxgkDereferenceDevice(
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
NTAPI
DxgkDestroyContext(
    _In_ D3DKMT_DESTROYCONTEXT *pDestroyContext);

VOID
DxgkD3dkmtProcessCleanup(
    _In_ PEPROCESS Process);

VOID
DxgkAdapterProcessCleanup(
    _In_ PEPROCESS Process);

VOID
DxgkD3dkmtAdapterCleanup(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkD3dkmtDeviceCleanup(
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
DxgkSharedObjectsInitialize(VOID);

ULONG
DxgkRevokeSharedResources(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkSwapChainInitialize(VOID);

NTSTATUS
DxgkCompositionSurfaceInitialize(VOID);

NTSTATUS
DxgkCompositionSurfaceCreate(
    _Inout_ struct _RXGK_COMPOSITIONSURFACE_PACKET *Packet);

NTSTATUS
DxgkSwapChainDispatch(
    _Inout_ struct _RXGK_SWAPCHAIN_PACKET *Packet);

NTSTATUS
DxgkCleanupAdapterDevices(
    _In_ PDXGKRNL_ADAPTER Adapter);

/* ========================================================================
 * Function prototypes — dma.c  (command buffer / DMA submission)
 * ====================================================================== */

NTSTATUS
NTAPI
DxgkRender(
    _Inout_ D3DKMT_RENDER *pRender);

NTSTATUS
NTAPI
DxgkPresent(
    _Inout_ D3DKMT_PRESENT *pPresent,
    _In_ ULONG InputLength);

NTSTATUS
NTAPI
DxgkPresentWithOverlays(
    _Inout_ RXGK_PRESENT_OVERLAYS *Request,
    _In_ ULONG InputLength);

NTSTATUS
__cdecl
DxgkPresentCallback(
    _Inout_ D3DKMT_PRESENT *pPresent);

/* ========================================================================
 * Function prototypes — d3dkmt.c  (standalone D3DKMT handlers)
 * ====================================================================== */

BOOLEAN
DxgkpIsWow64Caller(VOID);

NTSTATUS
NTAPI
DxgkLock(
    _Inout_ D3DKMT_LOCK *pLock);

NTSTATUS
NTAPI
DxgkUnlock(
    _In_ CONST D3DKMT_UNLOCK *pUnlock);

NTSTATUS
NTAPI
DxgkEscape(
    _In_ CONST D3DKMT_ESCAPE *pEscape);

NTSTATUS
NTAPI
DxgkCreateOverlay(
    _Inout_ D3DKMT_CREATEOVERLAY *Data);

NTSTATUS
DxgkCreateOverlayWithAccessMode(
    _Inout_ D3DKMT_CREATEOVERLAY *Data,
    _In_ KPROCESSOR_MODE EmbeddedBufferMode);

NTSTATUS
NTAPI
DxgkGetOverlayState(
    _Inout_ D3DKMT_GETOVERLAYSTATE *Data);

NTSTATUS
NTAPI
DxgkUpdateOverlay(
    _In_ CONST D3DKMT_UPDATEOVERLAY *Data);

NTSTATUS
DxgkUpdateOverlayWithAccessMode(
    _In_ CONST D3DKMT_UPDATEOVERLAY *Data,
    _In_ KPROCESSOR_MODE EmbeddedBufferMode);

NTSTATUS
NTAPI
DxgkFlipOverlay(
    _In_ CONST D3DKMT_FLIPOVERLAY *Data);

NTSTATUS
DxgkFlipOverlayWithAccessMode(
    _In_ CONST D3DKMT_FLIPOVERLAY *Data,
    _In_ KPROCESSOR_MODE EmbeddedBufferMode);

NTSTATUS
NTAPI
DxgkDestroyOverlay(
    _In_ CONST D3DKMT_DESTROYOVERLAY *Data);

NTSTATUS
DxgkOverlayCleanupDevice(
    _In_ PDXGKRNL_DEVICE Device);

/* ========================================================================
 * Function prototypes — sync.c  (GPU synchronisation objects)
 * ====================================================================== */

NTSTATUS
DxgkpReferenceSyncObjectByHandle(
    _In_ D3DKMT_HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess,
    _Out_ PDXGKRNL_SYNC_OBJECT *OutSyncObj);

NTSTATUS
DxgkpReferenceSyncObjectView(
    _In_ D3DKMT_HANDLE Handle,
    _In_opt_ PEPROCESS OwnerProcess,
    _Out_ PDXGKRNL_SYNC_OBJECT *OutSyncObj,
    _Out_opt_ PDXGKRNL_DEVICE *ViewDevice,
    _Out_opt_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS *ViewFlags);

BOOLEAN
DxgkSyncObjectIsSharedFence(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj);

VOID
DxgkSyncLinkStreamWaiter(
    _Inout_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ PDXGKRNL_DEVICE Device,
    _Out_ PDXGKRNL_SYNC_STREAM_WAITER Waiter);

VOID
DxgkSyncUnlinkStreamWaiter(
    _Inout_ PDXGKRNL_SYNC_STREAM_WAITER Waiter);

VOID
DxgkSyncWakeStreamWaiters(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj);

VOID
DxgkSyncWakeViews(
    _In_opt_ PDXGKRNL_SYNC_OBJECT SyncObj);

BOOLEAN
DxgkSyncObjectOnAdapter(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkSyncObjectIsHomeDevice(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
DxgkSyncSharedObjectsInitialize(VOID);

POBJECT_TYPE
DxgkSyncSharedObjectType(VOID);

POBJECT_TYPE
DxgkSharedResourceType(VOID);

NTSTATUS
DxgkOutputDuplCreate(
    _In_ D3DKMT_HANDLE hAdapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG SurfaceCount,
    _In_reads_(SurfaceCount) CONST HANDLE *Surfaces,
    _Out_ PULONG RequiredSurfaceCount);

NTSTATUS
DxgkOutputDuplDestroy(
    _In_ D3DKMT_HANDLE hAdapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

NTSTATUS
DxgkOutputDuplFrameAccess(
    _In_ D3DKMT_HANDLE hAdapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkOutputDuplProcessCleanup(
    _In_ PEPROCESS Process);

NTSTATUS
DxgkSyncShareNtObject(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes,
    _Out_ PHANDLE NtHandle);

NTSTATUS
DxgkSyncReferenceNtShared(
    _In_ D3DKMT_HANDLE hSyncObject,
    _Out_ PDXGKRNL_SYNC_OBJECT *SyncObj);

NTSTATUS
DxgkSyncOpenNtShared(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj,
    _In_ D3DKMT_HANDLE hDevice,
    _Out_ D3DKMT_HANDLE *hSyncObject);

NTSTATUS
DxgkSyncOpenFromNtHandle(
    _In_ HANDLE NtHandle,
    _Out_ D3DKMT_HANDLE *hSyncObject);

NTSTATUS
DxgkSyncOpenFromNtHandle2(
    _In_ HANDLE NtHandle,
    _In_ D3DKMT_HANDLE hDevice,
    _In_ UINT FlagsValue,
    _Out_ D3DKMT_HANDLE *hSyncObject,
    _Out_ PVOID *CpuVa,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *GpuVa);

VOID
DxgkpDereferenceSyncObject(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObj);

#if (LIBERNT_WDDM_TARGET_LEVEL >= 3000)
NTSTATUS
APIENTRY
DxgkCbSignalEvent(
    _In_ CONST DXGKARGCB_SIGNALEVENT *Args);

NTSTATUS
DxgkSyncObjectReferenceKmdCpuEvent(
    _In_ D3DKMT_HANDLE Handle,
    _In_ PEPROCESS OwnerProcess,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _Out_ PDXGKRNL_SYNC_OBJECT *OutSyncObject,
    _Out_ PHANDLE OutKmdCpuEvent);

VOID
DxgkSyncObjectDereferenceKmdCpuEvent(
    _In_ PDXGKRNL_SYNC_OBJECT SyncObject);
#endif

NTSTATUS
NTAPI
DxgkCreateSynchronizationObject(
    _Inout_ D3DKMT_CREATESYNCHRONIZATIONOBJECT *pCreateSyncObject);

NTSTATUS
NTAPI
DxgkCreateSynchronizationObject2Core(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ CONST D3DDDI_SYNCHRONIZATIONOBJECTINFO2 *Info,
    _Out_ D3DKMT_HANDLE *SyncObjectHandle);

NTSTATUS
NTAPI
DxgkDestroySynchronizationObject(
    _In_ D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *pDestroySyncObject);

NTSTATUS
NTAPI
DxgkSignalSynchronizationObject(
    _In_ D3DKMT_SIGNALSYNCHRONIZATIONOBJECT *pSignalSyncObject);

NTSTATUS
NTAPI
DxgkWaitForSynchronizationObject(
    _In_ D3DKMT_WAITFORSYNCHRONIZATIONOBJECT *pWaitSyncObject);

NTSTATUS
NTAPI
DxgkSyncObjectCpuSignal(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 FenceValue);

NTSTATUS
NTAPI
DxgkSyncObjectCpuSignalBatch(
    _In_ PDXGKRNL_DEVICE Device,
    _In_reads_(ObjectCount) CONST D3DKMT_HANDLE *ObjectHandles,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_ D3DDDICB_SIGNALFLAGS Flags);

NTSTATUS
NTAPI
DxgkSyncObjectCpuWaitBatch(
    _In_ PDXGKRNL_DEVICE Device,
    _In_reads_(ObjectCount) CONST D3DKMT_HANDLE *ObjectHandles,
    _In_reads_(ObjectCount) CONST UINT64 *FenceValues,
    _In_ ULONG ObjectCount,
    _In_opt_ HANDLE AsyncEventHandle,
    _In_ BOOLEAN WaitAny,
    _In_ KPROCESSOR_MODE WaitMode);

NTSTATUS
NTAPI
DxgkSyncObjectReferenceUpdateFence(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ BOOLEAN Wait,
    _Outptr_ PVOID *Object);

VOID
NTAPI
DxgkSyncObjectDereferenceUpdateFence(
    _In_ PVOID Object);

NTSTATUS
NTAPI
DxgkSyncObjectSignalUpdateFence(
    _In_ PVOID Object,
    _In_ UINT64 FenceValue);

NTSTATUS
NTAPI
DxgkSyncObjectArmFenceWait(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PVOID Object,
    _In_ UINT64 FenceValue,
    _Out_ PDXGKRNL_FENCE_WAIT Wait,
    _In_ PDXGK_SYNC_WAIT_CORE_COMPLETION CompletionRoutine,
    _In_opt_ PVOID CompletionContext,
    _Out_ PBOOLEAN Reached);

VOID
DxgkGpuVaUpdateQueueInitialize(
    _Out_ PDXGKRNL_GPUVA_UPDATE_QUEUE Queue);

NTSTATUS
DxgkGpuVaSubmitUpdate(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ PDXGKRNL_CONTEXT Context,
    _In_ D3DKMT_HANDLE hFenceObject,
    _In_ UINT64 FenceValue,
    _In_ BOOLEAN DoNotWait,
    _In_reads_(NumOperations) CONST D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION *Operations,
    _In_ UINT NumOperations,
    _In_ KPROCESSOR_MODE WaitMode);

VOID
NTAPI
DxgkSyncObjectCancelDeviceWaits(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ NTSTATUS Status,
    _In_ BOOLEAN ShutDown);

NTSTATUS
NTAPI
DxgkSyncObjectGpuRetireSignal(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 FenceValue);

NTSTATUS
NTAPI
DxgkSyncObjectReferenceTrackedSignal(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ PDXGKRNL_DEVICE Device,
    _Outptr_ PVOID *Reference);

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
NTSTATUS
NTAPI
DxgkSyncObjectQueryTrackedSignalAddress(
    _In_ PVOID Reference,
    _In_ PDXGKRNL_DEVICE Device,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *GpuVa);

NTSTATUS
NTAPI
DxgkSyncObjectDuplicateTrackedSignal(
    _In_ PVOID Reference,
    _In_ PDXGKRNL_DEVICE Device,
    _Outptr_ PVOID *DuplicateReference);

_IRQL_requires_max_(DISPATCH_LEVEL)
NTSTATUS
DxgkSyncNotifyMonitoredFence(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG NodeOrdinal,
    _In_ ULONG EngineOrdinal);
#endif

VOID
NTAPI
DxgkSyncObjectReleaseTrackedSignal(
    _In_opt_ PVOID Reference,
    _In_ BOOLEAN Completed,
    _In_ UINT64 FenceValue);

VOID
NTAPI
DxgkSyncObjectPublishTrackedSignal(
    _In_opt_ PVOID Reference,
    _In_ UINT64 FenceValue);

NTSTATUS
NTAPI
DxgkSyncObjectCpuWait(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 FenceValue,
    _In_ BOOLEAN NonBlocking);

NTSTATUS
NTAPI
DxgkSyncObjectAttachMonitoredPage(
    _In_ D3DKMT_HANDLE hSyncObject,
    _In_ UINT64 InitialFenceValue,
    _In_ D3DDDI_SYNCHRONIZATIONOBJECT_FLAGS Flags,
    _Out_ PVOID *UserVa,
    _Out_opt_ D3DGPU_VIRTUAL_ADDRESS *GpuVa);

VOID
DxgkSyncDetachProcessFenceStorage(
    _In_ PDXGKRNL_PROCESS Process);

VOID
NTAPI
DxgkTdrResetAdapterSynchronizationObjects(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
NTAPI
DxgkTdrResetDeviceSynchronizationObjects(
    _In_ PDXGKRNL_DEVICE Device);

VOID
DxgkpArmTdrDdiDeadline(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkpDisarmTdrDdiDeadline(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkpRequestAdapterTimeoutRecovery(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkTdrIsTestMode(VOID);

NTSTATUS
DxgkTdrDebugControl(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ UINT Control);

VOID
NTAPI
DxgkCleanupDeviceSynchronizationObjects(
    _In_ PDXGKRNL_DEVICE Device);

/* ========================================================================
 * Function prototypes — vidpn.c  (VidPN topology management)
 * ====================================================================== */

/*
 * VidPN lifecycle — called from adapter.c at StartDevice / StopDevice time.
 */
NTSTATUS
DxgkVidPnCreateForAdapter(
    _In_  PDXGKRNL_ADAPTER  Adapter,
    _Out_ D3DKMDT_HVIDPN   *phVidPn);

NTSTATUS
DxgkVidPnClone(
    _In_  D3DKMDT_HVIDPN  hSourceVidPn,
    _Out_ D3DKMDT_HVIDPN *phClonedVidPn);

BOOLEAN
DxgkVidPnReference(
    _In_ D3DKMDT_HVIDPN hVidPn);

VOID
DxgkVidPnDestroy(
    _In_ D3DKMDT_HVIDPN hVidPn);

VOID
DxgkVidPnPublishVsyncTargetMap(
    _Inout_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ D3DKMDT_HVIDPN hVidPn);

ULONG
DxgkVidPnVsyncSourceFromTarget(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId);

NTSTATUS
DxgkVidPnRebuildForHotPlug(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkVidPnQueueHotPlugRebuild(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkVidPnHasHotPlugWork(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkVidPnQueueConnectionChangeDrain(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVidPnRefreshConnectedChildEdids(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVidPnQueryFirmwareTiming(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn);

/* adapter.c: IRP_MN_QUERY_INTERFACE offered to DxgkDdiQueryInterface. */
NTSTATUS
DxgkpMiniportQueryInterface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG DeviceUid,
    _In_ PIO_STACK_LOCATION Stack);

/* d3dkmt.c: stored gamma for a source, as the path of a VidPN being committed
 * should carry it. */
VOID
DxgkpLoadSourceGamma(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _Out_ D3DKMDT_GAMMA_RAMP *GammaRamp);

/* acpievent.c */
VOID
DxgkAcpiEventsStart(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkAcpiEventsStop(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkpChildFollowDisplayState(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDEVICE_OBJECT Monitor);

/* adapter.c: IRP_MN_QUERY_INTERFACE to the top of the adapter's stack. */
NTSTATUS
DxgkpQueryPdoInterface(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ const GUID *InterfaceType,
    _In_ USHORT Size,
    _In_ USHORT Version,
    _Out_writes_bytes_(Size) PINTERFACE Interface);

VOID
DxgkVidPnInitializeHotPlugWorker(
    _In_ PDXGKRNL_ADAPTER Adapter);

/*
 * DxgkCbQueryVidPnInterface — DXGK_INTERFACE callback at offset 0x90.
 */
NTSTATUS
APIENTRY
DxgkCbQueryVidPnInterface(
    IN_CONST_D3DKMDT_HVIDPN hVidPn,
    IN_CONST_DXGK_VIDPN_INTERFACE_VERSION VidPnInterfaceVersion,
    DEREF_OUT_CONST_PPDXGK_VIDPN_INTERFACE ppVidPnInterface);

/*
 * DxgkCbQueryMonitorInterface — DXGK_INTERFACE callback at offset 0x98.
 */
NTSTATUS
APIENTRY
DxgkCbQueryMonitorInterface(
    IN_CONST_HANDLE hAdapter,
    IN_CONST_DXGK_MONITOR_INTERFACE_VERSION MonitorInterfaceVersion,
    DEREF_OUT_CONST_PPDXGK_MONITOR_INTERFACE ppMonitorInterface);

/*
 * D3DKMT stubs.
 */
NTSTATUS
NTAPI
DxgkSetDisplayMode(
    _In_ D3DKMT_SETDISPLAYMODE *pSetDisplayMode);

NTSTATUS
NTAPI
DxgkGetSharedPrimaryHandle(
    _Inout_ D3DKMT_GETSHAREDPRIMARYHANDLE *pGetSharedPrimaryHandle);

NTSTATUS
NTAPI
DxgkGetShadowSurface(
    _Inout_ DXGKMT_GETSHADOWSURFACE *pGetShadowSurface);

BOOLEAN
DxgkAdapterHasUserModeDriver(
    _In_ PDXGKRNL_ADAPTER Adapter);

PDXGKRNL_ADAPTER
DxgkReferenceBasicRender(
    _In_ const LUID *DisplayLuid);

NTSTATUS
DxgkReferenceRenderPartner(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ BOOLEAN Create,
    _Out_ PDXGKRNL_DEVICE *Partner);

BOOLEAN
DxgkIsDisplayAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkDisplayMapsDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDisplayDetachDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayAbortDetach(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkIsDisplayBridgeDevice(
    _In_opt_ PDEVICE_OBJECT DeviceObject);

NTSTATUS
DxgkCreateRedirectionSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _Inout_ struct _DXGK_REDIRECTION_SURFACE_CREATE *Create);

NTSTATUS
DxgkCreateCaptureSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device,
    _Inout_ struct _DXGK_REDIRECTION_SURFACE_CREATE *Create);

/* Adapter device cleanup owns the resources; discard only the cache record. */
VOID DxgkpForgetCddCapture(_In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDestroyRedirectionSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ CONST struct _DXGK_REDIRECTION_SURFACE_DESTROY *Destroy);

VOID
DxgkRedirectionInitialize(VOID);

#define IOCTL_DXGK_WIN32K_HANDOVER CTL_CODE(FILE_DEVICE_VIDEO, 0x815, METHOD_NEITHER, FILE_READ_ACCESS | FILE_WRITE_ACCESS)
#define IOCTL_DXGK_GDI_INIT_WIN32K_CALLBACKS CTL_CODE(FILE_DEVICE_VIDEO, 0x807, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_DXGK_GDI_USE_DEVICE_IN_SESSION CTL_CODE(FILE_DEVICE_VIDEO, 0x80A, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_DXGK_GDI_QUERY_ADAPTER CTL_CODE(FILE_DEVICE_VIDEO, 0x80C, METHOD_NEITHER, FILE_ANY_ACCESS)

/* The answer to the window manager's adapter query on a display device: 32 bytes, output only */
typedef struct _DXGKP_GDI_ADAPTER_ANSWER
{
    ULONG Kind;
    PVOID Adapter;
    LUID AdapterLuid;
    ULONG64 Reserved;
} DXGKP_GDI_ADAPTER_ANSWER, *PDXGKP_GDI_ADAPTER_ANSWER;

C_ASSERT(sizeof(DXGKP_GDI_ADAPTER_ANSWER) == 0x20 || sizeof(PVOID) != 8);
C_ASSERT(FIELD_OFFSET(DXGKP_GDI_ADAPTER_ANSWER, AdapterLuid) == 0x10 || sizeof(PVOID) != 8);

NTSTATUS
DxgkpDispatchWin32kHandOver(
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION Stack);

NTSTATUS
DxgkRegisterWin32kCddInterface(
    _In_ const DXGKRNL_WIN32K_CDD_INTERFACE *Interface);

ULONG_PTR
DxgkDispatchWin32kNtGdi(
    _In_ ULONG NativeOrdinal,
    _In_ ULONG_PTR Argument0,
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4);

NTSTATUS
DxgkAssociateRedirectionSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const struct _DXGK_REDIRECTION_SURFACE_ASSOCIATE *Associate);

NTSTATUS
DxgkSynchronizeRedirectionSurfaces(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ struct _DXGK_REDIRECTION_SURFACES_SYNC *Sync,
    _In_ ULONG BufferLength);

VOID
DxgkPublishRedirectionPresent(
    _Inout_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONG NodeOrdinal,
    _In_ ULONG SubmissionFenceId);

NTSTATUS
DxgkQueryWindowPresentState(_In_ ULONG_PTR WindowHandle);

NTSTATUS
DxgkQueryRedirectedBltClient(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _Out_ RECT *ClientRect);

NTSTATUS
DxgkIssueWindowBltTarget(
    _In_ ULONG_PTR WindowHandle,
    _Out_ PDXGKRNL_WINDOW_BLT_TARGET Target);

VOID
DxgkCancelWindowBltTarget(
    _In_ ULONG_PTR WindowHandle,
    _In_ ULONGLONG UpdateId);

VOID
DxgkRequestCompositionRefresh(VOID);

NTSTATUS
DxgkAdmitRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present);

VOID
DxgkCancelRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present);

NTSTATUS
DxgkCompleteRedirectedBltPresent(
    _In_ const DXGKRNL_REDIRECTED_BLT_PRESENT *Present,
    _In_reads_(DirtyRectCount) const RECT *DirtyRects,
    _In_ UINT DirtyRectCount,
    _In_opt_ PDXGKRNL_CONTEXT Context);

NTSTATUS
NTAPI
DxgkQueryResourceInfo(
    _Inout_ D3DKMT_QUERYRESOURCEINFO *pQueryResourceInfo);

NTSTATUS
DxgkOpenResourceOnDevice(
    _Inout_ D3DKMT_OPENRESOURCE *pOpenResource,
    _In_ BOOLEAN AllowRenderPartner);

NTSTATUS
NTAPI
DxgkOpenResource(
    _Inout_ D3DKMT_OPENRESOURCE *pOpenResource);

VOID
DxgkDestroySharedPrimary(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkpDestroyRetiredShadowLocked(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
NTAPI
DxgkGetDisplayModeList(
    _Inout_ D3DKMT_GETDISPLAYMODELIST *pGetDisplayModeList);

NTSTATUS
DxgkVidPnQueryCurrentDisplayMode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ D3DKMT_CURRENTDISPLAYMODE *CurrentMode);

BOOLEAN
DxgkVidPnQueryMonitorPreferredMode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_ PULONG Width,
    _Out_ PULONG Height,
    _Out_ PULONG RefreshRate);

NTSTATUS
NTAPI
DxgkSetVidPnSourceOwner(
    _In_ D3DKMT_SETVIDPNSOURCEOWNER *pSetVidPnSourceOwner);

NTSTATUS
NTAPI
DxgkCheckVidPnExclusiveOwnership(
    _In_ CONST D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP *pCheckVidPnExclusiveOwnership);

BOOLEAN
NTAPI
DxgkVidPnAnySourceExclusivelyOwned(VOID);

/* ========================================================================
 * Function prototypes — display.c  (WDDM ↔ win32k display bridge)
 * ====================================================================== */

/*
 * DxgkDisplayRegister
 *
 * Creates \Device\Video0 and populates DEVICEMAP\VIDEO registry entries
 * so that win32k can discover the WDDM adapter.  Called from
 * DxgkAdapterStart after the miniport has been successfully started.
 */
NTSTATUS
DxgkDisplayRegister(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDisplayEstablishInitialMode(
    _In_ PDXGKRNL_ADAPTER Adapter);

/*
 * DxgkDisplayUnregister
 *
 * Tears down \Device\Video0 and cleans up.
 * Called from DxgkAdapterStop / DxgkAdapterRemove.
 */
VOID
DxgkDisplayUnregister(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayInitializeGlobals(VOID);

VOID
DxgkDisplayRegisterSourceDisplays(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayUnregisterSourceDisplays(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDisplayResolveVideoDevice(
    _In_ PCUNICODE_STRING DeviceName,
    _Out_ PDXGKRNL_ADAPTER *Adapter,
    _Out_ D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceId);

NTSTATUS
DxgkDisplayResolveDeviceObject(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Outptr_ PDXGKRNL_ADAPTER *Adapter,
    _Out_ D3DDDI_VIDEO_PRESENT_SOURCE_ID *SourceId);

NTSTATUS
DxgkDisplayCopyTargetEdid(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_writes_bytes_opt_(BufferSize) PUCHAR Buffer,
    _In_ ULONG BufferSize,
    _Out_ PULONG EdidSize);

NTSTATUS
DxgkW32kEnumAdapters2(
    _Inout_ D3DKMT_ENUMADAPTERS2 *Enum,
    _In_ KPROCESSOR_MODE BufferMode);

NTSTATUS
NTAPI
DxgkCloseAdapter(
    _In_ CONST D3DKMT_CLOSEADAPTER *pCloseAdapter);

NTSTATUS
DxgkW32kPollDisplayChildren(
    _In_ CONST D3DKMT_POLLDISPLAYCHILDREN *Poll);

NTSTATUS
DxgkW32kRegisterDwmProcess(VOID);

BOOLEAN
DxgkW32kIsDwmProcess(
    _In_ PEPROCESS Process);

NTSTATUS
DxgkW32kGetSharedResourceAdapterLuid(
    _Inout_ D3DKMT_GETSHAREDRESOURCEADAPTERLUID *Query);

BOOLEAN
DxgkDisplayBeginRemove(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplaySetRemovePending(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN RemovePending);

/*
 * Display dispatch helpers — called from dxgkrnl dispatch routines
 * to route IRPs targeting \Device\Video0 to the display handler.
 * Return TRUE if the IRP was handled, with the status it completed with.
 */
BOOLEAN
DxgkDisplayDispatchIoctl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp,
    _Out_ PNTSTATUS     Status);

BOOLEAN
DxgkDisplayDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp,
    _Out_ PNTSTATUS     Status);

BOOLEAN
DxgkDisplayDispatchClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp,
    _Out_ PNTSTATUS     Status);

BOOLEAN
DxgkDisplayDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp,
    _Out_ PNTSTATUS     Status);

VOID
DxgkDisplaySetLinkFailed(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ BOOLEAN Failed);

/* After a wake, how often a step without memory is tried again */
#define DXGKP_RESTORE_RETRIES 10
#define DXGKP_RESTORE_RETRY_MS 10
#define DXGKP_RECOVERY_TRIES 10
#define DXGKP_RECOVERY_FIRST_MS 100

VOID
DxgkRepaintLostDisplay(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayMarkLinksLost(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDisplayCommitVidPn(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkpIsRemoteDisplayAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkpDisplayPublishInitialMode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN RequestedMode);

VOID
DxgkDisplayNotifyMonitorEvent(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkDisplayNotifyDisplaysAdded(
    _In_ PDXGKRNL_ADAPTER DesktopAdapter);

VOID
DxgkDisplayNotifyWin32kSessions(VOID);

VOID
DxgkDisplayLoadOutputOrders(
    _Inout_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplaySaveOutputOrders(
    _Inout_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayRequestDesktopFrame(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayRepaintDesktop(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkDisplayWin32kProcessCleanup(
    _In_ PEPROCESS Process);

typedef struct _DXGK_WIN32K_ATTACHMENT
{
    KAPC_STATE ApcState;
    PEPROCESS Process;
    PVOID Binding;
    BOOLEAN Attached;
} DXGK_WIN32K_ATTACHMENT, *PDXGK_WIN32K_ATTACHMENT;

BOOLEAN
DxgkDisplayAttachWin32kSession(
    _In_ ULONG SessionId,
    _Out_ PDXGK_WIN32K_ATTACHMENT Attachment);

VOID
DxgkDisplayDetachWin32kSession(
    _Inout_ PDXGK_WIN32K_ATTACHMENT Attachment);

VOID
DxgkDisplayPresentBootScreen(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkPresentScanOutSourcePrimary(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKVMM_ALLOCATION Allocation,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG Width,
    _In_ ULONG Height);

ULONG
DxgkVidPnGetSourceOrientation(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

BOOLEAN
DxgkVidPnGetSourceDesktopSize(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PULONG Width,
    _Out_ PULONG Height);

VOID
DxgkpSyncSourcePrimariesLocked(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkVidPnResolveTargetForSource(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ D3DDDI_VIDEO_PRESENT_TARGET_ID *VidPnTargetId);

typedef struct _DXGKP_DISPLAY_COMMIT_RESULT
{
    ULONG CommittedWidth;
    ULONG CommittedHeight;
    BOOLEAN VidPnCommitted;
    BOOLEAN HeadlessDesktop;
} DXGKP_DISPLAY_COMMIT_RESULT, *PDXGKP_DISPLAY_COMMIT_RESULT;

NTSTATUS
DxgkpDisplayCommitVidPnCandidate(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result);

NTSTATUS
DxgkpDisplayCommitVidPnCandidateWithTarget(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_opt_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *RequestedTarget,
    _Out_ PDXGKP_DISPLAY_COMMIT_RESULT Result);

BOOLEAN
DxgkpDisplayCommitSwitchesPrimary(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkVidPnQueryVideoModes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_writes_opt_(Capacity) struct _VIDEO_MODE_INFORMATION *Modes,
    _In_ ULONG Capacity,
    _Out_ PULONG Count,
    _In_ BOOLEAN CurrentOnly);

NTSTATUS
DxgkVidPnSetVideoMode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ ULONG ModeIndex);

VOID
DxgkVidPnDestroyDisplayModeCache(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVidPnForgetDesktopModes(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkVidPnKeepOffDesktopModes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkVidPnForgetOffDesktopModes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

BOOLEAN
DxgkVidPnListsOffDesktopModes(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

NTSTATUS
DxgkpDisplayCommitVidPnWhileSharedPrimaryLocked(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkpEnsureSharedDisplaySurfaces(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkpStartPresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkpStopPresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkpParkPresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkpResumePresentTimer(
    _In_ PDXGKRNL_ADAPTER Adapter);

/* ========================================================================
 * Function prototypes — present.c  (swap chain / present infrastructure)
 * ====================================================================== */

/*
 * DxgkPresentInit / DxgkPresentTeardown
 *
 * Per-adapter present queue lifecycle.  Called from DxgkAdapterStart /
 * DxgkAdapterStop in adapter.c.  present.h has the full queue structures;
 * these two are the only entry points visible to adapter.c.
 */
NTSTATUS
DxgkPresentInit(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPresentTeardown(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkPresentTryBeginStop(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDisplayPresentRect(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ const RECT *DirtyRect);

struct _DWM_MOVE_RECT;
NTSTATUS
DxgkDisplayPresentCrossAdapter(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ PVOID Source,
    _In_ ULONG SourcePitch,
    _In_ SIZE_T SourceSize,
    _In_reads_opt_(RectCount) const RECT *Rects,
    _In_ ULONG RectCount,
    _In_reads_(MoveCount) const struct _DWM_MOVE_RECT *Moves,
    _In_ ULONG MoveCount,
    _In_ ULONG64 CompositorGeneration);

NTSTATUS
DxgkPresentQueryVidPnSourceStats(
    _In_  PDXGKRNL_ADAPTER               Adapter,
    _In_  D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _Out_ PULONG                         Frame,
    _Out_ PULONG                         QueuedPresent);

LONG
DxgkPresentGetSourceEpoch(
    _In_ PDXGKRNL_ADAPTER               Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkPresentAccountFrame(
    _In_ PDXGKRNL_ADAPTER               Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ LONG                           Epoch);

LONG
DxgkPresentGetFrameCount(
    _In_ PDXGKRNL_ADAPTER               Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

BOOLEAN
DxgkPresentDeferVisibility(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkPresentHideSource(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

VOID
DxgkPresentSetVisibilityIfDeferred(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId,
    _In_ LONG Epoch);

VOID
DxgkPresentBeginStop(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPresentResume(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkTakeTrackedSurface(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

VOID
DxgkPresentSubmissionsOpened(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPresentBeginReset(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPresentCompleteReset(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPresentNotifyDeviceRemoved(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPresentCancelDevice(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device);

VOID
DxgkPresentCancelContext(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_CONTEXT Context);

VOID
DxgkPresentCancelAllStopped(
    _In_ PDXGKRNL_ADAPTER Adapter);

/* ========================================================================
 * Function prototypes — d3dkmt.c  (D3DKMT IOCTL dispatch table)
 * ====================================================================== */
/* sharedpower.c */
VOID DxgkpSharedPowerRegisterInterface(_In_ PDXGKRNL_ADAPTER Adapter);
VOID DxgkpSharedPowerArmInterfaceLocked(_In_ PDXGKRNL_ADAPTER Adapter);
VOID DxgkpSharedPowerEnableInterface(_In_ PDXGKRNL_ADAPTER Adapter);
VOID DxgkpSharedPowerShutdown(_In_ PDXGKRNL_ADAPTER Adapter);
VOID DxgkpSharedPowerNotifyFState(_In_ PDXGKRNL_ADAPTER Adapter, _In_ ULONG Component,
                                  _In_ ULONG FState, _In_ BOOLEAN PreNotification);
NTSTATUS DxgkpSharedPowerRegister(_In_ PDXGKRNL_ADAPTER Adapter, _Inout_ PIRP Irp);


NTSTATUS
NTAPI
DxgkDispatchDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp);

NTSTATUS
NTAPI
DxgkDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp);

NTSTATUS
NTAPI
DxgkDispatchClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP           Irp);

/*
 * D3DKMT entry points — adapter discovery and information.
 *
 * DxgkEnumAdapters, DxgkEnumAdapters2, DxgkOpenAdapterFromLuid,
 * DxgkCloseAdapter, and DxgkQueryAdapterInfo are implemented in d3dkmt.c
 * and called only from the IOCTL dispatch handler in the same file.
 * Their prototypes use types from d3dkmt.h (which provides Win8+ D3DKMT
 * types that are not available at the Vista interface version set globally)
 * and are therefore declared in d3dkmt.h / d3dkmt.c rather than here.
 */

/*
 * DxgkLookupAdapterByHandle
 *
 * Decode a D3DKMT_HANDLE and validate it against the global adapter list.
 * Returns the DXGKRNL_ADAPTER pointer if the handle is valid and the
 * adapter is in DxgkAdapterStateStarted; NULL otherwise.
 *
 * Used by vidpn.c (DxgkGetDisplayModeList) and other modules that need
 * to resolve user-mode adapter handles.
 */
PDXGKRNL_ADAPTER
DxgkLookupAdapterByHandle(
    _In_ D3DKMT_HANDLE Handle);

PDXGKRNL_DEVICE
DxgkLookupDeviceByHandle(
    _In_ D3DKMT_HANDLE      Handle,
    _Out_opt_ PDXGKRNL_ADAPTER *OutAdapter);

ULONG
NTAPI
DxgkAllocateSubmissionFenceId(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
NTAPI
DxgkReturnSubmissionFenceId(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG FenceId);

BOOLEAN
NTAPI
DxgkReserveSubmissionFenceIdentity(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG NodeOrdinal,
    _In_ ULONG SubmissionFenceId,
    _Out_ PULONG FenceIdentityEpoch);

VOID NTAPI DxgkPublishSubmittedFence(_In_ PDXGKRNL_ADAPTER Adapter, _In_ ULONG NodeOrdinal, _In_ ULONG SubmissionFenceId);
BOOLEAN NTAPI DxgkIsSubmittedFenceIdentity(_In_ PDXGKRNL_ADAPTER Adapter, _In_ ULONG NodeOrdinal, _In_ ULONG SubmissionFenceId);
VOID NTAPI DxgkReleaseSubmittedFenceIdentity(_In_ PDXGKRNL_ADAPTER Adapter, _In_ ULONG NodeOrdinal, _In_ ULONG SubmissionFenceId, _In_ ULONG FenceIdentityEpoch);
VOID NTAPI DxgkResetSubmittedFenceIdentities(_In_ PDXGKRNL_ADAPTER Adapter);
NTSTATUS NTAPI DxgkNotifySubmissionFenceCompletion(_In_ PDXGKRNL_ADAPTER Adapter, _In_ ULONG NodeOrdinal, _In_ ULONG FenceId, _In_ BOOLEAN Preempted, _Out_ DXGMMS2_FENCE_SNAPSHOT_V1 *Snapshot);
VOID NTAPI DxgkNotifySubmissionFenceTermination(_In_ PDXGKRNL_ADAPTER Adapter, _In_ ULONG NodeOrdinal, _In_ ULONG FenceId);
VOID NTAPI DxgkDrainVidSchCallbacks(_In_ PDXGKRNL_ADAPTER Adapter);

/* Teardown-path wait: sleep (1 ms) until a worker-busy flag clears.
 * PASSIVE_LEVEL only. */
FORCEINLINE
VOID
DxgkpWaitForFlagClear(
    _In_ volatile LONG *Flag)
{
    while (InterlockedCompareExchange((volatile LONG *)Flag, 0, 0) != 0)
    {
        LARGE_INTEGER Delay;
        Delay.QuadPart = -10000; /* 1 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
}

/* Tracker reservation arguments: zero-init, then set what applies.
 * DmaBuffer is mandatory; tracked submits stamp the fence after this. */
typedef struct _DXGKRNL_TRACK_DMA_ARGS
{
    ULONG                           SubmissionFenceId;
    ULONG                           NodeOrdinal;
    ULONG                           EngineOrdinal;
    D3DKMT_HANDLE                   hSignalSyncObject;
    ULONG64                         SignalFenceValue;
    PDXGKRNL_DEVICE                 SignalDevice;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    /* Borrowed pre-reference while an op16 signal is built. */
    PVOID                           SignalSyncObjectReference;
    BOOLEAN                         SignalWrittenByGpu;
#endif
    ULONG64                         PresentId;
    D3DDDI_FLIPINTERVAL_TYPE          FlipInterval;
    PDXGKRNL_DMA_BUFFER             DmaBuffer;
    PDXGKRNL_DEVICE                 Device;
    BOOLEAN                         MemoryWork;
    BOOLEAN                         EnforceSubmissionQuota;
    BOOLEAN                         QueuedPresent;
    struct _DXGK_PRESENT_DISPATCH   *PresentDispatch;
    PDXGKRNL_DEVICE_WORK            DeviceWork;
    PDXGKRNL_CONTEXT                Context;
    PDXGKVMM_ALLOCATION             SourceAllocation;
    PDXGKVMM_ALLOCATION             RefreshAllocation;
    PDXGKVMM_ALLOCATION             SourceOpenBindingReference;
    PDXGKVMM_ALLOCATION             DestinationOpenBindingReference;
    HANDLE                          SourceAllocationHandle;
    HANDLE                          RefreshAllocationHandle;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  RefreshVidPnSourceId;
    ULONG_PTR                       ScanoutWindow;
    ULONG64                         CompositorGeneration;
    BOOLEAN                         CddPresent;
    const RECT                     *RefreshDstRect;
    ULONG64                         SharedSurfaceGeneration;
    BOOLEAN                         SourceIsSharedPrimary;
    BOOLEAN                         SourceIsSharedShadow;
    BOOLEAN                         RefreshIsSharedPrimary;
    BOOLEAN                         ProgramSourceScanoutOnRetire;
    BOOLEAN                         HoldSharedSurfaceRundown;
    ULONG                           SourceWidth;
    ULONG                           SourceHeight;
    ULONG                           SourcePitch;
    ULONG                           RefreshWidth;
    ULONG                           RefreshHeight;
    PDXGKVMM_ALLOCATION const      *PresentBindingReferences;
    UINT                            PresentBindingReferenceCount;
    PDXGKVMM_ALLOCATION const      *OpenBindingReferences;
    UINT                            OpenBindingReferenceCount;
    PDXGKVMM_ALLOCATION const      *AllocationReferences;
    UINT                            AllocationReferenceCount;
    const BOOLEAN                  *AllocationCpuDirty;
    const BOOLEAN                  *AllocationWriteOperations;
    PDXGKVMM_ALLOCATION const      *LifetimeAllocationReferences;
    UINT                            LifetimeAllocationReferenceCount;
} DXGKRNL_TRACK_DMA_ARGS, *PDXGKRNL_TRACK_DMA_ARGS;

/* ========================================================================
 * Paging-operation state machine (paging.c)
 * ====================================================================== */

typedef enum _DXGKRNL_PAGING_OP_TYPE
{
    DxgkPagingOpNone = 0,
    DxgkPagingOpTransfer,
    DxgkPagingOpFill,
    DxgkPagingOpDiscardContent,
    DxgkPagingOpMapAperture,
    DxgkPagingOpUnmapAperture,
    DxgkPagingOpInitContextResource,
    DxgkPagingOpUpdatePageTable,
    DxgkPagingOpFlushTlb,
    DxgkPagingOpNotifyResidency,
    DxgkPagingOpUpdateContextAllocation,
    DxgkPagingOpTransferVirtual,
    DxgkPagingOpFillVirtual
} DXGKRNL_PAGING_OP_TYPE;

typedef struct _DXGKRNL_PAGING_OP
{
    DXGKRNL_PAGING_OP_TYPE      Type;
    ULONG                       NodeOrdinal;
    ULONG                       EngineOrdinal;
    HANDLE                      hMiniportDevice;
    HANDLE                      hMiniportAllocation;
    HANDLE                      hContextAllocation;
    HANDLE                      hMiniportProcess;

    /* Transfer / fill / discard placement. A zero SegmentId names the MDL. */
    ULONG                       SourceSegmentId;
    LARGE_INTEGER               SourceSegmentAddress;
    PMDL                        SourceMdl;
    ULONG                       DestinationSegmentId;
    LARGE_INTEGER               DestinationSegmentAddress;
    PMDL                        DestinationMdl;
    ULONG                       TransferOffset;
    SIZE_T                      TransferSize;
    ULONG                       MdlOffset;
    ULONG                       FillPattern;
    SIZE_T                      FillSize;
    BOOLEAN                     AllocationIsIdle;
    /* A transfer op is one sub-transfer of an allocation; zero for both
     * means the whole allocation (TransferStart and TransferEnd). */
    BOOLEAN                     ContinuesTransfer;      /* not the first */
    BOOLEAN                     TransferContinues;      /* not the last */
    /* Layout conversion for a swizzled allocation's transfer. */
    BOOLEAN                     Swizzle;
    BOOLEAN                     Unswizzle;
    /* Virtual transfer / fill in the paging process (GpuMmu): scratch
     * addresses of both sides, the leaf tables mapping them, and the
     * direction.  AllocationOffsetInBytes and TransferSize / FillSize /
     * FillPattern are shared with the other operations. */
    D3DGPU_VIRTUAL_ADDRESS      SourceVirtualAddress;
    D3DGPU_VIRTUAL_ADDRESS      SourcePageTableVa;
    D3DGPU_VIRTUAL_ADDRESS      DestinationPageTableVa;
    ULONG                       TransferDirection;      /* DXGK_MEMORY_TRANSFER_DIRECTION */
    BOOLEAN                     Source64KBPages;
    BOOLEAN                     Destination64KBPages;
    /* The allocation a transfer or discard moves: a build the miniport
     * refuses with STATUS_GRAPHICS_ALLOCATION_BUSY is retried once it is
     * idle.  Without it that status fails the operation. */
    PDXGKVMM_ALLOCATION         Allocation;

    /* Aperture map/unmap. */
    SIZE_T                      OffsetInPages;
    SIZE_T                      NumberOfPages;
    PHYSICAL_ADDRESS            DummyPage;

    /* Context-allocation initialization. */
    PVOID                       DestinationVirtualAddress;
    D3DGPU_VIRTUAL_ADDRESS      DestinationGpuVirtualAddress;

    /* Page-table update and TLB maintenance. */
    ULONG                       PageTableLevel;
    DXGK_PAGETABLEUPDATEADDRESS PageTableAddress;
    DXGK_PTE                   *PageTableEntries;
    DXGK_PTE                   *PageTableEntries64KB;
    ULONG                       StartIndex;
    ULONG                       NumPageTableEntries;
    ULONG64                     AllocationOffsetInBytes;
    DXGK_PAGETABLEUPDATEMODE    UpdateMode;
    BOOLEAN                     Repeat;
    BOOLEAN                     InitialUpdate;
    BOOLEAN                     Use64KBPages;
    D3DGPU_PHYSICAL_ADDRESS     RootPageTableAddress;
    D3DGPU_VIRTUAL_ADDRESS      StartVirtualAddress;
    D3DGPU_VIRTUAL_ADDRESS      EndVirtualAddress;

    /* Residency notification. */
    D3DGPU_PHYSICAL_ADDRESS     NotifyPhysicalAddress;
    BOOLEAN                     NotifyResident;
    /* UpdateContextAllocation: the context allocation's GPU VA + size and
     * the miniport's private update data. */
    D3DGPU_VIRTUAL_ADDRESS      ContextGpuVirtualAddress;
    ULONGLONG                   ContextAllocationSize;
    PVOID                       PrivateDriverData;
    ULONG                       PrivateDriverDataSize;
    /* UpdatePageTable: the UMD's driver-specific protection for the span. */
    UINT64                      DriverProtection;
} DXGKRNL_PAGING_OP, *PDXGKRNL_PAGING_OP;

BOOLEAN
DxgkPagingOperationSupported(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGKRNL_PAGING_OP_TYPE Type);

ULONG
DxgkpPagingNode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG RequestedNode);

NTSTATUS
DxgkPagingExecuteBatch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_reads_(OperationCount) CONST DXGKRNL_PAGING_OP *Operations,
    _In_ ULONG OperationCount,
    _In_reads_opt_(LifetimeAllocationReferenceCount)
        PDXGKVMM_ALLOCATION const *LifetimeAllocationReferences,
    _In_ UINT LifetimeAllocationReferenceCount,
    _In_ D3DKMT_HANDLE hSignalSyncObject,
    _In_ ULONG64 SignalFenceValue,
    _In_opt_ PDXGKRNL_DEVICE SignalDevice,
    _Out_opt_ PULONG OutPagingFenceId,
    _Out_opt_ PBOOLEAN OutQueued);

NTSTATUS
DxgkPagingExecute(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ CONST DXGKRNL_PAGING_OP *Op,
    _In_ D3DKMT_HANDLE hSignalSyncObject,
    _In_ ULONG64 SignalFenceValue,
    _Out_opt_ PULONG OutPagingFenceId);

NTSTATUS
DxgkGpuVaFlushPageTableUpdates(
    _In_ PDXGKRNL_PROCESS Process);

/* A paging queue fence value the flush may issue instead of waiting for the GPU. */
typedef struct _DXGK_GPUVA_FLUSH_SIGNAL
{
    PDXGKRNL_DEVICE Device;
    D3DKMT_HANDLE SyncObject;
    volatile LONG64 *Counter;
    ULONGLONG FenceValue;
} DXGK_GPUVA_FLUSH_SIGNAL, *PDXGK_GPUVA_FLUSH_SIGNAL;

NTSTATUS
DxgkGpuVaQueuePageTableUpdates(
    _In_ PDXGKRNL_PROCESS Process,
    _Inout_ PDXGK_GPUVA_FLUSH_SIGNAL Signal);

NTSTATUS
DxgkGpuVaFlushPageTableUpdatesForDevice(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_DEVICE Device);

/* For a worker a reset drains: STATUS_DELETE_PENDING while the reset owns KMD admission. */
NTSTATUS
DxgkGpuVaFlushPageTableUpdatesForDeviceNoResetWait(
    _In_ PDXGKRNL_PROCESS Process,
    _In_ PDXGKRNL_DEVICE Device);

BOOLEAN
DxgkGpuVaWaitForKmdResetBoundary(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE SubmissionDevice);

BOOLEAN
DxgkBeginKmdTransactionAcrossReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device);

BOOLEAN
DxgkAcquireMiniportCallbackAcrossReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device);

BOOLEAN
DxgkWaitOutKmdReset(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device);

/* Scratch mappings in the paging process for virtual paging operations. */
BOOLEAN
DxgkGpuVaPagingScratchAvailable(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkGpuVaMapPagingScratch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_opt_ PMDL Mdl,
    _In_ ULONGLONG Bytes,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutVa,
    _Out_ D3DGPU_VIRTUAL_ADDRESS *OutPageTableVa,
    _Out_ PBOOLEAN Out64KBPages);

VOID
DxgkGpuVaUnmapPagingScratch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DGPU_VIRTUAL_ADDRESS Address);

BOOLEAN
DxgkSyncHasPeriodicFences(VOID);

VOID
DxgkSyncAdvancePeriodicFences(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

_IRQL_requires_max_(DISPATCH_LEVEL)
NTSTATUS
DxgkSyncNotifyPeriodicFence(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID VidPnTargetId,
    _In_ UINT NotificationId);

_IRQL_requires_max_(DISPATCH_LEVEL)
NTSTATUS
DxgkSyncNotifyPeriodicFenceCount(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID VidPnTargetId,
    _In_ UINT NotificationId,
    _In_ UINT64 NotificationCount);

D3DKMT_HANDLE
DxgkSyncObjectQueryShareHandle(
    _In_ D3DKMT_HANDLE hSyncObject);

BOOLEAN
DxgkSyncObjectIsMonitoredFence(
    _In_ D3DKMT_HANDLE hSyncObject);

NTSTATUS
NTAPI
DxgkOpenSynchronizationObject(
    _Inout_ D3DKMT_OPENSYNCHRONIZATIONOBJECT *pData);

NTSTATUS
DxgkContextRenderInitialize(
    _Inout_ PDXGKRNL_CONTEXT Context);

VOID
DxgkContextRenderTeardown(
    _Inout_ PDXGKRNL_CONTEXT Context);

NTSTATUS
DxgkPagingExecuteSynchronous(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ CONST DXGKRNL_PAGING_OP *Op);


NTSTATUS
DxgkPagingInitializeAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPagingReleaseAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkPagingDiscardAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkPagingWaitForFence(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG PagingFenceId,
    _In_ ULONG TimeoutMs);

ULONG
DxgkPagingNewestFinishedFence(
    _In_ PDXGKRNL_ADAPTER Adapter);

BOOLEAN
DxgkPagingFenceCompleted(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG PagingFenceId);

VOID
DxgkPagingBeginPlacement(
    _Inout_ struct _DXGKVMM_ALLOCATION *Allocation,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONG PagingFenceId);

BOOLEAN
DxgkPagingSyncPlacement(
    _Inout_ struct _DXGKVMM_ALLOCATION *Allocation);

VOID
DxgkPagingAbandonPlacement(
    _Inout_ struct _DXGKVMM_ALLOCATION *Allocation);

BOOLEAN
DxgkPagingAllocationReadyForSubmission(
    _In_ struct _DXGKVMM_ALLOCATION *Allocation);

NTSTATUS
DxgkDeviceWorkCreate(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ BOOLEAN MemoryWork,
    _Outptr_ PDXGKRNL_DEVICE_WORK *OutWork);

NTSTATUS
DxgkDeviceWorkActivate(
    _Inout_ PDXGKRNL_DEVICE_WORK Work);

VOID
DxgkDeviceWorkComplete(
    _Inout_opt_ PDXGKRNL_DEVICE_WORK Work);

/* An observer must also retain the owning device until it releases Work. */
VOID DxgkDeviceWorkReference(_Inout_ PDXGKRNL_DEVICE_WORK Work);
VOID DxgkDeviceWorkDereference(_Inout_opt_ PDXGKRNL_DEVICE_WORK Work);
VOID DxgkDeviceWorkCompleteWithStatus(_Inout_opt_ PDXGKRNL_DEVICE_WORK Work,
                                    _In_ NTSTATUS Status);
NTSTATUS DxgkDeviceWorkGetStatus(_In_ PDXGKRNL_DEVICE_WORK Work);
NTSTATUS DxgkDeviceWorkWaitUntil(_Inout_ PDXGKRNL_DEVICE_WORK Work, _In_opt_ PLARGE_INTEGER Deadline);

/* Only for the final execution result of an accepted present, not validation
 * before admission. A NULL Work remains owned by the submitted DMA tracker. */
VOID
DxgkDeviceCompletePresent(
    _In_ PDXGKRNL_DEVICE Device,
    _Inout_opt_ PDXGKRNL_DEVICE_WORK Work,
    _In_ NTSTATUS Status);

VOID
DxgkDeviceWorkDestroy(
    _Inout_opt_ PDXGKRNL_DEVICE_WORK Work);

VOID
DxgkDeviceWorkNotifyStateChange(
    _In_ PDXGKRNL_DEVICE Device);

/* Waits until every submission the device had accepted at the time of the
 * call has completed or the device reached a terminal state.  Later
 * submissions do not extend the wait. */
NTSTATUS
DxgkDeviceWorkWaitForQueued(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ ULONG TimeoutMs);
NTSTATUS
DxgkProcessWaitForQueuedWork(
    _In_ PDXGKRNL_PROCESS ProcessRecord,
    _In_ ULONG TimeoutMs);

/* AdapterMutex is held and the device is off the adapter's list. */
VOID
DxgkQueueDeviceFinisher(
    _Inout_ PDXGKRNL_DEVICE Device);

ULONG
DxgkProcessDeviceCount(
    _In_ PDXGKRNL_PROCESS ProcessRecord);

/* Counts in Pending every marker that is placed; Reached takes it off again. */
VOID
DxgkProcessPlaceWorkMarkers(
    _In_ PDXGKRNL_PROCESS ProcessRecord,
    _Out_writes_(Capacity) PDXGK_DEVICE_WORK_MARKER Markers,
    _In_ ULONG Capacity,
    _In_ PDXGK_DEVICE_WORK_REACHED Reached,
    _In_ PVOID Context,
    _Inout_ volatile LONG *Pending);

VOID
DxgkDeviceBeginDestroy(
    _In_ PDXGKRNL_DEVICE Device);

BOOLEAN
DxgkDeviceMemoryAvailable(
    _In_ PDXGKRNL_DEVICE Device);

VOID
DxgkDeviceSetExecutionState(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DKMT_DEVICEEXECUTION_STATE ExecutionState);

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
VOID
DxgkDeviceCompleteHungRecovery(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device);
#endif

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
BOOLEAN
DxgkDeviceSetDmaFaultExecutionState(
    _In_ PDXGKRNL_DEVICE Device);

BOOLEAN
DxgkDeviceSetPageFaultExecutionState(
    _In_ PDXGKRNL_DEVICE Device);

VOID
DxgkDeviceSetPageFaultState(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ CONST D3DKMT_DEVICEPAGEFAULT_STATE *PageFaultState);

BOOLEAN
DxgkDeviceGetPageFaultState(
    _In_ PDXGKRNL_DEVICE Device,
    _Out_ D3DKMT_DEVICEPAGEFAULT_STATE *PageFaultState);
#endif

VOID
DxgkMarkAdapterDevicesStopped(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
DxgkMarkAdapterDevicesStoppedLocked(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDeviceWaitForIdle(
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
DxgkCreatePagingSystemContext(
    _In_ PDXGKRNL_ADAPTER Adapter);

NTSTATUS
DxgkDestroyPagingSystemContext(
    _In_ PDXGKRNL_ADAPTER Adapter);

#if DBG
VOID
DxgkAssertNoAdapterProcesses(
    _In_ PDXGKRNL_ADAPTER Adapter);
#endif

NTSTATUS
NTAPI
DxgkAllocateDmaBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Capacity,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

NTSTATUS
NTAPI
DxgkAllocateDmaBufferInSegmentSet(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Capacity,
    _In_ ULONG SegmentSet,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

NTSTATUS
NTAPI
DxgkAllocateDmaBufferInSegmentSetWithPrivateData(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Capacity,
    _In_ ULONG SegmentSet,
    _In_ ULONG PrivateDataSize,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

NTSTATUS
DxgkAllocateVirtualDmaBuffer(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ ULONG Capacity,
    _In_ ULONG SegmentSet,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

NTSTATUS
DxgkAllocateVirtualDmaBufferWithPrivateData(
    _In_ PDXGKRNL_DEVICE Device,
    _In_ ULONG Capacity,
    _In_ ULONG SegmentSet,
    _In_ ULONG PrivateDataSize,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

NTSTATUS
NTAPI
DxgkAllocateDmaBufferWithPrivateData(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Capacity,
    _In_ ULONG PrivateDataSize,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

VOID
NTAPI
DxgkFreeDmaBuffer(
    _In_opt_ PDXGKRNL_DMA_BUFFER DmaBuffer);

VOID
DxgkPurgeDmaBufferCacheForDevice(
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
NTAPI
DxgkFlushDmaBufferForSubmission(
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer);

/* The two halves of the flush, for a submitter that must not fail once its work is queued. The description covers the
 * submission range; flushing and releasing it both free it. */
NTSTATUS
NTAPI
DxgkDescribeDmaBufferForFlush(
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer,
    _Outptr_result_maybenull_ PMDL *OutMdl);

VOID
NTAPI
DxgkFlushDescribedDmaBuffer(
    _In_opt_ PMDL Mdl);

VOID
NTAPI
DxgkReleaseDescribedDmaBuffer(
    _In_opt_ PMDL Mdl);

BOOLEAN
DxgkMeasureDmaPrivateData(
    _In_opt_ PVOID PrivateData,
    _In_ ULONG PrivateDataSize,
    _In_opt_ PVOID Next,
    _In_ ULONG NextSize,
    _Out_ PULONG Used);

NTSTATUS
NTAPI
DxgkPrepareTrackedDmaBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ const DXGKRNL_TRACK_DMA_ARGS *Args,
    _Out_ PDXGKRNL_SUBMIT_DMA_BUFFER *OutEntry);

VOID
DxgkStampTrackedDmaBufferReferences(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

VOID
NTAPI
DxgkCommitTrackedDmaBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

VOID
NTAPI
DxgkAdoptTrackedDmaBuffer(
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

/* The scheduler refused an adopted submission: its device work goes back to the submitter. */
VOID
NTAPI
DxgkReturnAdoptedTrackedDmaBufferDeviceWork(
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

NTSTATUS
NTAPI
DxgkActivateTrackedDmaBuffer(
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

VOID
NTAPI
DxgkCancelTrackedDmaBuffer(
    _In_opt_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
BOOLEAN
NTAPI
DxgkFailTrackedDmaBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_SUBMIT_DMA_BUFFER Entry);
#endif

VOID
NTAPI
DxgkRetireCompletedDmaBuffers(
    _In_ PDXGKRNL_ADAPTER Adapter);

VOID
NTAPI
DxgkReleaseTrackedDmaBuffers(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN MiniportCallbacksValid);

VOID
DxgkQueueTrackedWork(
    _Inout_ struct _DXGKRNL_SUBMIT_DMA_BUFFER *Tracker);

VOID
NTAPI
DxgkWaitForSubmitDmaReservations(
    _In_ PDXGKRNL_ADAPTER Adapter);

PDXGKRNL_CONTEXT
DxgkLookupContextByHandle(
    _In_ D3DKMT_HANDLE      Handle,
    _Out_opt_ PDXGKRNL_ADAPTER *OutAdapter,
    _Out_opt_ PDXGKRNL_DEVICE  *OutDevice);

/* ========================================================================
 * Function prototypes — legacy.c  (XDDM coexistence helpers)
 * ====================================================================== */

/*
 * DxgkLegacyDetect
 *
 * Returns TRUE if the adapter was created for an XDDM miniport (i.e.,
 * InitData.Version < DXGKDDI_INTERFACE_VERSION_VISTA).
 */
BOOLEAN
NTAPI
DxgkLegacyDetect(
    _In_ PDXGKRNL_ADAPTER Adapter);

/*
 * DxgkLegacyDetach
 *
 * Tears down an FDO that was mistakenly created for an XDDM miniport.
 * Returns STATUS_NOT_SUPPORTED so PnP retries with the next driver
 * (videoprt.sys).
 */
NTSTATUS
NTAPI
DxgkLegacyDetach(
    _In_ PDEVICE_OBJECT DeviceObject);

/* ========================================================================
 * Function prototypes — debug.c
 * ====================================================================== */

VOID
NTAPI
DxgkDebugInit(VOID);

VOID DxgkDumpRecentKmtIoctls(VOID);
VOID DxgkKmtReportStuckIoctls(_In_ ULONGLONG Now100ns);
BOOLEAN DxgkKmtIoctlsInFlight(VOID);
VOID DxgkKmtInitializeHold(VOID);
VOID DxgkKmtHoldRequests(_In_ PDXGKRNL_ADAPTER Adapter, _In_ BOOLEAN Hold);
VOID DxgkVidMmNoteApertureOp(_In_ PDXGKRNL_ADAPTER Adapter, _In_ BOOLEAN Map, _In_ ULONG SegmentId, _In_ ULONGLONG OffsetInPages, _In_ ULONGLONG Pages, _In_opt_ HANDLE hAllocation, _In_opt_ PVOID Allocation);
VOID DxgkVidMmDumpApertureOps(VOID);
VOID DxgkPagingDumpRecentOps(VOID);
VOID DxgkPagingNoteBuffer(_In_ ULONG Type, _In_ ULONG Node, _In_ ULONG Bytes, _In_reads_bytes_(Bytes) const VOID *Buffer);
VOID DxgkVidMmTagContextAllocation(_In_ HANDLE ContextAllocationHandle, _In_ HANDLE hContext);
VOID DxgkVidMmDumpContextImages(_In_opt_ HANDLE hContext, _In_opt_ HANDLE ContextAllocationHandle, _In_ PCSTR Tag);
VOID DxgkAccountKmtIoctl(_In_ ULONG IoControlCode, _In_ ULONGLONG Elapsed100ns);
VOID DxgkRecordKmtIoctl(_In_ ULONG IoControlCode, _In_ ULONG Operation, _In_ NTSTATUS Status);

/* Diagnostics clock: performance counter expressed in 100 ns units so it can
 * be compared with KeQueryInterruptTime-style values but with sub-microsecond
 * resolution.  Callable at any IRQL. */
FORCEINLINE
ULONGLONG
DxgkDiagNow100ns(VOID)
{
    LARGE_INTEGER Frequency;
    LARGE_INTEGER Counter = KeQueryPerformanceCounter(&Frequency);

    if (Frequency.QuadPart <= 0)
        return KeQueryInterruptTime();
    return (ULONGLONG)((Counter.QuadPart * 10000000LL) / Frequency.QuadPart);
}

VOID DxgkPagingAccountBuild(_In_ struct _DXGKRNL_ADAPTER *Adapter, _In_ const DXGKRNL_PAGING_OP *Op, _In_ ULONG Bytes, _In_ NTSTATUS BuildStatus);
VOID DxgkPagingAccountPacket(_In_ struct _DXGKRNL_ADAPTER *Adapter, _In_ ULONG Type);
VOID DxgkPagingDumpStats(_In_ struct _DXGKRNL_ADAPTER *Adapter);
VOID DxgkGpuVaRecordEvent(_In_ CHAR Op, _In_ ULONGLONG Address, _In_ ULONGLONG Size, _In_ ULONG Handle);
VOID DxgkGpuVaDumpRecentEvents(VOID);
VOID DxgkGpuVaDumpBuffer(_In_opt_ struct _DXGKRNL_PROCESS *Process, _In_ D3DGPU_VIRTUAL_ADDRESS GpuVa, _In_ ULONG Size);
BOOLEAN DxgkGpuVaCopyFromProcess(_In_ struct _DXGKRNL_PROCESS *Process, _In_ D3DGPU_VIRTUAL_ADDRESS Va, _Out_writes_bytes_(Size) PVOID Buffer, _In_ ULONG Size);
VOID DxgkGpuVaDumpProcessRanges(_In_opt_ struct _DXGKRNL_PROCESS *Process);
VOID DxgkVidMmDumpContextAllocations(_In_ PDXGKRNL_ADAPTER Adapter);
BOOLEAN DxgkVidMmApertureWindow(_In_ PDXGKRNL_ADAPTER Adapter, _Out_ PHYSICAL_ADDRESS *CpuBaseForGttZero, _Out_ ULONGLONG *GttBase, _Out_ ULONGLONG *GttSize);
ULONG DxgkVidMmPagingBufferPrivateDataSize(_In_ PDXGKRNL_ADAPTER Adapter);
VOID DxgkGpuVaVerifyProcessTables(_In_ PDXGKRNL_ADAPTER Adapter, _In_opt_ struct _DXGKRNL_PROCESS *Process);
NTSTATUS DxgkGpuVaPlacePendingPageTables(_In_ PDXGKRNL_ADAPTER Adapter, _In_ struct _DXGKRNL_PROCESS *Process, _In_ HANDLE MiniportDeviceHandle);
BOOLEAN DxgkGpuVaCpuUpdatable(_In_opt_ PDXGKRNL_ADAPTER Adapter);
VOID DxgkGpuVaDumpTranslation(_In_ PDXGKRNL_ADAPTER Adapter, _In_opt_ struct _DXGKRNL_PROCESS *Process, _In_ D3DGPU_VIRTUAL_ADDRESS Va);
VOID DxgkGpuVaAuditMappings(_In_ PDXGKRNL_ADAPTER Adapter, _In_opt_ struct _DXGKRNL_PROCESS *Process);

/* Diagnostics: one global event sequence so rings written by different
 * threads and CPUs can be ordered without a shared clock. */
extern volatile LONG64 DxgkDiagGlobalSequence;
FORCEINLINE
LONG64
DxgkDiagSequence(VOID)
{
    return InterlockedIncrement64(&DxgkDiagGlobalSequence);
}

#endif /* _DXGKRNL_PRIVATE_H_ */
#include "keyedmutex.h"
#include "trimnotify.h"
