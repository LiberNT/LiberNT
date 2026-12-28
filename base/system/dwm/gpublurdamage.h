/* SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif193@gmail.com>
 */

/* Reconstruct a blur's complete lower scene before sampling a damaged buffer. */
#pragma once

#include "material.h"
#include "backdrop.h"

static inline BOOL
DwmGpuDamageIntersects(const RECT *A, const RECT *B)
{
    return A->left < B->right && B->left < A->right &&
           A->top < B->bottom && B->top < A->bottom;
}

static inline BOOL
DwmGpuDamageBounds(RECT *Bounds, LONG Width, LONG Height,
                    LONGLONG Left, LONGLONG Top, LONGLONG Right, LONGLONG Bottom)
{
    Bounds->left = (LONG)max(0, min(Width, Left));
    Bounds->top = (LONG)max(0, min(Height, Top));
    Bounds->right = (LONG)max(0, min(Width, Right));
    Bounds->bottom = (LONG)max(0, min(Height, Bottom));
    return Bounds->left < Bounds->right && Bounds->top < Bounds->bottom;
}

static inline BOOL
DwmGpuDamageIncludeCapture(RECT *Damage, const RECT *Capture)
{
    RECT Before = *Damage;

    if (!DwmGpuDamageIntersects(Damage, Capture))
        return FALSE;
    Damage->left = min(Damage->left, Capture->left);
    Damage->top = min(Damage->top, Capture->top);
    Damage->right = max(Damage->right, Capture->right);
    Damage->bottom = max(Damage->bottom, Capture->bottom);
    return Before.left != Damage->left || Before.top != Damage->top ||
           Before.right != Damage->right || Before.bottom != Damage->bottom;
}

static inline void
DwmGpuDamageUnion(RECT *Damage, const RECT *Bounds)
{
    if (Bounds->left >= Bounds->right || Bounds->top >= Bounds->bottom)
        return;
    if (Damage->left >= Damage->right || Damage->top >= Damage->bottom)
        *Damage = *Bounds;
    else
    {
        Damage->left = min(Damage->left, Bounds->left);
        Damage->top = min(Damage->top, Bounds->top);
        Damage->right = max(Damage->right, Bounds->right);
        Damage->bottom = max(Damage->bottom, Bounds->bottom);
    }
}

static inline BOOL
DwmGpuBlurRegionRect(const DWM_WIN *Window, const RECTL *Region, LONG OriginX, LONG OriginY,
                     LONG Width, LONG Height, RECT *Rect)
{
    DWM_GPU_WINDOW_GEOMETRY Geometry;

    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return FALSE;
    return DwmGpuDamageBounds(Rect, Width, Height,
        Geometry.Left + DwmGpuScaleWindowEdge(max(Region->left, 0), Window->cx, Geometry.Width),
        Geometry.Top + DwmGpuScaleWindowEdge(max(Region->top, 0), Window->cy, Geometry.Height),
        Geometry.Left + DwmGpuScaleWindowEdge(min(Region->right, Window->cx), Window->cx, Geometry.Width),
        Geometry.Top + DwmGpuScaleWindowEdge(min(Region->bottom, Window->cy), Window->cy, Geometry.Height));
}

/* The canvas area a backdrop filters. BlurRects are the window's own blur regions. */
static inline BOOL
DwmGpuBackdropCapture(const DWM_WIN *Window, const DWM_BACKDROP_PLAN *Plan, const RECTL *BlurRects,
                      LONG OriginX, LONG OriginY, LONG Width, LONG Height, RECT *Capture)
{
    LONG Reach = (Plan->Filter & ~DWM_BACKDROP_FILTER_RADIUS) ? 0 : (LONG)Plan->BlurRadius;
    DWM_GPU_WINDOW_GEOMETRY Geometry;

    if (Plan->Effect == DwmBackdropEffectBlurBehind)
    {
        RECTL Whole = {0, 0, Window->cx, Window->cy};
        ULONG Count = Window->BlurRectCount, Index;
        RECT Union = {0};

        if (Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW)
        {
            BlurRects = &Whole;
            Count = 1;
        }
        for (Index = 0; BlurRects != NULL && Index < Count; ++Index)
        {
            RECT Part;

            if (DwmGpuBlurRegionRect(Window, &BlurRects[Index], OriginX, OriginY, Width, Height, &Part))
                DwmGpuDamageUnion(&Union, &Part);
        }
        return Union.right > Union.left && Union.bottom > Union.top &&
               DwmGpuDamageBounds(Capture, Width, Height,
                                  (LONGLONG)Union.left - Reach, (LONGLONG)Union.top - Reach,
                                  (LONGLONG)Union.right + Reach, (LONGLONG)Union.bottom + Reach);
    }
    return DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry) &&
           DwmGpuDamageBounds(Capture, Width, Height, Geometry.Left - Reach, Geometry.Top - Reach,
                              Geometry.Left + Geometry.Width + Reach, Geometry.Top + Geometry.Height + Reach);
}

/* The filter and area of a backdrop that an earlier result can serve whole.
 * A visual tree can blur again over what its window just drew. */
static inline BOOL
DwmGpuServableCapture(const DWM_WIN *Window, const RECTL *BlurRects, ULONG BlurRadius,
                      LONG OriginX, LONG OriginY, LONG Width, LONG Height, ULONG *Filter, RECT *Capture)
{
    DWM_BACKDROP_PLAN Plan;

    if (Window->AnimFlags != 0 || Window->DCompTargetFlags != 0 ||
        !DwmBackdropPlanNeedsLowerSceneCapture(Window, BlurRadius, NULL))
        return FALSE;
    DwmBackdropEvaluatePlan(Window, BlurRadius, &Plan);
    *Filter = Plan.Filter;
    return DwmGpuBackdropCapture(Window, &Plan, BlurRects, OriginX, OriginY, Width, Height, Capture);
}

static inline const RECTL *
DwmGpuWindowBlurRects(const DWM_WIN *Window, const RECTL *Rects, ULONG Count)
{
    if (!Rects || !Window->BlurRectCount || Window->BlurRectBase >= Count ||
        Window->BlurRectCount > Count - Window->BlurRectBase)
        return NULL;
    return Rects + Window->BlurRectBase;
}

/* The canvas areas a window's backdrop reads, at most one for its frame and one for its client */
static inline ULONG
DwmGpuWindowCaptures(const DWM_WIN *Window, LONG Width, LONG Height, LONG OriginX, LONG OriginY, ULONG BlurRadius,
                     const RECTL *BlurRects, RECT Captures[2])
{
    DWM_GPU_WINDOW_GEOMETRY Geometry, Client;
    DWM_BACKDROP_PLAN Plan;
    ULONG Count = 0;
    LONG Radius;

    DwmBackdropEvaluatePlan(Window, BlurRadius, &Plan);
    if (Plan.Policy != DwmBackdropPolicyFullBlur || Plan.Source != DwmBackdropSourceLowerScene ||
        Plan.BlurRadius == 0 ||
        !DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return 0;
    if (BlurRects && Plan.Effect == DwmBackdropEffectBlurBehind &&
        Window->AnimFlags == 0 && Window->DCompTargetFlags == 0)
        return DwmGpuBackdropCapture(Window, &Plan, BlurRects, OriginX, OriginY, Width, Height, &Captures[0]);
    Radius = (LONG)Plan.BlurRadius;
    if (DwmGpuDamageBounds(&Captures[Count], Width, Height,
            Geometry.Left - Radius, Geometry.Top - Radius,
            Geometry.Left + Geometry.Width + Radius, Geometry.Top + Geometry.Height + Radius))
        ++Count;
    if (Window->BackdropType == DWM_BACKDROP_TRANSIENT &&
        Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW &&
        Window->DxGlobalShare != 0 && Window->DxUpdateId != 0 &&
        DwmGpuClientGeometry(Window, &Geometry, &Client) &&
        DwmGpuDamageBounds(&Captures[Count], Width, Height,
            Client.Left - Radius, Client.Top - Radius,
            Client.Left + Client.Width + Radius, Client.Top + Client.Height + Radius))
        ++Count;
    return Count;
}

static inline void
DwmGpuDamageExpandBlur(RECT *Damage, LONG Width, LONG Height,
                       const DWM_WIN *Windows, ULONG Count,
                       LONG OriginX, LONG OriginY, ULONG BlurRadius,
                       const BOOL *CachedCapture)
{
    BOOL Changed;
    ULONG Index;

    /* A captured rectangle must contain only the current lower scene, not
     * preserved pixels from upper windows in the previous composed frame.
     * Include complete captures, then close over overlapping captures. Each
     * expansion adds a bounded rectangle; the union reaches a fixed point. */
    do
    {
        Changed = FALSE;
        for (Index = 0; Index < Count; ++Index)
        {
            RECT Captures[2];
            ULONG Capture, CaptureCount;

            /* The caller retains this exact filtered result for the whole
             * frame, so drawing it does not sample the composition buffer. */
            if (CachedCapture != NULL && CachedCapture[Index])
                continue;
            CaptureCount = DwmGpuWindowCaptures(&Windows[Index], Width, Height, OriginX, OriginY, BlurRadius, NULL, Captures);
            for (Capture = 0; Capture < CaptureCount; ++Capture)
                Changed |= DwmGpuDamageIncludeCapture(Damage, &Captures[Capture]);
        }
    } while (Changed);
}
