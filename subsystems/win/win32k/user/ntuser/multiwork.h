/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where a dragged window may go and which screen edges snap it, over several monitors
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define MULTI_WORK_MAX_MONITORS 16
#define MULTI_WORK_NO_MONITOR   0xFFFFFFFFu

static __inline BOOL
MultiWorkHolds(const RECT *Rect, LONG x, LONG y)
{
    return x >= Rect->left && x < Rect->right && y >= Rect->top && y < Rect->bottom;
}

static __inline VOID
MultiWorkBounds(const RECT *Areas, ULONG Count, RECT *Bounds)
{
    ULONG i;

    if (Count == 0)
        return;
    *Bounds = Areas[0];
    for (i = 1; i < Count; i++)
    {
        Bounds->left = min(Bounds->left, Areas[i].left);
        Bounds->top = min(Bounds->top, Areas[i].top);
        Bounds->right = max(Bounds->right, Areas[i].right);
        Bounds->bottom = max(Bounds->bottom, Areas[i].bottom);
    }
}

static __inline BOOL
MultiWorkOtherHolds(const RECT *Monitors, ULONG Count, ULONG Skip, LONG x, LONG y)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (i != Skip && MultiWorkHolds(&Monitors[i], x, y))
            return TRUE;
    }
    return FALSE;
}

/* Duplicated displays share a rectangle, so the display's name decides before the overlap does */
static __inline ULONG
MultiWorkPickMonitor(const RECT *Monitors, const WCHAR *const *Names, ULONG Count, const RECT *Window, const WCHAR *Device)
{
    ULONG i, Best = MULTI_WORK_NO_MONITOR;
    LONGLONG BestArea = 0;
    RECT Part;

    for (i = 0; Device != NULL && Device[0] != 0 && i < Count; i++)
    {
        if (Names[i] != NULL && _wcsicmp(Names[i], Device) == 0)
            return i;
    }
    for (i = 0; i < Count; i++)
    {
        Part.left = max(Monitors[i].left, Window->left);
        Part.top = max(Monitors[i].top, Window->top);
        Part.right = min(Monitors[i].right, Window->right);
        Part.bottom = min(Monitors[i].bottom, Window->bottom);
        if (Part.right > Part.left && Part.bottom > Part.top &&
            (LONGLONG)(Part.right - Part.left) * (Part.bottom - Part.top) > BestArea)
        {
            BestArea = (LONGLONG)(Part.right - Part.left) * (Part.bottom - Part.top);
            Best = i;
        }
    }
    return Best;
}

/* An edge another monitor continues is crossed, not snapped to */
static __inline BOOL
MultiWorkSnapArea(const RECT *Monitors, const RECT *Work, ULONG Count, POINT pt, LONG Slack, RECT *Area)
{
    ULONG i;

    for (i = 0; i < Count && !MultiWorkHolds(&Monitors[i], pt.x, pt.y); i++)
        ;
    if (i == Count)
        return FALSE;
    if (pt.x <= Work[i].left + Slack && MultiWorkOtherHolds(Monitors, Count, i, Monitors[i].left - 1, pt.y))
        return FALSE;
    if (pt.x >= Work[i].right - 1 - Slack && MultiWorkOtherHolds(Monitors, Count, i, Monitors[i].right, pt.y))
        return FALSE;
    if (pt.y <= Work[i].top + Slack && MultiWorkOtherHolds(Monitors, Count, i, pt.x, Monitors[i].top - 1))
        return FALSE;
    *Area = Work[i];
    return TRUE;
}

/* A maximized window that kept the default size and place fills the work area of its monitor, its borders outside */
static __inline VOID
MultiWorkAdaptMaximized(const RECT *Work, const SIZE *Borders, const POINT *DefaultSize, const POINT *DefaultPosition, POINT *Size,
                        POINT *Position)
{
    if (Size->x == DefaultSize->x && Size->y == DefaultSize->y)
    {
        Size->x = (Work->right - Work->left) + 2 * Borders->cx;
        Size->y = (Work->bottom - Work->top) + 2 * Borders->cy;
    }
    if (Position->x == DefaultPosition->x && Position->y == DefaultPosition->y)
    {
        Position->x = Work->left - Borders->cx;
        Position->y = Work->top - Borders->cy;
    }
}

/* A distance on one monitor in proportion on another, a shrinking one a pixel short as on Windows 11 */
static __inline LONG
MultiWorkCarryDistance(LONG Distance, LONG From, LONG To)
{
    LONGLONG Change = (LONGLONG)Distance * (To > From ? To - From : From - To);

    if (Distance <= 0)
        return 0;
    Change = (Change + From / 2) / From;
    return To >= From ? (LONG)(Distance + Change) : Distance - (LONG)max(0, Change - 1);
}

/* The saved place of a window follows it to another monitor; its invisible borders may leave the work area */
static __inline VOID
MultiWorkCarryPlace(const RECT *From, const RECT *To, const RECT *ToWork, const SIZE *Borders, RECT *Place)
{
    LONG Width = Place->right - Place->left, Height = Place->bottom - Place->top;
    LONG MaxWidth = ToWork->right - ToWork->left + 2 * Borders->cx, MaxHeight = ToWork->bottom - ToWork->top + Borders->cy;

    if (Width > MaxWidth && Height > MaxHeight)
    {
        Place->left = ToWork->left + 1;
        Place->top = ToWork->top + 1;
        Place->right = ToWork->right - 1;
        Place->bottom = ToWork->bottom - 1;
        return;
    }
    Width = min(Width, MaxWidth);
    Height = min(Height, MaxHeight);
    Place->left = To->left + MultiWorkCarryDistance(Place->left + Borders->cx - From->left, From->right - From->left,
                                                    To->right - To->left);
    Place->left = max(ToWork->left, min(Place->left, ToWork->left + MaxWidth - Width)) - Borders->cx;
    Place->top = To->top + MultiWorkCarryDistance(Place->top - From->top, From->bottom - From->top, To->bottom - To->top);
    Place->top = max(ToWork->top, min(Place->top, ToWork->top + MaxHeight - Height));
    Place->right = Place->left + Width;
    Place->bottom = Place->top + Height;
}
