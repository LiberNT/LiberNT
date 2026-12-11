/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where a dragged window may go and which screen edges snap it, over several monitors
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define MULTI_WORK_MAX_MONITORS 16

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
