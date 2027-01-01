/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decides how the Direct3D compositor lays out its outputs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#include <libernt/displayscale.h>
#ifndef ASSERT
#include <assert.h>
#define ASSERT(Condition) assert(Condition)
#endif
#include <libernt/displayrotate.h>

static __inline BOOL
DwmGpuSameRect(const RECT *A, const RECT *B)
{
    return A->left == B->left && A->top == B->top && A->right == B->right && A->bottom == B->bottom;
}

/* The pixels an output of the scanout size shows a part of its desktop with, turned and fitted into the picture; the filter reads one pixel beyond the part */
static __inline void
DwmGpuPicturePart(const SIZEL *Desktop, ULONG Turn, const RECTL *Picture, const RECT *Part, RECT *Shown)
{
    RECTL Rect = {max(Part->left - 1, 0), max(Part->top - 1, 0), min(Part->right + 1, Desktop->cx), min(Part->bottom + 1, Desktop->cy)};
    RECTL Scaled;
    SIZEL Turned;

    DisplayTurnRect(Turn, Desktop, &Rect, &Rect);
    DisplayTurnSize(Turn, Desktop, &Turned);
    MultiScaleRect(&Turned, Picture, &Rect, &Scaled);
    Shown->left = Scaled.left;
    Shown->top = Scaled.top;
    Shown->right = Scaled.right;
    Shown->bottom = Scaled.bottom;
}

/* Canvas[0] is the primary monitor's part of the canvas, then each other monitor in order. */
static __inline BOOL
DwmGpuLayoutKept(LONG Width, LONG Height, LONG NewWidth, LONG NewHeight, const RECT *Output, const WCHAR *OutputDevice, ULONG OutputTurn,
                 const RECT *Extras, const WCHAR (*ExtraDevices)[CCHDEVICENAME], const ULONG *ExtraTurns, ULONG ExtraCount,
                 const RECT *Canvas, const WCHAR (*CanvasDevices)[CCHDEVICENAME], const ULONG *CanvasTurns, ULONG CanvasCount)
{
    ULONG Index;

    if (Width != NewWidth || Height != NewHeight || CanvasCount == 0 || CanvasCount - 1 != ExtraCount ||
        !DwmGpuSameRect(Output, &Canvas[0]) || lstrcmpiW(OutputDevice, CanvasDevices[0]) != 0 || OutputTurn != CanvasTurns[0])
        return FALSE;
    for (Index = 0; Index < ExtraCount; ++Index)
    {
        if (!DwmGpuSameRect(&Extras[Index], &Canvas[Index + 1]) ||
            lstrcmpiW(ExtraDevices[Index], CanvasDevices[Index + 1]) != 0 || ExtraTurns[Index] != CanvasTurns[Index + 1])
            return FALSE;
    }
    return TRUE;
}

/* Duplicated displays are one monitor: an adapter scans the main display out only when the output it lists is that display. */
static __inline BOOL
DwmGpuScansOutMainDisplay(BOOL ScansOut, const WCHAR *OutputDevice, const WCHAR *MainDevice)
{
    return ScansOut && lstrcmpiW(OutputDevice, MainDevice) == 0;
}

/* A GPU with its own memory composes a main display it lists but does not scan out, and that display's adapter presents a copy */
static __inline BOOL
DwmGpuComposesForScanoutDevice(BOOL ScansOut, ULONGLONG DedicatedVideoMemory)
{
    return !ScansOut && DedicatedVideoMemory != 0;
}

/* A monitor of an adapter that cannot render, such as Basic Display, or that has no Direct3D driver is composed by the software renderer. */
static __inline BOOL
DwmGpuOutputNeedsSoftwareRenderer(BOOL AdapterTypeKnown, BOOL RenderSupported, BOOL HasDriver)
{
    return !HasDriver || (AdapterTypeKnown && !RenderSupported);
}

static __inline const char *
DwmGpuBackendName(BOOL Software, BOOL RenderSupported)
{
    if (Software)
        return "software";
    return RenderSupported ? "hardware" : "unknown";
}
