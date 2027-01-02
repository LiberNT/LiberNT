/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The windows arranged on a half, a quarter or the full height of a work area
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "multiwork.h"

/* The sides of the work area a window is held at: one of LEFT and RIGHT is a half, with TOP or BOTTOM a quarter, and
 * TOP with BOTTOM the full height at the window's own left and right, and LEFT with RIGHT and one of TOP and BOTTOM the
 * upper or lower half. TOP alone is only a zone: it maximizes */
#define W32K_ARRANGE_LEFT 0x01
#define W32K_ARRANGE_RIGHT 0x02
#define W32K_ARRANGE_TOP 0x04
#define W32K_ARRANGE_BOTTOM 0x08
#define W32K_ARRANGE_SIDES (W32K_ARRANGE_LEFT | W32K_ARRANGE_RIGHT)
#define W32K_ARRANGE_TALL (W32K_ARRANGE_TOP | W32K_ARRANGE_BOTTOM)

/* The zones a dragged window is arranged from, in pixels at 96 DPI as measured on Windows 11 */
#define W32K_ARRANGE_SIDE_ZONE 64
#define W32K_ARRANGE_TOP_ZONE 8
#define W32K_ARRANGE_CORNER_ZONE 139
/* How far down an arranged window is dragged before it gets its normal size back; to the sides it only slides */
#define W32K_ARRANGE_PULL 35

static __inline
BOOLEAN
W32kIsArrangement(
    _In_ ULONG Arrangement)
{
    if (Arrangement & ~(W32K_ARRANGE_SIDES | W32K_ARRANGE_TALL))
        return FALSE;
    if (Arrangement == W32K_ARRANGE_TALL)
        return TRUE;
    if ((Arrangement & W32K_ARRANGE_SIDES) == W32K_ARRANGE_SIDES)
        return (Arrangement & W32K_ARRANGE_TALL) == W32K_ARRANGE_TOP || (Arrangement & W32K_ARRANGE_TALL) == W32K_ARRANGE_BOTTOM;
    return ((Arrangement & W32K_ARRANGE_SIDES) == W32K_ARRANGE_LEFT || (Arrangement & W32K_ARRANGE_SIDES) == W32K_ARRANGE_RIGHT) &&
           (Arrangement & W32K_ARRANGE_TALL) != W32K_ARRANGE_TALL;
}

/* An edge that another monitor continues is crossed and arranges nothing */
static __inline
ULONG
W32kArrangeZone(
    _In_reads_(Count) const RECT *Monitors,
    _In_reads_(Count) const RECT *Work,
    _In_ ULONG Count,
    _In_ POINT Point,
    _In_ ULONG Dpi,
    _Out_ PRECT Area)
{
    LONG Side = W32K_ARRANGE_SIDE_ZONE * (LONG)Dpi / USER_DEFAULT_SCREEN_DPI;
    LONG Top = W32K_ARRANGE_TOP_ZONE * (LONG)Dpi / USER_DEFAULT_SCREEN_DPI;
    LONG Corner = W32K_ARRANGE_CORNER_ZONE * (LONG)Dpi / USER_DEFAULT_SCREEN_DPI;
    const RECT *Monitor;
    ULONG Zone = 0;
    ULONG Index;
    BOOLEAN Left;
    BOOLEAN Right;

    RtlZeroMemory(Area, sizeof(*Area));
    for (Index = 0; Index < Count; Index++)
    {
        if (MultiWorkHolds(&Monitors[Index], Point.x, Point.y))
            break;
    }
    if (Index == Count)
        return 0;
    Monitor = &Monitors[Index];
    *Area = Work[Index];
    Left = !MultiWorkOtherHolds(Monitors, Count, Index, Monitor->left - 1, Point.y);
    Right = !MultiWorkOtherHolds(Monitors, Count, Index, Monitor->right, Point.y);

    if (Left && Point.x < Area->left + Side)
        Zone = W32K_ARRANGE_LEFT;
    else if (Right && Point.x >= Area->right - Side)
        Zone = W32K_ARRANGE_RIGHT;
    if (Zone != 0)
    {
        if (Point.y < Area->top + Corner)
            Zone |= W32K_ARRANGE_TOP;
        else if (Point.y >= Area->bottom - Corner)
            Zone |= W32K_ARRANGE_BOTTOM;
        return Zone;
    }
    if (Point.y >= Area->top + Top || MultiWorkOtherHolds(Monitors, Count, Index, Point.x, Monitor->top - 1))
        return 0;
    Zone = W32K_ARRANGE_TOP;
    if (Left && Point.x < Area->left + Corner)
        Zone |= W32K_ARRANGE_LEFT;
    else if (Right && Point.x >= Area->right - Corner)
        Zone |= W32K_ARRANGE_RIGHT;
    return Zone;
}

/* Rect is the place of the window; a window wider or higher than its part keeps to the edges it is held at */
static __inline
VOID
W32kArrangeRect(
    _In_ const RECT *Area,
    _In_ ULONG Arrangement,
    _In_ const POINT *MinTrack,
    _Inout_ PRECT Rect)
{
    LONG Width = max((Area->right - Area->left) / 2, MinTrack->x);
    LONG Height = max((Area->bottom - Area->top) / 2, MinTrack->y);

    ASSERT(W32kIsArrangement(Arrangement));

    if ((Arrangement & W32K_ARRANGE_SIDES) == W32K_ARRANGE_SIDES)
    {
        Rect->left = Area->left;
        Rect->right = max(Area->right, Area->left + MinTrack->x);
    }
    else if (Arrangement & W32K_ARRANGE_LEFT)
    {
        Rect->left = Area->left;
        Rect->right = Area->left + Width;
    }
    else if (Arrangement & W32K_ARRANGE_RIGHT)
    {
        Rect->left = Area->right - Width;
        Rect->right = Area->right;
    }
    Rect->top = Area->top;
    Rect->bottom = max(Area->bottom, Area->top + MinTrack->y);
    if ((Arrangement & W32K_ARRANGE_TALL) == W32K_ARRANGE_TOP)
        Rect->bottom = Area->top + Height;
    else if ((Arrangement & W32K_ARRANGE_TALL) == W32K_ARRANGE_BOTTOM)
        Rect->top = Rect->bottom - Height;
}

BOOLEAN W32kIsWindowArranged(_In_ PW32K_WINDOW Window);
BOOLEAN W32kMayArrange(_In_ PW32K_WINDOW Window, _In_ UINT Setting);
ULONG W32kArrangeZoneAt(_In_ POINT Point, _Out_ PRECT Area);
VOID W32kArrangeWindow(_Inout_ PW32K_WINDOW Window, _In_ ULONG Arrangement, _In_ const RECT *Area, _In_ const POINT *MinTrack, _In_ const RECT *Normal);
VOID W32kForgetArrangement(_Inout_ PW32K_WINDOW Window);
VOID W32kArrangeByKey(_Inout_ PW32K_WINDOW Window, _In_ UINT Vk);
BOOLEAN W32kArrangeKey(_In_ UCHAR Vk, _In_ UINT Modifiers);
BOOLEAN W32kPostArrangeEvent(_In_ PW32K_WINDOW Window, _In_ UINT Vk);
BOOLEAN W32kToggleTallWindow(_Inout_ PW32K_WINDOW Window);
