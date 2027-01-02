/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The separate parts of the screen a frame draws again
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include "gpublurdamage.h"

/* Disjoint rectangles repaired separately, so distant damage does not
 * redraw everything between it. */
typedef struct _DWM_REPAIR_SET
{
    RECT Parts[16];
    ULONG Count;
} DWM_REPAIR_SET;

static inline LONGLONG
DwmRepairArea(const RECT *Rect)
{
    return (LONGLONG)(Rect->right - Rect->left) * (Rect->bottom - Rect->top);
}

/* The pixels of Rect the set holds */
static inline LONGLONG
DwmRepairHeld(const DWM_REPAIR_SET *Set, const RECT *Rect)
{
    LONGLONG Held = 0;
    ULONG Index;
    RECT Part;

    for (Index = 0; Index < Set->Count; ++Index)
    {
        if (IntersectRect(&Part, &Set->Parts[Index], Rect))
            Held += DwmRepairArea(&Part);
    }
    return Held;
}

/* Adds a rectangle as one part with every part it touches. A full set
 * absorbs it into the part whose union grows least. */
static inline void
DwmRepairMerge(DWM_REPAIR_SET *Set, RECT Rect)
{
    ULONG Index, Best = 0;
    LONGLONG BestGrowth = 0;

    for (;;)
    {
        for (Index = 0; Index < Set->Count;)
        {
            const RECT Part = Set->Parts[Index];

            if (Part.left <= Rect.right && Rect.left <= Part.right &&
                Part.top <= Rect.bottom && Rect.top <= Part.bottom)
            {
                DwmGpuDamageUnion(&Rect, &Part);
                Set->Parts[Index] = Set->Parts[--Set->Count];
                Index = 0;
            }
            else
            {
                ++Index;
            }
        }
        if (Set->Count < ARRAYSIZE(Set->Parts))
        {
            Set->Parts[Set->Count++] = Rect;
            return;
        }
        for (Index = 0; Index < Set->Count; ++Index)
        {
            RECT Union = Set->Parts[Index];
            LONGLONG Growth;

            DwmGpuDamageUnion(&Union, &Rect);
            Growth = DwmRepairArea(&Union) - DwmRepairArea(&Set->Parts[Index]) - DwmRepairArea(&Rect);
            if (Index == 0 || Growth < BestGrowth)
            {
                Best = Index;
                BestGrowth = Growth;
            }
        }
        DwmGpuDamageUnion(&Rect, &Set->Parts[Best]);
        Set->Parts[Best] = Set->Parts[--Set->Count];
    }
}

/* Adds what lies outside every part, without joining parts again: each rest
 * is smaller than Rect, so this ends. */
static inline void
DwmRepairAddRest(DWM_REPAIR_SET *Set, RECT Rect)
{
    ULONG Index;
    RECT Both;

    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
        return;
    for (Index = 0; Index < Set->Count; ++Index)
    {
        const RECT Outer = Rect;
        RECT Side;

        if (!IntersectRect(&Both, &Set->Parts[Index], &Rect))
            continue;
        SetRect(&Side, Outer.left, Outer.top, Outer.right, Both.top);
        DwmRepairAddRest(Set, Side);
        SetRect(&Side, Outer.left, Both.bottom, Outer.right, Outer.bottom);
        DwmRepairAddRest(Set, Side);
        SetRect(&Side, Outer.left, Both.top, Both.left, Both.bottom);
        DwmRepairAddRest(Set, Side);
        SetRect(&Side, Both.right, Both.top, Outer.right, Both.bottom);
        DwmRepairAddRest(Set, Side);
        return;
    }
    if (Set->Count < ARRAYSIZE(Set->Parts))
        Set->Parts[Set->Count++] = Rect;
    else
        DwmRepairMerge(Set, Rect);
}

/* Adds a rectangle to a repair set. It becomes one part with a part it
 * touches when their union holds little more than both; only what lies
 * outside any other part is added beside it. */
static inline void
DwmRepairAdd(DWM_REPAIR_SET *Set, RECT Rect)
{
    ULONG Index;
    RECT Both;

    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
        return;
    for (Index = 0; Index < Set->Count;)
    {
        const RECT Part = Set->Parts[Index];
        LONGLONG Union, Waste;
        RECT Whole = Part;

        if (Part.left > Rect.right || Rect.left > Part.right || Part.top > Rect.bottom || Rect.top > Part.bottom)
        {
            ++Index;
            continue;
        }
        DwmGpuDamageUnion(&Whole, &Rect);
        Union = DwmRepairArea(&Whole);
        Waste = Union - DwmRepairArea(&Part) - DwmRepairArea(&Rect);
        if (IntersectRect(&Both, &Part, &Rect))
            Waste += DwmRepairArea(&Both);
        if (Waste > Union / 8)
        {
            ++Index;
            continue;
        }
        Rect = Whole;
        Set->Parts[Index] = Set->Parts[--Set->Count];
        Index = 0;
    }
    DwmRepairAddRest(Set, Rect);
}

/* Adds each capture the set touches whole, so that no capture reads pixels
 * this frame does not draw again. */
static inline void
DwmRepairExpandBlur(DWM_REPAIR_SET *Set, LONG Width, LONG Height, const DWM_WIN *Windows, ULONG Count,
                    LONG OriginX, LONG OriginY, ULONG BlurRadius, const RECTL *BlurRects,
                    ULONG BlurRectCount, const BOOL *CachedCapture)
{
    BOOL Changed;
    ULONG Index, Capture;

    do
    {
        Changed = FALSE;
        for (Index = 0; Index < Count; ++Index)
        {
            RECT Captures[2];
            ULONG CaptureCount;
            const DWM_WIN *Window = &Windows[Index];
            const RECTL *Rects;

            if (CachedCapture != NULL && CachedCapture[Index])
                continue;
            Rects = DwmGpuWindowBlurRects(Window, BlurRects, BlurRectCount);
            CaptureCount = DwmGpuWindowCaptures(Window, Width, Height, OriginX, OriginY, BlurRadius, Rects, Captures);
            for (Capture = 0; Capture < CaptureCount; ++Capture)
            {
                LONGLONG Held = DwmRepairHeld(Set, &Captures[Capture]);

                if (Held == 0 || Held == DwmRepairArea(&Captures[Capture]))
                    continue;
                DwmRepairAdd(Set, Captures[Capture]);
                Changed = TRUE;
            }
        }
    } while (Changed);
}
