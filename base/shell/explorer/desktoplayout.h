/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop style measurements and corner activation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#include <libernt/shellstyle.h>

static inline HFONT
ShellCreateClockFont(INT Height, BOOL Light)
{
    return CreateFontW(-Height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, Light ? DEFAULT_QUALITY : ANTIALIASED_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
}

static inline INT
ShellDesktopButtonWidth(SHELL_DESKTOP_STYLE Style)
{
    switch (Style)
    {
        case DesktopVista:
            return 0;
        case DesktopSeven:
            return 15;
        case DesktopMetro:
            return 7;
        default:
            return 12;
    }
}

static inline INT
ShellTaskButtonLimit(SHELL_DESKTOP_STYLE Style, BOOL Grouped, INT Dpi, INT DefaultWidth)
{
    if (Style == DesktopVista)
        return MulDiv(160, Dpi, 96);
    return Grouped ? MulDiv(62, Dpi, 96) : DefaultWidth;
}

static inline INT
ShellClockWidth(SHELL_DESKTOP_STYLE Style, INT Text, INT Pad, INT Bell)
{
    return Text + 2 * Pad + (Style == DesktopDefault ? Pad + Bell : 0);
}
