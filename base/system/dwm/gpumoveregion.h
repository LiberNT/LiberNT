/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Select a move candidate from a damaged compositor output
 * COPYRIGHT:   Copyright 2026 phsbcode <phsb@nsgpremier.com>
 */

#pragma once

#include <windows.h>
#include <libernt/dwmframe.h>

static inline BOOL
DwmFindMoveRegion(const RECT *Output, const POINT *Old, const POINT *Current,
                  const SIZE *Size, const RECT *Dirty, UINT DirtyCount, DWM_MOVE_RECT *Move)
{
    LONGLONG Width = (LONGLONG)Output->right - Output->left;
    LONGLONG Height = (LONGLONG)Output->bottom - Output->top;
    LONGLONG X = (LONGLONG)Current->x - Output->left;
    LONGLONG Y = (LONGLONG)Current->y - Output->top;
    LONGLONG Dx = (LONGLONG)Current->x - Old->x;
    LONGLONG Dy = (LONGLONG)Current->y - Old->y;
    LONGLONG Left = max(max(0LL, X), Dx);
    LONGLONG Top = max(max(0LL, Y), Dy);
    LONGLONG Right = min(min(Width, X + Size->cx), Width + Dx);
    LONGLONG Bottom = min(min(Height, Y + Size->cy), Height + Dy);
    RECT Bounds, Best = {0};
    LONGLONG BestArea = 0;

    if ((!Dx && !Dy) || Width > MAXLONG || Height > MAXLONG || Left >= Right || Top >= Bottom)
        return FALSE;

    SetRect(&Bounds, (LONG)Left, (LONG)Top, (LONG)Right, (LONG)Bottom);
    for (UINT Index = 0; Index < DirtyCount; ++Index)
    {
        RECT Part;
        if (IntersectRect(&Part, &Bounds, &Dirty[Index]))
        {
            LONGLONG Area = (LONGLONG)(Part.right - Part.left) * (Part.bottom - Part.top);
            if (Area > BestArea)
            {
                Best = Part;
                BestArea = Area;
            }
        }
    }
    if (!BestArea)
        return FALSE;

    Move->SourcePoint.x = (LONG)(Best.left - Dx);
    Move->SourcePoint.y = (LONG)(Best.top - Dy);
    Move->DestRect.left = Best.left;
    Move->DestRect.top = Best.top;
    Move->DestRect.right = Best.right;
    Move->DestRect.bottom = Best.bottom;
    return TRUE;
}
