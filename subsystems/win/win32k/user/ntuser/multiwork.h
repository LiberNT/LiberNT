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
