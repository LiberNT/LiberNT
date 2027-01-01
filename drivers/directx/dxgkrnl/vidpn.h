/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     VidPN (Video Present Network) manager private declarations
 * COPYRIGHT:   Copyright 2024-2026 LiberNT WDDM Team
 *
 * This header declares the internal data structures used by the VidPN
 * manager (vidpn.c).  These are NOT part of the public WDDM DDI; they are
 * internal to dxgkrnl.
 *
 * The VidPN manager implements the following WDDM callback interfaces:
 *   - DxgkCbQueryVidPnInterface   (DXGK_INTERFACE offset 0x90)
 *   - DxgkCbQueryMonitorInterface (DXGK_INTERFACE offset 0x98)
 *
 * These return pointers to static interface tables that the miniport driver
 * uses during IsSupportedVidPn, EnumVidPnCofuncModality, and CommitVidPn.
 *
 * Multi-monitor support
 * ---------------------
 * The VidPN object supports up to DXGKP_MAX_SOURCES VidPN sources (display
 * outputs) and one target per video-output child the miniport declares, plus
 * DXGKP_RUNTIME_TARGET_SLOTS targets reported at run time.  Each
 * source has its own source mode set and each target has its own target
 * mode set and monitor source mode set.  The topology maps sources to
 * targets via paths; one source can drive multiple targets (clone mode).
 */

#pragma once

/* ========================================================================
 * Pool tags for VidPN allocations
 * ====================================================================== */
#define TAG_DXGK_VIDPN      'NVgD'   /* DXGVN - VidPN object             */
#define TAG_DXGK_MODESET    'MSgD'   /* DXGMS - mode set                 */
#define TAG_DXGK_MODE       'OMgD'   /* DXGMO - individual mode entry    */
#define TAG_DXGK_PATH       'HPgD'   /* DXGPH - path info                */

/* ========================================================================
 * Limits
 * ====================================================================== */

/* Maximum modes per target or monitor mode set. */
#define DXGKP_MAX_MODES     256

/* A source mode set holds one entry per resolution and pixel format. */
#define DXGKP_MAX_SOURCE_MODES 1024

/* Maximum VidPN sources (display heads). */
#define DXGKP_MAX_SOURCES   16

/* Target slots a VidPN keeps beyond the declared children for targets the
 * miniport reports at run time (MST, tiled). */
#define DXGKP_RUNTIME_TARGET_SLOTS 16

/* Maximum paths in the topology. */
#define DXGKP_MAX_PATHS     16

/* Upper bound on multisampling methods recorded per VidPN source through
 * pfnAssignMultisamplingMethodSet.  D3D exposes sample counts 1..16 with a
 * quality range each, so 32 entries covers every method a miniport can
 * legitimately report. */
#define DXGKP_MAX_MULTISAMPLING_METHODS 32

/* ========================================================================
 * DXGKP_VIDPN_SOURCE_MODESET - Internal source mode set object
 *
 * Represents the set of source modes available for a given VidPN source.
 * Modes are stored in a fixed-size inline array for simplicity.
 * ====================================================================== */
typedef struct _DXGKP_VIDPN_SOURCE_MODESET
{
    /* Number of modes currently in the set. */
    SIZE_T                          NumModes;

    /* Mode entries.  Entries [0..NumModes-1] are valid. */
    D3DKMDT_VIDPN_SOURCE_MODE       Modes[DXGKP_MAX_SOURCE_MODES];

    /* ID of the pinned mode, or (UINT)-1 if no mode is pinned. */
    D3DKMDT_VIDEO_PRESENT_SOURCE_MODE_ID PinnedModeId;

    /* Back-pointer to the owning VidPN. */
    struct _DXGKP_VIDPN            *Owner;

    /* Source ID this mode set is associated with. */
    D3DDDI_VIDEO_PRESENT_SOURCE_ID  SourceId;

    /* Next available mode ID for CreateNewModeInfo. */
    UINT                            NextModeId;

    LONG                            References;
} DXGKP_VIDPN_SOURCE_MODESET, *PDXGKP_VIDPN_SOURCE_MODESET;

/* ========================================================================
 * DXGKP_VIDPN_TARGET_MODESET - Internal target mode set object
 * ====================================================================== */
typedef struct _DXGKP_VIDPN_TARGET_MODESET
{
    SIZE_T                          NumModes;
    D3DKMDT_VIDPN_TARGET_MODE       Modes[DXGKP_MAX_MODES];
    D3DKMDT_VIDEO_PRESENT_TARGET_MODE_ID PinnedModeId;
    struct _DXGKP_VIDPN            *Owner;
    D3DDDI_VIDEO_PRESENT_TARGET_ID  TargetId;
    UINT                            NextModeId;
    LONG                            References;
} DXGKP_VIDPN_TARGET_MODESET, *PDXGKP_VIDPN_TARGET_MODESET;

/* ========================================================================
 * DXGKP_MONITOR_SOURCE_MODESET - Internal monitor source mode set object
 * ====================================================================== */
typedef struct _DXGKP_MONITOR_SOURCE_MODESET
{
    SIZE_T                          NumModes;
    D3DKMDT_MONITOR_SOURCE_MODE     Modes[DXGKP_MAX_MODES];
    UINT                            NextModeId;
    D3DDDI_VIDEO_PRESENT_TARGET_ID  TargetId;
    struct _DXGKP_VIDPN            *Owner;
} DXGKP_MONITOR_SOURCE_MODESET, *PDXGKP_MONITOR_SOURCE_MODESET;

/* ========================================================================
 * DXGKP_CHILD_MONITOR - Per-target child/monitor state for HPD
 * ====================================================================== */
typedef struct _DXGKP_CHILD_MONITOR
{
    /* TRUE if a monitor is currently connected to this target. */
    BOOLEAN                         Connected;

    /* EDID data (128 or 256 bytes) if available, NULL otherwise. */
    PUCHAR                          EdidData;
    ULONG                           EdidSize;
} DXGKP_CHILD_MONITOR, *PDXGKP_CHILD_MONITOR;

/* ========================================================================
 * DXGKP_VIDPN_SOURCE_OWNER - one (adapter, source) ownership tuple
 *
 * SHARED is one yieldable owner, not evidence that Windows permits an
 * arbitrary collection of simultaneous non-GDI owners.  EXCLUSIVEGDI and
 * EMULATED remain distinct because their primary-present rights differ.
 * ====================================================================== */
typedef struct _DXGKP_VIDPN_SOURCE_OWNER
{
    /* Stable device identity, or NULL if unowned; cleanup precedes final free. */
    PDXGKRNL_DEVICE                 OwnerDevice;

    /* Exact D3DKMT_VIDPNSOURCEOWNER_* value; never collapse enum members. */
    D3DKMT_VIDPNSOURCEOWNER_TYPE    OwnerType;

    /* Validated Version1 flags for the current owner. */
    UINT                            OwnerFlags;
} DXGKP_VIDPN_SOURCE_OWNER, *PDXGKP_VIDPN_SOURCE_OWNER;

/*
 * DxgkpDeviceOwnsVidPnSource
 *
 * TRUE if hDevice has SHARED, EXCLUSIVE, or EXCLUSIVEGDI ownership of
 * VidPnSourceId.  EMULATED ownership deliberately returns FALSE because it
 * grants gamma control without real primary ownership.
 */
BOOLEAN
DxgkpDeviceOwnsVidPnSource(
    _In_ D3DKMT_HANDLE hDevice,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId);

struct _RXGK_SETCOMPOSITORSOURCEOWNER_PACKET;
NTSTATUS
DxgkpSetCompositorSourceOwner(
    _In_ CONST struct _RXGK_SETCOMPOSITORSOURCEOWNER_PACKET *Packet);

BOOLEAN
DxgkpSignalInfoEqual(
    _In_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *A,
    _In_ CONST D3DKMDT_VIDEO_SIGNAL_INFO *B);

ULONG64
DxgkVidPnGetCompositorGeneration(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId);

BOOLEAN
DxgkVidPnGetCompositorOutputSize(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _Out_ PULONG Width,
    _Out_ PULONG Height);

BOOLEAN
DxgkVidPnCompositorModeKept(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId);

ULONG64
DxgkVidPnCaptureCompositorGeneration(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _In_ ULONG_PTR Window);

NTSTATUS
DxgkVidPnFindCompositorOutputByWindow(
    _In_ PEPROCESS Process,
    _In_ ULONG_PTR Window,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _Out_ PDXGKRNL_ADAPTER *OutAdapter,
    _Out_ PULONG64 OutGeneration,
    _Out_ PULONG OutWidth,
    _Out_ PULONG OutHeight);

BOOLEAN
DxgkVidPnCompositorOccluded(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DEVICE Device,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId);

#include <libernt/rddm/flipgrant.h>
struct _DXGKRNL_PRESENT_ENTRY;
extern ULONG DxgkDisableIndependentFlip;
NTSTATUS DxgkpFlipControl(const RXGK_FLIP_REQUEST *Request);
NTSTATUS DxgkpFlipSubmit(const RXGK_FLIP_REQUEST *Request);
BOOLEAN DxgkpFlipAdmit(PDXGKRNL_ADAPTER Adapter, struct _DXGKRNL_PRESENT_ENTRY *Frame, const RXGK_FLIP_REQUEST *Request);
BOOLEAN DxgkpFlipReserve(PDXGKRNL_ADAPTER Adapter, struct _DXGKRNL_PRESENT_ENTRY *Frame);
VOID DxgkpFlipComplete(PDXGKRNL_ADAPTER Adapter, struct _DXGKRNL_PRESENT_ENTRY *Frame, BOOLEAN Latched, BOOLEAN Uncertain, BOOLEAN Reliable);
BOOLEAN DxgkpFlipAccepted(PDXGKRNL_ADAPTER Adapter, const RXGK_FLIP_REQUEST *Request, BOOLEAN Accept);
VOID DxgkpFlipStop(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId);

/* Device == NULL identifies CDD backing-only work. Program == TRUE owns a
 * programming lease until ReleaseScanoutLease; FALSE owns no lease. */
NTSTATUS
DxgkVidPnAcquireScanoutLease(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _In_ ULONG_PTR Window,
    _In_ ULONG64 Generation,
    _In_opt_ const struct _DXGKRNL_PRESENT_ENTRY *Frame,
    _Out_ PBOOLEAN Program);

VOID DxgkVidPnReleaseScanoutLease(VOID);

VOID
DxgkVidPnCleanupDeviceOwners(
    _In_ PDXGKRNL_DEVICE Device);

NTSTATUS
DxgkVidPnReleaseProcessOwners(
    _In_ PEPROCESS Process);

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
NTSTATUS
DxgkVidPnQueryExclusiveOwnership(
    _In_ HANDLE ProcessId,
    _In_ CONST LUID *QueryAdapterLuid,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID QueryVidPnSourceId,
    _Out_ D3DDDI_VIDEO_PRESENT_SOURCE_ID *ResultVidPnSourceId,
    _Out_ LUID *ResultAdapterLuid,
    _Out_ D3DKMT_VIDPNSOURCEOWNER_TYPE *OwnerType);
#endif

BOOLEAN
DxgkVidPnHasExclusiveOwner(VOID);

NTSTATUS NTAPI DxgkpSetVidPnSourceOwnerWithFlagsAndAccessMode(_In_ D3DKMT_SETVIDPNSOURCEOWNER *SetVidPnSourceOwner, _In_ UINT OwnerFlags, _In_ KPROCESSOR_MODE EmbeddedBufferMode);

/* ========================================================================
 * DXGKP_VIDPN - Internal VidPN object
 *
 * Represents a complete Video Present Network:
 *   - A topology (set of source -> target paths)
 *   - Per-source mode sets
 *   - Per-target mode sets
 *   - Per-target monitor source mode sets
 *
 * Supports up to DXGKP_MAX_SOURCES sources, TargetCapacity targets,
 * and DXGKP_MAX_PATHS paths for multi-monitor configurations.
 *
 * The DXGKP_VIDPN pointer is cast to D3DKMDT_HVIDPN for handle passing.
 * ====================================================================== */
#define DXGKP_VIDPN_SIGNATURE  'NpDV'   /* "VDpN" */

/* ========================================================================
 * DXGKP_PENDING_OBJECT - an object a miniport created but has not handed back
 *
 * pfnCreateNewModeInfo and pfnCreateNewPathInfo each return a fresh object
 * the miniport fills in and then either adds to its set (which consumes it)
 * or releases.  Every creation gets its own allocation: handing out one
 * shared buffer let a second creation overwrite the first while the miniport
 * still held it, and a static buffer did the same across adapters.
 *
 * The miniport only ever sees &Object->u, so that address is the key used to
 * find the object again.  Outstanding objects are freed when the owning VidPN
 * is destroyed, so a miniport that never releases one does not leak it.
 * ====================================================================== */
typedef enum _DXGKP_PENDING_KIND
{
    DxgkpPendingSourceMode = 1,
    DxgkpPendingTargetMode,
    DxgkpPendingMonitorMode,
    DxgkpPendingPath
} DXGKP_PENDING_KIND;

typedef struct _DXGKP_PENDING_OBJECT
{
    LIST_ENTRY          Link;
    DXGKP_PENDING_KIND  Kind;
    union
    {
        D3DKMDT_VIDPN_SOURCE_MODE   SourceMode;
        D3DKMDT_VIDPN_TARGET_MODE   TargetMode;
        D3DKMDT_MONITOR_SOURCE_MODE MonitorMode;
        D3DKMDT_VIDPN_PRESENT_PATH  Path;
    } u;
} DXGKP_PENDING_OBJECT, *PDXGKP_PENDING_OBJECT;

typedef struct _DXGKP_VIDPN
{
    /* Signature for handle validation. */
    ULONG                           Signature;

    /* Reference count for clone tracking.  Zero means owned exclusively. */
    volatile LONG                   RefCount;

    /* Back-pointer to the adapter that owns this VidPN. */
    struct _DXGKRNL_ADAPTER        *Adapter;

    /* Number of sources and targets this VidPN is configured for. */
    ULONG                           NumSources;
    ULONG                           NumTargets;

    /* ---- Topology ---- */

    /* Array of present paths.  Entries [0..NumPaths-1] are valid. */
    D3DKMDT_VIDPN_PRESENT_PATH      Paths[DXGKP_MAX_PATHS];
    SIZE_T                          NumPaths;

    /* The connection each path was built for plus one, 0 when no rebuild laid the path out. */
    ULONG64                         PathConnectSequence[DXGKP_MAX_PATHS];
    /* Paths whose monitor keeps the source mode pinned for it and this timing. */
    BOOLEAN                         KeepsMode[DXGKP_MAX_PATHS];
    D3DKMDT_VIDEO_SIGNAL_INFO       KeptTiming[DXGKP_MAX_PATHS];

    /* ---- Per-source mode sets ---- */
    /* Pointer array: SourceModeSets[i] is heap-allocated for each active source.
     * NULL if source i does not have a mode set yet. */
    PDXGKP_VIDPN_SOURCE_MODESET     SourceModeSets[DXGKP_MAX_SOURCES];

    /* ---- Per-target mode sets and monitor source mode sets ---- */
    /* TargetCapacity entries each, stored after the VidPN in its allocation;
     * entries [0..NumTargets-1] are the slots in use. */
    ULONG                           TargetCapacity;
    PDXGKP_VIDPN_TARGET_MODESET    *TargetModeSets;
    PDXGKP_MONITOR_SOURCE_MODESET  *MonitorModeSets;

    /* ---- Per-source multisampling method sets ---- */
    /* Recorded by pfnAssignMultisamplingMethodSet.  For source i, entries
     * [0..NumMultisamplingMethods[i]-1] of MultisamplingMethods[i] are the
     * methods the miniport reported as supported.  A count of zero means the
     * source supports no multisampling, which is distinct from never having
     * been assigned -- MultisamplingMethodsAssigned[i] records that. */
    D3DDDI_MULTISAMPLINGMETHOD      MultisamplingMethods[DXGKP_MAX_SOURCES]
                                                        [DXGKP_MAX_MULTISAMPLING_METHODS];
    SIZE_T                          NumMultisamplingMethods[DXGKP_MAX_SOURCES];
    BOOLEAN                         MultisamplingMethodsAssigned[DXGKP_MAX_SOURCES];

    /* ---- Objects created by the miniport and not yet handed back ---- */
    /* DXGKP_PENDING_OBJECT entries, linked through Link.  Drained by
     * DxgkVidPnDestroy. */
    LIST_ENTRY                      PendingObjects;

    /* ---- Compatibility shim for single-source code paths ---- */
    /* These pointers reference SourceModeSets[0], TargetModeSets[0], and
     * MonitorModeSets[0] respectively.  They exist purely so that code that
     * previously accessed VidPn->SourceModeSet by value can instead use
     * VidPn->SourceModeSet-> with a pointer dereference.  New code should
     * use the arrays directly. */
} DXGKP_VIDPN, *PDXGKP_VIDPN;

/* ========================================================================
 * VidPN manager API (internal to dxgkrnl)
 * ====================================================================== */

/*
 * DxgkVidPnCreateForAdapter
 *
 * Creates a VidPN object populated with default mode sets for the given
 * adapter.  The number of sources and targets is taken from the adapter's
 * NumberOfVideoPresentSources and NumberOfChildren respectively.
 */
NTSTATUS
DxgkVidPnCreateForAdapter(
    _In_  struct _DXGKRNL_ADAPTER  *Adapter,
    _Out_ D3DKMDT_HVIDPN          *phVidPn);

/*
 * DxgkVidPnTargetIndexFromId
 *
 * Maps a VidPN target id to the slot that holds its mode sets.
 *
 * A target id is the miniport's child uid, which the driver picks freely --
 * this Intel part numbers its connected output 49 while declaring ten
 * children, and even BasicDisplay numbers its single output 1.  The
 * TargetModeSets/MonitorModeSets arrays are positional, so an id is not an
 * index and every array access must go through this lookup.
 *
 * Returns MAXULONG when no slot carries that id.
 */
ULONG
DxgkVidPnTargetIndexFromId(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId);

typedef struct _DXGKP_ACTIVE_PATH
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId;
    D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId;
    D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling;
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation;
    BOOLEAN HaveSourceMode;
    BOOLEAN HaveTiming;
    UINT Width;
    UINT Height;
    UINT Stride;
    D3DDDIFORMAT Format;
    D3DKMDT_VIDEO_SIGNAL_INFO Timing;
} DXGKP_ACTIVE_PATH, *PDXGKP_ACTIVE_PATH;

ULONG
DxgkVidPnSnapshotActivePaths(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Out_writes_opt_(Capacity) PDXGKP_ACTIVE_PATH Paths,
    _In_ ULONG Capacity);

D3DKMT_VIDPNSOURCEOWNER_TYPE
DxgkVidPnQuerySourceOwnerType(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId);

BOOLEAN
DxgkVidPnSourceHasCompositorOwner(
    _In_ CONST LUID *AdapterLuid,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId);

/*
 * DxgkVidPnEnsurePinnedSourceMode
 *
 * Guarantees that the source mode set for SourceId has a mode pinned, so a
 * caller may honestly name that source as the D3DKMDT_EPT_VIDPNSOURCE pivot
 * of DxgkDdiEnumVidPnCofuncModality.
 *
 * An existing pin is kept.  Otherwise FallbackWidth x FallbackHeight -- the
 * adapter's POST size -- is added to the set if absent and pinned.
 *
 * Returns FALSE when nothing could be pinned; the caller must then not claim
 * a source pivot.
 */
BOOLEAN
DxgkVidPnEnsurePinnedSourceMode(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _In_ UINT FallbackWidth,
    _In_ UINT FallbackHeight);

/* The preferred timing the monitor on TargetId describes in its own descriptor, or NULL. */
CONST D3DKMDT_VIDEO_SIGNAL_INFO *
DxgkVidPnQueryTargetMonitorPreferredTiming(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId);

/* The active size of the preferred mode the monitor on TargetId describes in its own descriptor, if any. */
BOOLEAN
DxgkVidPnQueryTargetMonitorPreferredSize(
    _In_ PDXGKP_VIDPN VidPn,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_ PUINT Width,
    _Out_ PUINT Height);

/*
 * DxgkVidPnClone
 *
 * Creates a deep copy of an existing VidPN.  The clone is independent
 * of the original; modifications to one do not affect the other.
 */
NTSTATUS
DxgkVidPnClone(
    _In_  D3DKMDT_HVIDPN  hSourceVidPn,
    _Out_ D3DKMDT_HVIDPN *phClonedVidPn);

/*
 * DxgkVidPnDestroy
 *
 * Frees a VidPN object created by DxgkVidPnCreateForAdapter or
 * DxgkVidPnClone.
 */
VOID
DxgkVidPnDestroy(
    _In_ D3DKMDT_HVIDPN hVidPn);

/*
 * DxgkVidPnRebuildForHotPlug
 *
 * Called when a child device connects or disconnects.  Rebuilds the
 * topology based on current child status and calls the miniport's
 * DxgkDdiRecommendFunctionalVidPn if available.
 */
NTSTATUS
DxgkVidPnRebuildForHotPlug(
    _In_ struct _DXGKRNL_ADAPTER *Adapter);

/*
 * DxgkCbQueryVidPnInterface
 *
 * The DXGK_INTERFACE callback at offset 0x90.  Returns a pointer to
 * the static DXGK_VIDPN_INTERFACE table.
 */
NTSTATUS
APIENTRY
DxgkCbQueryVidPnInterface(
    IN_CONST_D3DKMDT_HVIDPN hVidPn,
    IN_CONST_DXGK_VIDPN_INTERFACE_VERSION VidPnInterfaceVersion,
    DEREF_OUT_CONST_PPDXGK_VIDPN_INTERFACE ppVidPnInterface);

/*
 * DxgkCbQueryMonitorInterface
 *
 * The DXGK_INTERFACE callback at offset 0x98.  Returns a pointer to
 * a static monitor interface.
 */
NTSTATUS
APIENTRY
DxgkCbQueryMonitorInterface(
    IN_CONST_HANDLE hAdapter,
    IN_CONST_DXGK_MONITOR_INTERFACE_VERSION MonitorInterfaceVersion,
    DEREF_OUT_CONST_PPDXGK_MONITOR_INTERFACE ppMonitorInterface);
