/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared desktop style selection for Explorer windows and the taskbar
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

typedef enum _SHELL_DESKTOP_STYLE
{
    DesktopDefault,
    DesktopVista,
    DesktopSeven,
    DesktopMetro
} SHELL_DESKTOP_STYLE;

static inline COLORREF
ShellFrameTint(COLORREF Basic, COLORREF Window, COLORREF Ink, BYTE Opacity, BOOL HighContrast)
{
    COLORREF Base = Basic == CLR_INVALID || HighContrast ? Window : Basic;

    return RGB((GetRValue(Ink) * Opacity + GetRValue(Base) * (255 - Opacity)) / 255,
               (GetGValue(Ink) * Opacity + GetGValue(Base) * (255 - Opacity)) / 255,
               (GetBValue(Ink) * Opacity + GetBValue(Base) * (255 - Opacity)) / 255);
}

#ifdef __cplusplus
#include <uxtheme.h>
#include <vssym32.h>

static inline SHELL_DESKTOP_STYLE
ShellDesktopStyle(COLORREF *background = NULL, COLORREF *panel = NULL)
{
    POINT size;
    HTHEME theme = OpenThemeData(NULL, L"Metro::StartPanel");
    if (theme)
    {
        BOOL tiles = SUCCEEDED(GetThemePosition(theme, SPP_PROGLIST, 0, TMT_MINSIZE, &size)) &&
                     size.x > 0 && size.y > 0;
        if (tiles && background)
            GetThemeColor(theme, SPP_PROGLIST, 0, TMT_FILLCOLOR, background);
        if (tiles && panel)
            GetThemeColor(theme, SPP_PLACESLIST, 0, TMT_FILLCOLOR, panel);
        CloseThemeData(theme);
        if (tiles)
            return DesktopMetro;
    }

    SHELL_DESKTOP_STYLE style = DesktopDefault;
    theme = OpenThemeData(NULL, L"StartMenu::StartPanel");
    if (theme)
    {
        BOOL composited;
        if (SUCCEEDED(GetThemeBool(theme, SPP_PLACESLIST, 0, TMT_COMPOSITED, &composited)) && composited)
            style = SUCCEEDED(GetThemePosition(theme, SPP_LOGOFFBUTTONS, 0, TMT_MINSIZE, &size)) &&
                    size.x > 0 ? DesktopSeven : DesktopVista;
        CloseThemeData(theme);
    }
    return style;
}
#endif
