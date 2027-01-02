/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The rectangle routines of user32, for the included source of a user-mode component
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTUSER32_H
#define _HOSTUSER32_H

#include <hostcheck.h>

#ifndef HOST_WEAK
#define HOST_WEAK __attribute__((weak))
#endif
#ifdef __cplusplus
extern "C" {
#endif

HOST_WEAK BOOL WINAPI
SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

HOST_WEAK BOOL WINAPI SetRectEmpty(LPRECT Rect) { return SetRect(Rect, 0, 0, 0, 0); }
HOST_WEAK BOOL WINAPI CopyRect(LPRECT Target, const RECT *Source) { *Target = *Source; return TRUE; }
HOST_WEAK BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->right <= Rect->left || Rect->bottom <= Rect->top; }

HOST_WEAK BOOL WINAPI
EqualRect(const RECT *First, const RECT *Second)
{
    return First->left == Second->left && First->top == Second->top &&
           First->right == Second->right && First->bottom == Second->bottom;
}

HOST_WEAK BOOL WINAPI
PtInRect(const RECT *Rect, POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}

HOST_WEAK BOOL WINAPI
OffsetRect(LPRECT Rect, int X, int Y)
{
    return SetRect(Rect, Rect->left + X, Rect->top + Y, Rect->right + X, Rect->bottom + Y);
}

HOST_WEAK BOOL WINAPI
InflateRect(LPRECT Rect, int X, int Y)
{
    return SetRect(Rect, Rect->left - X, Rect->top - Y, Rect->right + X, Rect->bottom + Y);
}

HOST_WEAK BOOL WINAPI
IntersectRect(LPRECT Target, const RECT *First, const RECT *Second)
{
    RECT Result;

    SetRect(&Result, max(First->left, Second->left), max(First->top, Second->top),
            min(First->right, Second->right), min(First->bottom, Second->bottom));
    if (IsRectEmpty(First) || IsRectEmpty(Second) || IsRectEmpty(&Result))
    {
        SetRectEmpty(Target);
        return FALSE;
    }
    *Target = Result;
    return TRUE;
}

#ifdef __cplusplus
}
#endif

#endif
