/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the theme engine that draws the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <libernt/dwmframe.h>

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

HLNTSTYLE
ShellOpenPlasmaDialogStyle(VOID)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    HLNTSTYLE Style = NULL;

    if (!Engine || !IsAppThemed() || Engine->OpenActiveStyle(0, &Style) != S_OK || !Style)
        return NULL;
    if (Engine->HasFrame(Style, L"dialogs/background", NULL) != S_OK)
    {
        Engine->CloseStyle(Style);
        return NULL;
    }
    return Style;
}

BOOL
ShellPlasmaDialogColors(HLNTSTYLE Style, COLORREF *Background, COLORREF *Text)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();

    return Engine && Style &&
           SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(Style), LntColorSetWindow, LntColorStateActive,
                                         LntBackgroundNormal, Background)) &&
           SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(Style), LntColorSetWindow, LntColorStateActive,
                                         LntForegroundNormal, Text));
}

VOID
ShellDrawPlasmaDialog(HLNTSTYLE Style, HDC hdc, const RECT *prc)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();

    if (Engine && Style)
        Engine->DrawFrame(Style, hdc, prc, L"dialogs/background", NULL, LNT_FRAME_BORDER_ALL,
                          GetDeviceCaps(hdc, LOGPIXELSY), LntColorSetWindow, LntSvgStatusNormal);
}

VOID
ShellClosePlasmaStyle(HLNTSTYLE *Style)
{
    if (*Style && ShellThemeEngine())
        ShellThemeEngine()->CloseStyle(*Style);
    *Style = NULL;
}

VOID
ShellClearBackdrop(HWND hwnd)
{
    RemovePropW(hwnd, DWM_PROP_CONTENT_BACKDROP);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_REGION);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_COLORIZATION);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_COLOR);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_OPACITY);
    RemovePropW(hwnd, DWM_PROP_SYSTEM_BACKDROP_TYPE);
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
