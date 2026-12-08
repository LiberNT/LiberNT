/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the theme engine that draws the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

const SHELL_THEME_ENGINE *
ShellThemeEngine(VOID)
{
    static SHELL_THEME_ENGINE Engine;
    static BOOL Loaded;

    if (!Loaded)
    {
        HMODULE Module = LoadLibraryW(L"lnttheme.dll");

        Loaded = TRUE;
        if (Module)
        {
            Engine.OpenActiveStyle = (PFN_LNT_OPEN_ACTIVE_STYLE)GetProcAddress(Module, "LntThemeOpenActiveStyle");
            Engine.CloseStyle = (PFN_LNT_CLOSE_STYLE)GetProcAddress(Module, "LntThemeCloseStyle");
            Engine.HasFrame = (PFN_LNT_HAS_FRAME)GetProcAddress(Module, "LntThemeHasFrame");
            Engine.DrawFrame = (PFN_LNT_DRAW_FRAME)GetProcAddress(Module, "LntThemeDrawFrame");
            Engine.StyleColors = (PFN_LNT_STYLE_COLORS)GetProcAddress(Module, "LntThemeGetStyleColors");
            Engine.SchemeColor = (PFN_LNT_SCHEME_COLOR)GetProcAddress(Module, "LntThemeGetSchemeColor");
        }
    }
    if (!Engine.OpenActiveStyle || !Engine.CloseStyle || !Engine.HasFrame || !Engine.DrawFrame ||
        !Engine.StyleColors || !Engine.SchemeColor)
        return NULL;
    return &Engine;
}

PCWSTR
ShellPlasmaEdgePrefix(HWND hwnd)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    HWND Tray = GetAncestor(hwnd, GA_ROOT);
    RECT Rect;

    if (!GetWindowRect(Tray, &Rect) || !GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTONEAREST), &Monitor))
        return L"south";
    if (Rect.right - Rect.left >= Rect.bottom - Rect.top)
        return (Rect.top + Rect.bottom) / 2 > (Monitor.rcMonitor.top + Monitor.rcMonitor.bottom) / 2 ? L"south" : L"north";
    return (Rect.left + Rect.right) / 2 > (Monitor.rcMonitor.left + Monitor.rcMonitor.right) / 2 ? L"east" : L"west";
}
