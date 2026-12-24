/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Testable KMT-to-miniport Present contract helpers
 */

#pragma once

#include <ntddk.h>
#include <windef.h>

#define DXGK_PRESENT_CORE_MAX_SUBRECTS 64U
#define DXGK_PRESENT_CORE_WDDM_2_0 0x2000U
#define DXGK_PRESENT_CORE_WDDM_2_4 0x2400U

typedef struct _DXGK_PRESENT_SCANOUT_RETIRE_POLICY
{
    BOOLEAN RefreshSharedPrimary;
    BOOLEAN ProgramSource;
    BOOLEAN HoldSharedSurfaceRundown;
} DXGK_PRESENT_SCANOUT_RETIRE_POLICY,
  *PDXGK_PRESENT_SCANOUT_RETIRE_POLICY;

typedef enum _DXGK_PRESENT_GDI_COMMAND_DDI
{
    DxgkPresentGdiCommandDdiNone,
    DxgkPresentGdiCommandDdiRenderKm,
    DxgkPresentGdiCommandDdiRenderGdi,
} DXGK_PRESENT_GDI_COMMAND_DDI;

/* A flip of a window with no destination allocation may be a compositor output that another adapter scans out;
 * that adapter receives the frame as a cross-adapter copy instead of a flip on this adapter's sources. */
FORCEINLINE
BOOLEAN
DxgkPresentCoreFlipMayTargetOtherAdapter(
    _In_ BOOLEAN Flip,
    _In_ BOOLEAN HasDestination,
    _In_ BOOLEAN HasWindow)
{
    return Flip && !HasDestination && HasWindow;
}

/* A surface the graphics kernel created without a device gets its creating open from the CDD device that owns it;
 * any other binding opens an allocation that already has its creator. */
FORCEINLINE
BOOLEAN
DxgkPresentCoreBindingCreatesOpen(
    _In_ BOOLEAN BackingHasCreatorDevice,
    _In_ BOOLEAN CddOwnerBinding)
{
    return CddOwnerBinding && !BackingHasCreatorDevice;
}

/* An MPO3 flip carries the source's virtual mode and its mapping onto the physical mode; a miniport may build the
 * complete surface state (compression included) only when the flip describes it. */
FORCEINLINE BOOLEAN
DxgkPresentCorePostCompositionRects(
    _In_ ULONG ModeWidth,
    _In_ ULONG ModeHeight,
    _Out_ RECT *SrcRect,
    _Out_ RECT *DstRect)
{
    SrcRect->left = 0;
    SrcRect->top = 0;
    SrcRect->right = (LONG)ModeWidth;
    SrcRect->bottom = (LONG)ModeHeight;
    /* TODO: a scaled or centered path maps the virtual mode onto part of the target mode; this is the identity mapping */
    *DstRect = *SrcRect;
    return ModeWidth != 0 && ModeHeight != 0 && ModeWidth <= MAXLONG && ModeHeight <= MAXLONG;
}

/* GDI command buffers go to DxgkDdiRenderGdi on a context that supports virtual addressing, to DxgkDdiRenderKm on
 * any other context, and nowhere when the driver lacks that DDI. */
FORCEINLINE
DXGK_PRESENT_GDI_COMMAND_DDI
DxgkPresentCoreGdiCommandDdi(
    _In_ BOOLEAN VirtualAddressing,
    _In_ BOOLEAN HasRenderKm,
    _In_ BOOLEAN HasRenderGdi)
{
    if (VirtualAddressing)
        return HasRenderGdi ? DxgkPresentGdiCommandDdiRenderGdi : DxgkPresentGdiCommandDdiNone;
    return HasRenderKm ? DxgkPresentGdiCommandDdiRenderKm : DxgkPresentGdiCommandDdiNone;
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 1200)
/*
 * Sync refresh counts are public 32-bit serial numbers.  Targets are expected
 * to be within one signed 32-bit interval of the current count; this comparison
 * remains correct when the counter wraps through zero.
 */
FORCEINLINE
BOOLEAN
DxgkPresentCoreRefreshTargetReached(
    _In_ ULONG CurrentRefreshCount,
    _In_ ULONG TargetRefreshCount)
{
    return (LONG)(CurrentRefreshCount - TargetRefreshCount) >= 0;
}

/*
 * A zero target is the native "next vertical blank" sentinel.  Even when the
 * current count is also zero it must remain pending until a vblank pulse
 * evaluates the target.
 */
FORCEINLINE
BOOLEAN
DxgkPresentCoreRefreshTargetShouldSignalImmediately(
    _In_ ULONG CurrentRefreshCount,
    _In_ ULONG TargetRefreshCount)
{
    return TargetRefreshCount != 0 &&
           DxgkPresentCoreRefreshTargetReached(CurrentRefreshCount,
                                               TargetRefreshCount);
}
#endif

FORCEINLINE
NTSTATUS
DxgkPresentCoreEvaluateScanoutRetirement(
    _In_ BOOLEAN Flip,
    _In_ BOOLEAN WritesDestination,
    _In_ BOOLEAN HasSource,
    _In_ BOOLEAN HasDestination,
    _In_ BOOLEAN DestinationIsSharedPrimary,
    _Out_ PDXGK_PRESENT_SCANOUT_RETIRE_POLICY Policy)
{
    if (Policy == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Policy, sizeof(*Policy));
    if (Flip)
    {
        if (!HasSource || HasDestination)
            return STATUS_INVALID_PARAMETER;
        Policy->ProgramSource = TRUE;
        Policy->HoldSharedSurfaceRundown = TRUE;
    }
    else if (WritesDestination &&
             HasDestination &&
             DestinationIsSharedPrimary)
    {
        Policy->RefreshSharedPrimary = TRUE;
        Policy->HoldSharedSurfaceRundown = TRUE;
    }

    return STATUS_SUCCESS;
}

#define DXGK_START_CORE_SERVICE_DEMAND_START 3U

/* Windows starts a display adapter when the first session is created, after the registry hives are loaded */
FORCEINLINE
BOOLEAN
DxgkStartCoreDefersToSession(
    _In_ BOOLEAN BasicDisplay,
    _In_ ULONG ServiceStartType,
    _In_ BOOLEAN SessionStarted)
{
    if (BasicDisplay || SessionStarted)
        return FALSE;

    /* FIXME: boot-start and system-start miniports are still started while their device is enumerated */
    return ServiceStartType >= DXGK_START_CORE_SERVICE_DEMAND_START;
}

/* A display-only miniport starts before its children are known: its first output carries the desktop, the others get a path when a monitor is reported on them */
FORCEINLINE
ULONG
DxgkVidPnCoreSeededPathCount(
    _In_ BOOLEAN SeedDefaultTopology,
    _In_ ULONG SourceCount,
    _In_ ULONG TargetCount)
{
    if (!SeedDefaultTopology || SourceCount == 0 || TargetCount == 0)
        return 0;

    return 1;
}

/* A display-only miniport that enumerates target modes keeps the pinned one; with a single target mode its source modes carry the desktop size */
FORCEINLINE
BOOLEAN
DxgkVidPnCoreDisplayOnlyTakesLargestSource(
    _In_ SIZE_T TargetModeCount)
{
    return TargetModeCount <= 1;
}

#define DXGK_VIDPN_CORE_FORMAT_A8R8G8B8 21U
#define DXGK_VIDPN_CORE_FORMAT_X8R8G8B8 22U

/* The desktop is composed as B8G8R8A8: a source mode in that layout is pinned before one of the same size in another */
FORCEINLINE
ULONG
DxgkVidPnCoreSourceFormatRank(
    _In_ ULONG PixelFormat)
{
    if (PixelFormat == DXGK_VIDPN_CORE_FORMAT_A8R8G8B8)
        return 0;
    if (PixelFormat == DXGK_VIDPN_CORE_FORMAT_X8R8G8B8)
        return 1;

    return 2;
}

/* TODO: an indirect display adapter keeps the cap its driver reported */
FORCEINLINE
BOOLEAN
DxgkPresentCoreFlipImmediateMmIo(
    _In_ BOOLEAN Reported,
    _In_ ULONG DriverWddmVersion)
{
    return Reported || DriverWddmVersion >= DXGK_PRESENT_CORE_WDDM_2_4;
}

/* WDK: DxgkDdiSetVidPnSourceAddress switches the mode and performs MMIO flips; any other flip is the DMA buffer DxgkDdiPresent built */
FORCEINLINE
BOOLEAN
DxgkPresentCoreRetiredFlipProgramsSource(
    _In_ BOOLEAN FlipOnVSyncMmIo,
    _In_ BOOLEAN FlipImmediateMmIo,
    _In_ ULONG DriverWddmVersion)
{
    if (FlipOnVSyncMmIo || FlipImmediateMmIo)
        return TRUE;

    /* FIXME: a WDDM 2 miniport without an MMIO flip cap still gets its flip from DxgkDdiSetVidPnSourceAddress at retirement; WDDM gives it no flip at all */
    return DriverWddmVersion >= DXGK_PRESENT_CORE_WDDM_2_0;
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreRectValid(
    _In_ const RECT *Rect)
{
    return Rect != NULL &&
           Rect->left < Rect->right &&
           Rect->top < Rect->bottom;
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreRectEqual(
    _In_ const RECT *Left,
    _In_ const RECT *Right)
{
    return Left != NULL &&
           Right != NULL &&
           Left->left == Right->left &&
           Left->top == Right->top &&
           Left->right == Right->right &&
           Left->bottom == Right->bottom;
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreRectContained(
    _In_ const RECT *Outer,
    _In_ const RECT *Inner)
{
    return DxgkPresentCoreRectValid(Outer) &&
           DxgkPresentCoreRectValid(Inner) &&
           Inner->left >= Outer->left &&
           Inner->top >= Outer->top &&
           Inner->right <= Outer->right &&
           Inner->bottom <= Outer->bottom;
}

FORCEINLINE
NTSTATUS
DxgkPresentCoreMapCoordinate(
    _In_ LONG SourceCoordinate,
    _In_ LONG SourceOrigin,
    _In_ ULONGLONG SourceExtent,
    _In_ LONG DestinationOrigin,
    _In_ ULONGLONG DestinationExtent,
    _Out_ PLONG DestinationCoordinate)
{
    ULONGLONG SourceOffset;
    ULONGLONG ScaledOffset;
    LONGLONG Result;

    if (DestinationCoordinate == NULL ||
        SourceCoordinate < SourceOrigin ||
        SourceExtent == 0 ||
        DestinationExtent == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }

    SourceOffset =
        (ULONGLONG)((LONGLONG)SourceCoordinate - (LONGLONG)SourceOrigin);
    if (SourceOffset > SourceExtent ||
        (SourceOffset != 0 &&
         DestinationExtent > MAXULONGLONG / SourceOffset))
    {
        return STATUS_INVALID_PARAMETER;
    }

    ScaledOffset = SourceOffset * DestinationExtent;
    if ((ScaledOffset % SourceExtent) != 0)
        return STATUS_NOT_SUPPORTED;

    ScaledOffset /= SourceExtent;
    if (ScaledOffset > (ULONGLONG)MAXLONGLONG)
        return STATUS_INVALID_PARAMETER;
    Result = (LONGLONG)DestinationOrigin + (LONGLONG)ScaledOffset;
    if (Result < (LONG)MINLONG || Result > MAXLONG)
        return STATUS_INVALID_PARAMETER;

    *DestinationCoordinate = (LONG)Result;
    return STATUS_SUCCESS;
}

/*
 * D3DKMT_PRESENT supplies source-space subrectangles, whereas
 * DXGKARG_PRESENT requires destination-space subrectangles.  Only mappings
 * whose four edges are integral can be represented exactly by RECT.
 */
FORCEINLINE
NTSTATUS
DxgkPresentCoreMapSourceSubRects(
    _In_ const RECT *SourceRect,
    _In_ const RECT *DestinationRect,
    _In_reads_(SubRectCount) const RECT *SourceSubRects,
    _In_ UINT SubRectCount,
    _Out_writes_(SubRectCapacity) RECT *DestinationSubRects,
    _In_ UINT SubRectCapacity)
{
    ULONGLONG SourceWidth;
    ULONGLONG SourceHeight;
    ULONGLONG DestinationWidth;
    ULONGLONG DestinationHeight;
    NTSTATUS Status;
    UINT Index;

    if (!DxgkPresentCoreRectValid(SourceRect) ||
        !DxgkPresentCoreRectValid(DestinationRect) ||
        SourceSubRects == NULL ||
        DestinationSubRects == NULL ||
        SubRectCount == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (SubRectCount > DXGK_PRESENT_CORE_MAX_SUBRECTS ||
        SubRectCount > SubRectCapacity)
    {
        return STATUS_NOT_SUPPORTED;
    }

    for (Index = 0; Index < SubRectCount; ++Index)
    {
        if (!DxgkPresentCoreRectContained(SourceRect,
                                         &SourceSubRects[Index]))
        {
            return STATUS_INVALID_PARAMETER;
        }
    }

    SourceWidth = (ULONGLONG)
        ((LONGLONG)SourceRect->right - (LONGLONG)SourceRect->left);
    SourceHeight = (ULONGLONG)
        ((LONGLONG)SourceRect->bottom - (LONGLONG)SourceRect->top);
    DestinationWidth = (ULONGLONG)
        ((LONGLONG)DestinationRect->right -
         (LONGLONG)DestinationRect->left);
    DestinationHeight = (ULONGLONG)
        ((LONGLONG)DestinationRect->bottom -
         (LONGLONG)DestinationRect->top);

    for (Index = 0; Index < SubRectCount; ++Index)
    {
        Status = DxgkPresentCoreMapCoordinate(
                     SourceSubRects[Index].left,
                     SourceRect->left,
                     SourceWidth,
                     DestinationRect->left,
                     DestinationWidth,
                     &DestinationSubRects[Index].left);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = DxgkPresentCoreMapCoordinate(
                     SourceSubRects[Index].top,
                     SourceRect->top,
                     SourceHeight,
                     DestinationRect->top,
                     DestinationHeight,
                     &DestinationSubRects[Index].top);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = DxgkPresentCoreMapCoordinate(
                     SourceSubRects[Index].right,
                     SourceRect->left,
                     SourceWidth,
                     DestinationRect->left,
                     DestinationWidth,
                     &DestinationSubRects[Index].right);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = DxgkPresentCoreMapCoordinate(
                     SourceSubRects[Index].bottom,
                     SourceRect->top,
                     SourceHeight,
                     DestinationRect->top,
                     DestinationHeight,
                     &DestinationSubRects[Index].bottom);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    return STATUS_SUCCESS;
}

FORCEINLINE
NTSTATUS
DxgkPresentCoreCopyDestinationSubRects(
    _In_ const RECT *DestinationRect,
    _In_reads_(SubRectCount) const RECT *InputSubRects,
    _In_ UINT SubRectCount,
    _Out_writes_(SubRectCapacity) RECT *OutputSubRects,
    _In_ UINT SubRectCapacity)
{
    UINT Index;

    if (!DxgkPresentCoreRectValid(DestinationRect) ||
        InputSubRects == NULL ||
        OutputSubRects == NULL ||
        SubRectCount == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (SubRectCount > DXGK_PRESENT_CORE_MAX_SUBRECTS ||
        SubRectCount > SubRectCapacity)
    {
        return STATUS_NOT_SUPPORTED;
    }

    for (Index = 0; Index < SubRectCount; ++Index)
    {
        if (!DxgkPresentCoreRectContained(DestinationRect,
                                         &InputSubRects[Index]))
        {
            return STATUS_INVALID_PARAMETER;
        }
    }
    RtlCopyMemory(OutputSubRects,
                  InputSubRects,
                  (SIZE_T)SubRectCount * sizeof(OutputSubRects[0]));
    return STATUS_SUCCESS;
}

/* Clip [*Low1, *High1] to [Low, High] and shrink [*Low2, *High2], which maps onto [Low, High], by the clipped share. */
FORCEINLINE
VOID
DxgkPresentCoreClipIntervals(
    _Inout_ LONG *Low1,
    _Inout_ LONG *High1,
    _Inout_ LONG *Low2,
    _Inout_ LONG *High2,
    _In_ LONG Low,
    _In_ LONG High)
{
    LONGLONG Length = (LONGLONG)High - Low;
    LONGLONG Length2;

    if (*Low1 < Low)
        *Low1 = Low;
    if (*High1 > High)
        *High1 = High;
    if ((LONGLONG)*High1 - *Low1 == Length || Length <= 0)
        return;
    Length2 = (LONGLONG)*High2 - *Low2;
    if (*Low1 > Low)
        *Low2 += (LONG)((Length + ((LONGLONG)*Low1 - Low) * Length2 - 1) / Length);
    if (*High1 < High)
        *High2 -= (LONG)((((LONGLONG)High - *High1) * Length2) / Length);
    if (*Low2 == *High2)
    {
        if ((LONGLONG)*Low1 - Low < (LONGLONG)High - *High1)
            *High2 += 1;
        else
            *Low2 -= 1;
    }
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreIntersectRect(
    _Out_ RECT *Result,
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    RECT Rect;

    Rect.left = max(First->left, Second->left);
    Rect.top = max(First->top, Second->top);
    Rect.right = min(First->right, Second->right);
    Rect.bottom = min(First->bottom, Second->bottom);
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
        return FALSE;
    *Result = Rect;
    return TRUE;
}

/*
 * Source and destination of a window Blt present.  The source starts as the
 * whole source allocation and the destination as the whole window client; a
 * valid SrcRect or DstRect (client relative) clips its side, and the clipped
 * part maps proportionally onto the other side.  FALSE: nothing to present.
 */
FORCEINLINE
BOOLEAN
DxgkPresentCoreComputeBltRects(
    _In_ ULONG SourceWidth,
    _In_ ULONG SourceHeight,
    _In_ ULONG ClientWidth,
    _In_ ULONG ClientHeight,
    _In_opt_ const RECT *SrcRect,
    _In_opt_ const RECT *DstRect,
    _Out_ RECT *Source,
    _Out_ RECT *Destination)
{
    RECT Src = {0, 0, (LONG)SourceWidth, (LONG)SourceHeight};
    RECT Dst = {0, 0, (LONG)ClientWidth, (LONG)ClientHeight};

    if (SourceWidth == 0 || SourceHeight == 0 || ClientWidth == 0 || ClientHeight == 0 ||
        SourceWidth > MAXLONG || SourceHeight > MAXLONG || ClientWidth > MAXLONG || ClientHeight > MAXLONG)
        return FALSE;
    if (SrcRect != NULL &&
        (Src.bottom <= SrcRect->top || SrcRect->bottom <= Src.top ||
         Src.right <= SrcRect->left || SrcRect->right <= Src.left ||
         SrcRect->bottom <= SrcRect->top || SrcRect->right <= SrcRect->left))
        return FALSE;
    if (DstRect != NULL &&
        (Dst.bottom <= DstRect->top || DstRect->bottom < 1 ||
         Dst.right <= DstRect->left || DstRect->right < 1 ||
         DstRect->bottom <= DstRect->top || DstRect->right <= DstRect->left))
        return FALSE;

    if (SrcRect != NULL && DstRect != NULL)
    {
        LONGLONG ScaleX = (((LONGLONG)DstRect->right - DstRect->left) << 16) / ((LONGLONG)SrcRect->right - SrcRect->left);
        LONGLONG ScaleY = (((LONGLONG)DstRect->bottom - DstRect->top) << 16) / ((LONGLONG)SrcRect->bottom - SrcRect->top);
        LONGLONG MapLeft, MapTop, MapRight, MapBottom;
        RECT Clip, Mapped, Back;

        if (ScaleX == 0 || ScaleY == 0 || !DxgkPresentCoreIntersectRect(&Clip, SrcRect, &Src))
            return FALSE;
        MapLeft = ((LONGLONG)Clip.left - SrcRect->left) * ScaleX + ((LONGLONG)DstRect->left << 16);
        MapTop = ((LONGLONG)Clip.top - SrcRect->top) * ScaleY + ((LONGLONG)DstRect->top << 16);
        MapRight = ((LONGLONG)Clip.right - SrcRect->right) * ScaleX + ((LONGLONG)DstRect->right << 16);
        MapBottom = ((LONGLONG)Clip.bottom - SrcRect->bottom) * ScaleY + ((LONGLONG)DstRect->bottom << 16);
        Mapped.left = (LONG)((MapLeft + 0xffff) >> 16);
        Mapped.top = (LONG)((MapTop + 0xffff) >> 16);
        Mapped.right = (LONG)(MapRight >> 16);
        Mapped.bottom = (LONG)(MapBottom >> 16);
        if (!DxgkPresentCoreIntersectRect(&Dst, &Mapped, &Dst))
            return FALSE;
        Back.left = Clip.left + (LONG)((((LONGLONG)Dst.left << 16) - MapLeft + ScaleX - 1) / ScaleX);
        Back.top = Clip.top + (LONG)((((LONGLONG)Dst.top << 16) - MapTop + ScaleY - 1) / ScaleY);
        Back.right = Clip.right + (LONG)((((LONGLONG)Dst.right << 16) - MapRight) / ScaleX);
        Back.bottom = Clip.bottom + (LONG)((((LONGLONG)Dst.bottom << 16) - MapBottom) / ScaleY);
        if (!DxgkPresentCoreIntersectRect(&Src, &Back, &Src))
            return FALSE;
    }
    else if (SrcRect != NULL)
    {
        DxgkPresentCoreClipIntervals(&Src.top, &Src.bottom, &Dst.top, &Dst.bottom, SrcRect->top, SrcRect->bottom);
        DxgkPresentCoreClipIntervals(&Src.left, &Src.right, &Dst.left, &Dst.right, SrcRect->left, SrcRect->right);
    }
    else if (DstRect != NULL)
    {
        DxgkPresentCoreClipIntervals(&Dst.top, &Dst.bottom, &Src.top, &Src.bottom, DstRect->top, DstRect->bottom);
        DxgkPresentCoreClipIntervals(&Dst.left, &Dst.right, &Src.left, &Src.right, DstRect->left, DstRect->right);
    }
    *Source = Src;
    *Destination = Dst;
    return TRUE;
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreClipToScreen(
    _Inout_ RECT *Source,
    _Inout_ RECT *Destination,
    _In_ const RECT *Screen,
    _Inout_updates_(*RectCount) RECT *Rects,
    _Inout_ PULONG RectCount)
{
    RECT Clipped;
    ULONGLONG Left, Top, Right, Bottom;
    LONGLONG SourceWidth = (LONGLONG)Source->right - Source->left;
    LONGLONG SourceHeight = (LONGLONG)Source->bottom - Source->top;
    LONGLONG Width = (LONGLONG)Destination->right - Destination->left;
    LONGLONG Height = (LONGLONG)Destination->bottom - Destination->top;
    ULONG Index, Count = 0;

    if (SourceWidth <= 0 || SourceHeight <= 0 || Width <= 0 || Height <= 0)
        return FALSE;

    Clipped.left = max(Destination->left, Screen->left);
    Clipped.top = max(Destination->top, Screen->top);
    Clipped.right = min(Destination->right, Screen->right);
    Clipped.bottom = min(Destination->bottom, Screen->bottom);
    if (Clipped.right <= Clipped.left || Clipped.bottom <= Clipped.top)
        return FALSE;

    Right = (LONGLONG)Clipped.right - Destination->left;
    Bottom = (LONGLONG)Clipped.bottom - Destination->top;
    Left = (LONGLONG)Clipped.left - Destination->left;
    Top = (LONGLONG)Clipped.top - Destination->top;
    Source->right = (LONG)(Source->left + (LONGLONG)((Right * SourceWidth + Width - 1) / Width));
    Source->bottom = (LONG)(Source->top + (LONGLONG)((Bottom * SourceHeight + Height - 1) / Height));
    Source->left = (LONG)(Source->left + (LONGLONG)(Left * SourceWidth / Width));
    Source->top = (LONG)(Source->top + (LONGLONG)(Top * SourceHeight / Height));
    *Destination = Clipped;

    for (Index = 0; Index < *RectCount; ++Index)
    {
        RECT Rect;

        Rect.left = max(Rects[Index].left, Clipped.left);
        Rect.top = max(Rects[Index].top, Clipped.top);
        Rect.right = min(Rects[Index].right, Clipped.right);
        Rect.bottom = min(Rects[Index].bottom, Clipped.bottom);
        if (Rect.right > Rect.left && Rect.bottom > Rect.top)
            Rects[Count++] = Rect;
    }
    *RectCount = Count;
    return Count != 0;
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreIsFullDestinationRegion(
    _In_ const RECT *DestinationRect,
    _In_reads_opt_(SubRectCount) const RECT *DestinationSubRects,
    _In_ UINT SubRectCount)
{
    return SubRectCount == 0 ||
           (SubRectCount == 1 &&
            DxgkPresentCoreRectEqual(DestinationRect,
                                     DestinationSubRects));
}

FORCEINLINE
NTSTATUS
DxgkPresentCoreCompleteUnsupportedOverlayCreate(
    _In_ NTSTATUS DeviceValidationStatus,
    _Out_ PUINT OverlayHandle)
{
    if (OverlayHandle == NULL)
        return STATUS_INVALID_PARAMETER;

    *OverlayHandle = 0;
    return NT_SUCCESS(DeviceValidationStatus)
               ? STATUS_NOT_SUPPORTED
               : DeviceValidationStatus;
}

/*
 * The v1 MPO capability query may report TRUE only when both miniport DDIs
 * and both user-facing KMT execution paths exist.  Internal scan-out use of
 * the MPO DDI alone is not a user-mode MPO implementation.
 */
FORCEINLINE
BOOLEAN
DxgkPresentCoreContextless(
    _In_ BOOLEAN SupportContextlessPresent,
    _In_ BOOLEAN Blt)
{
    return SupportContextlessPresent && !Blt;
}

FORCEINLINE
BOOLEAN
DxgkPresentCoreMpoV1Supported(
    _In_ ULONG ConfiguredLevel,
    _In_ BOOLEAN HasMiniportCheck,
    _In_ BOOLEAN HasMiniportPresent,
    _In_ BOOLEAN HasKmtCheck,
    _In_ BOOLEAN HasKmtPresent)
{
    return ConfiguredLevel >= 1300 &&
           HasMiniportCheck &&
           HasMiniportPresent &&
           HasKmtCheck &&
           HasKmtPresent;
}

/* A flip scans out its source allocation, so without an explicit source it goes to the one its primary was created for. */
FORCEINLINE
ULONG
DxgkPresentCoreResolveSource(
    _In_ BOOLEAN Flip,
    _In_ BOOLEAN Restricted,
    _In_ ULONG RequestedSourceId,
    _In_ BOOLEAN SourceIsPrimary,
    _In_ ULONG PrimarySourceId)
{
    if (Restricted)
        return RequestedSourceId;
    return Flip && SourceIsPrimary ? PrimarySourceId : 0;
}

/* The source of any other flip may belong to another adapter, so this adapter has no mode for it. */
FORCEINLINE
BOOLEAN
DxgkPresentCoreFlipTakesSourceMode(
    _In_ BOOLEAN Flip,
    _In_ BOOLEAN DesktopSource,
    _In_ BOOLEAN CompositorOwned,
    _In_ BOOLEAN PrimaryOfSource)
{
    return Flip && !DesktopSource && (CompositorOwned || PrimaryOfSource);
}

/* A source other than the desktop's scans out at its own mode; one without a mode shows nothing. */
FORCEINLINE
NTSTATUS
DxgkPresentCoreScanoutSize(
    _In_ BOOLEAN DesktopSource,
    _In_ BOOLEAN CompositorOwned,
    _In_ ULONG DesktopWidth,
    _In_ ULONG DesktopHeight,
    _In_ BOOLEAN SourceSizeKnown,
    _In_ ULONG SourceWidth,
    _In_ ULONG SourceHeight,
    _Out_ ULONG *Width,
    _Out_ ULONG *Height)
{
    *Width = 0;
    *Height = 0;
    if (DesktopSource)
    {
        *Width = DesktopWidth;
        *Height = DesktopHeight;
        return STATUS_SUCCESS;
    }
    if (!SourceSizeKnown || SourceWidth == 0 || SourceHeight == 0)
        return CompositorOwned ? STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE : STATUS_GRAPHICS_PRESENT_OCCLUDED;
    *Width = SourceWidth;
    *Height = SourceHeight;
    return STATUS_SUCCESS;
}

FORCEINLINE
VOID
DxgkPresentCoreDefaultRect(
    _In_ BOOLEAN RectGiven,
    _In_ const RECT *Given,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _Out_ RECT *Rect)
{
    if (RectGiven)
    {
        *Rect = *Given;
        return;
    }
    Rect->left = 0;
    Rect->top = 0;
    Rect->right = (LONG)Width;
    Rect->bottom = (LONG)Height;
}
