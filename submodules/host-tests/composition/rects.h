/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The rectangle functions of user32 for tests that run the compositor's loop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
    return TRUE;
}

BOOL WINAPI SetRectEmpty(LPRECT Rect) { return SetRect(Rect, 0, 0, 0, 0); }
BOOL WINAPI IsRectEmpty(const RECT *Rect) { return Rect->left >= Rect->right || Rect->top >= Rect->bottom; }
BOOL WINAPI EqualRect(const RECT *First, const RECT *Second) { return memcmp(First, Second, sizeof(*First)) == 0; }
BOOL WINAPI OffsetRect(LPRECT Rect, int X, int Y) { return SetRect(Rect, Rect->left + X, Rect->top + Y, Rect->right + X, Rect->bottom + Y); }

BOOL WINAPI IntersectRect(LPRECT Rect, const RECT *First, const RECT *Second)
{
    SetRect(Rect, max(First->left, Second->left), max(First->top, Second->top), min(First->right, Second->right),
            min(First->bottom, Second->bottom));
    if (!IsRectEmpty(Rect))
        return TRUE;
    SetRectEmpty(Rect);
    return FALSE;
}

BOOL WINAPI UnionRect(LPRECT Rect, const RECT *First, const RECT *Second)
{
    if (IsRectEmpty(First) || IsRectEmpty(Second))
        *Rect = IsRectEmpty(First) ? *Second : *First;
    else
        SetRect(Rect, min(First->left, Second->left), min(First->top, Second->top), max(First->right, Second->right),
                max(First->bottom, Second->bottom));
    if (!IsRectEmpty(Rect))
        return TRUE;
    SetRectEmpty(Rect);
    return FALSE;
}
