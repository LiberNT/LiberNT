/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Explorer and compositor desktop preview activation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#define DWM_SETTINGS_PEEK (WM_USER + 2)
#define DWM_PROP_PEEK_DESKTOP L"LiberNT.Dwm.PeekDesktop"

static inline BOOL
DwmDesktopButtonHit(const RECT *Button, const RECT *Taskbar, POINT Point, INT EdgeX, INT EdgeY)
{
    RECT Area = *Button;

    if (IsRectEmpty(Button) || !PtInRect(Taskbar, Point))
        return FALSE;
    InflateRect(&Area, max(EdgeX, 1), max(EdgeY, 1));
    return PtInRect(&Area, Point);
}

static inline BOOL
DwmDesktopButtonContains(HWND Button, HWND Taskbar, POINT Point)
{
    RECT Area, Bounds;

    return IsWindowVisible(Button) && GetWindowRect(Button, &Area) && GetWindowRect(Taskbar, &Bounds) &&
           DwmDesktopButtonHit(&Area, &Bounds, Point, GetSystemMetrics(SM_CXEDGE), GetSystemMetrics(SM_CYEDGE));
}
