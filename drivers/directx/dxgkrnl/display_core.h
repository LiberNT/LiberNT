/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     VidPN topology, mode sets and the flip queue
 *
 * The display half of the GPU path.  A topology that lets two sources drive
 * one target, or a flip queue that scans out a buffer still being written,
 * shows up as corruption rather than as an error return.  No dxgkrnl types.
 */

#ifndef _DXGK_DISPLAY_CORE_H_
#define _DXGK_DISPLAY_CORE_H_

#include <ntddk.h>
#include <dispmprt.h>

/* --- VidPN topology --------------------------------------------------- */

#define DXGK_VIDPN_CORE_MAX_PATHS    16
#define DXGK_VIDPN_CORE_MAX_MODES    32

typedef struct _DXGK_VIDPN_PATH
{
    ULONG SourceId;
    ULONG TargetId;
    BOOLEAN InUse;
} DXGK_VIDPN_PATH, *PDXGK_VIDPN_PATH;

typedef struct _DXGK_VIDPN_TOPOLOGY
{
    DXGK_VIDPN_PATH Paths[DXGK_VIDPN_CORE_MAX_PATHS];
    ULONG PathCount;
} DXGK_VIDPN_TOPOLOGY, *PDXGK_VIDPN_TOPOLOGY;

VOID DxgkVidPnCoreTopologyInitialize(_Out_ PDXGK_VIDPN_TOPOLOGY Topology);
/* A target is driven by at most one source; a source may clone to several. */
NTSTATUS DxgkVidPnCoreAddPath(_Inout_ PDXGK_VIDPN_TOPOLOGY Topology, _In_ ULONG SourceId, _In_ ULONG TargetId);
NTSTATUS DxgkVidPnCoreRemovePath(_Inout_ PDXGK_VIDPN_TOPOLOGY Topology, _In_ ULONG SourceId, _In_ ULONG TargetId);
BOOLEAN DxgkVidPnCoreFindPath(_In_ const DXGK_VIDPN_TOPOLOGY *Topology, _In_ ULONG SourceId, _In_ ULONG TargetId);
ULONG DxgkVidPnCoreCountTargetsForSource(_In_ const DXGK_VIDPN_TOPOLOGY *Topology, _In_ ULONG SourceId);
BOOLEAN DxgkVidPnCoreTargetIsDriven(_In_ const DXGK_VIDPN_TOPOLOGY *Topology, _In_ ULONG TargetId, _Out_ PULONG SourceId);
/* Every path must reference a source and target the adapter actually has. */
NTSTATUS DxgkVidPnCoreValidateTopology(_In_ const DXGK_VIDPN_TOPOLOGY *Topology, _In_ ULONG SourceCount, _In_ ULONG TargetCount);

/* --- mode sets -------------------------------------------------------- */

typedef struct _DXGK_VIDPN_MODE
{
    ULONG Width;
    ULONG Height;
    ULONG RefreshRateNumerator;
    ULONG RefreshRateDenominator;
    ULONG BitsPerPixel;
} DXGK_VIDPN_MODE, *PDXGK_VIDPN_MODE;

typedef struct _DXGK_VIDPN_MODESET
{
    DXGK_VIDPN_MODE Modes[DXGK_VIDPN_CORE_MAX_MODES];
    ULONG ModeCount;
    ULONG PinnedIndex;      /* DXGK_VIDPN_CORE_NO_PIN when nothing is pinned */
} DXGK_VIDPN_MODESET, *PDXGK_VIDPN_MODESET;

#define DXGK_VIDPN_CORE_NO_PIN  0xFFFFFFFFUL

VOID DxgkVidPnCoreModeSetInitialize(_Out_ PDXGK_VIDPN_MODESET ModeSet);
NTSTATUS DxgkVidPnCoreModeValid(_In_ const DXGK_VIDPN_MODE *Mode);
NTSTATUS DxgkVidPnCoreAddMode(_Inout_ PDXGK_VIDPN_MODESET ModeSet, _In_ const DXGK_VIDPN_MODE *Mode);
NTSTATUS DxgkVidPnCorePinMode(_Inout_ PDXGK_VIDPN_MODESET ModeSet, _In_ ULONG ModeIndex);
NTSTATUS DxgkVidPnCoreUnpinMode(_Inout_ PDXGK_VIDPN_MODESET ModeSet);
BOOLEAN DxgkVidPnCoreGetPinnedMode(_In_ const DXGK_VIDPN_MODESET *ModeSet, _Out_ PDXGK_VIDPN_MODE Mode);

/* --- flip queue ------------------------------------------------------- */

#define DXGK_FLIP_CORE_MAX_QUEUED   4

typedef enum _DXGK_FLIP_INTERVAL
{
    DxgkFlipIntervalImmediate = 0,
    DxgkFlipIntervalOne       = 1,
    DxgkFlipIntervalTwo       = 2,
    DxgkFlipIntervalThree     = 3,
    DxgkFlipIntervalFour      = 4,
    DxgkFlipIntervalMax
} DXGK_FLIP_INTERVAL;

typedef struct _DXGK_FLIP_ENTRY
{
    ULONGLONG AllocationCookie;
    DXGK_FLIP_INTERVAL Interval;
    ULONG VSyncsRemaining;
} DXGK_FLIP_ENTRY, *PDXGK_FLIP_ENTRY;

typedef struct _DXGK_FLIP_QUEUE
{
    DXGK_FLIP_ENTRY Entries[DXGK_FLIP_CORE_MAX_QUEUED];
    ULONG Count;
    ULONG HeadIndex;
    ULONGLONG ScannedOutCookie;   /* what the display is showing now */
    ULONG SourceId;
    BOOLEAN OwnsSource;
} DXGK_FLIP_QUEUE, *PDXGK_FLIP_QUEUE;

VOID DxgkFlipCoreInitialize(_Out_ PDXGK_FLIP_QUEUE Queue, _In_ ULONG SourceId);
VOID DxgkFlipCoreSetSourceOwnership(_Inout_ PDXGK_FLIP_QUEUE Queue, _In_ BOOLEAN Owned);
/* A flip is refused unless the caller owns the VidPN source: otherwise one
 * process could scan out over another's display. */
NTSTATUS DxgkFlipCoreQueue(_Inout_ PDXGK_FLIP_QUEUE Queue, _In_ ULONGLONG AllocationCookie, _In_ DXGK_FLIP_INTERVAL Interval);
/* Reports one vsync; returns TRUE and the new scanned-out buffer if a flip
 * became visible on this vsync. */
BOOLEAN DxgkFlipCoreNotifyVSync(_Inout_ PDXGK_FLIP_QUEUE Queue, _Out_ PULONGLONG PresentedCookie);
ULONG DxgkFlipCoreQueuedCount(_In_ const DXGK_FLIP_QUEUE *Queue);
/* A flip whose source another client owns at scanout is occluded; only DMA faults put a device in error */
NTSTATUS DxgkFlipCoreScanoutStatus(_In_ NTSTATUS LeaseStatus);
/* The compositor's flip is occluded at submission while another device owns its source exclusively */
BOOLEAN DxgkFlipCoreCompositorOccluded(_In_ BOOLEAN OwnerIsPresenter, _In_ BOOLEAN OwnerExclusive);

D3DDDIFORMAT DxgkVidPnCoreDesktopSurfaceFormat(_In_ D3DDDIFORMAT PinnedFormat);
typedef enum _DXGK_SHARED_SHADOW_ACTION
{
    DxgkSharedShadowCreate,
    DxgkSharedShadowReuse,
    DxgkSharedShadowMakeResident
} DXGK_SHARED_SHADOW_ACTION;
/* An adapter reset releases the shadow surface's aperture placement but keeps its pages and CDD's mapping. */
DXGK_SHARED_SHADOW_ACTION DxgkVidPnCoreSharedShadowAction(_In_ BOOLEAN Exists, _In_ BOOLEAN SizeMatches, _In_ BOOLEAN Resident);
/* An unpinned path rotation takes the first one the miniport supports; one that names none keeps identity, the rotation a display configuration path always carries. */
D3DKMDT_VIDPN_PRESENT_PATH_ROTATION DxgkVidPnCoreSelectRotation(_In_ D3DKMDT_VIDPN_PRESENT_PATH_ROTATION_SUPPORT Support);

/* A color pointer reaches DxgkDdiSetPointerShape as a Width x Height 32 bpp DIB whose pitch is its width in bytes. */
FORCEINLINE
ULONG
DxgkDisplayCorePackPointerRows(
    _Inout_updates_bytes_(SourcePitch * Height) PUCHAR Pixels,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ ULONG SourcePitch)
{
    ULONG Pitch;
    ULONG Row;

    ASSERT(Pixels != NULL);
    ASSERT(Width != 0);
    ASSERT(Height != 0);
    ASSERT(Width <= MAXULONG / sizeof(ULONG));
    Pitch = Width * sizeof(ULONG);
    ASSERT(SourcePitch >= Pitch);
    ASSERT(Height <= MAXULONG / SourcePitch);
    for (Row = 1; Row < Height && SourcePitch != Pitch; Row++)
        RtlMoveMemory(Pixels + Row * Pitch, Pixels + Row * SourcePitch, Pitch);
    return Pitch;
}

#define DXGK_DISPLAY_DEFAULT_REFRESH_RATE   60U
#define DXGK_DISPLAY_DEFAULT_WIDTH_MM       320U
#define DXGK_DISPLAY_DEFAULT_HEIGHT_MM      240U

/*
 * Normalize a VidPN display mode's refresh rate to an integer Hz value for
 * VIDEO_MODE_INFORMATION.Frequency.  Uses IntegerRefreshRate when present,
 * rounds Numerator/Denominator otherwise, and falls back to 60 Hz when
 * neither is known.
 */
FORCEINLINE
ULONG
DxgkDisplayCoreNormalizeRefreshRate(
    _In_ ULONG IntegerRefreshRate,
    _In_ ULONG Numerator,
    _In_ ULONG Denominator)
{
    ULONG Rounded;

    if (IntegerRefreshRate != 0)
        return IntegerRefreshRate;
    if (Denominator != 0 && Numerator != 0)
    {
        Rounded = (ULONG)(((ULONGLONG)Numerator + (ULONGLONG)(Denominator / 2)) / Denominator);
        if (Rounded != 0)
            return Rounded;
    }
    return DXGK_DISPLAY_DEFAULT_REFRESH_RATE;
}

/*
 * Extract physical panel dimensions in millimetres from a 128-byte VESA
 * E-EDID 1.3/1.4 base block (sections 3.6.2 and 3.10.2).  Detailed Timing
 * Descriptor 0 carries 12-bit millimetre dimensions (bytes 66..68); when
 * absent or zero, bytes 21..22 carry centimetres only when both are non-zero
 * (in EDID 1.4 a zero byte means the other encodes an aspect ratio).
 */
FORCEINLINE
BOOLEAN
DxgkDisplayCoreEdidPhysicalSize(
    _In_reads_bytes_(128) CONST UCHAR *Edid,
    _Out_ PULONG WidthMm,
    _Out_ PULONG HeightMm)
{
    ULONG Width;
    ULONG Height;

    ASSERT(Edid != NULL);
    ASSERT(WidthMm != NULL);
    ASSERT(HeightMm != NULL);

    *WidthMm = 0;
    *HeightMm = 0;

    if (Edid[0] != 0x00 || Edid[1] != 0xFF || Edid[2] != 0xFF || Edid[3] != 0xFF ||
        Edid[4] != 0xFF || Edid[5] != 0xFF || Edid[6] != 0xFF || Edid[7] != 0x00)
    {
        return FALSE;
    }

    if (Edid[54] != 0 || Edid[55] != 0)
    {
        Width = (ULONG)Edid[66] | (((ULONG)(Edid[68] & 0xF0)) << 4);
        Height = (ULONG)Edid[67] | (((ULONG)(Edid[68] & 0x0F)) << 8);
        if (Width != 0 && Height != 0)
        {
            *WidthMm = Width;
            *HeightMm = Height;
            return TRUE;
        }
    }

    if (Edid[21] != 0 && Edid[22] != 0)
    {
        *WidthMm = (ULONG)Edid[21] * 10;
        *HeightMm = (ULONG)Edid[22] * 10;
        return TRUE;
    }

    return FALSE;
}

#endif /* _DXGK_DISPLAY_CORE_H_ */
