/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of a software pointer that lies on the surface it is drawn on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* The surface rectangle a pointer at x,y covers and the matching point of the pointer bitmap, or FALSE when it covers none */
static __inline BOOL
MousePointerSurfaceRect(
    LONG x,
    LONG y,
    const POINTL *HotSpot,
    const SIZEL *Size,
    const SIZEL *Surface,
    RECTL *prclSurface,
    POINTL *pptlPointer)
{
    LONG Left = x - HotSpot->x, Top = y - HotSpot->y;

    prclSurface->left = max(Left, 0);
    prclSurface->top = max(Top, 0);
    prclSurface->right = min(Left + Size->cx, Surface->cx);
    prclSurface->bottom = min(Top + Size->cy, Surface->cy);
    pptlPointer->x = prclSurface->left - Left;
    pptlPointer->y = prclSurface->top - Top;
    return prclSurface->left < prclSurface->right && prclSurface->top < prclSurface->bottom;
}
