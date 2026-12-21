/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fluent glyph icons for the connection dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <shellframe.h>
#include "dialog.h"

extern "C" BOOL RdpClientGlyphsStart(void)
{
    return ShellFrame::Startup();
}

extern "C" void RdpClientGlyphsStop(void)
{
    ShellFrame::Shutdown();
}

extern "C" HICON RdpClientGlyph(LPCWSTR name, int size)
{
    return ShellFrame::CreateGlyphIcon(name, size, GetSysColor(COLOR_WINDOWTEXT));
}

extern "C" HICON RdpClientGlyphColor(LPCWSTR name, int size, COLORREF color)
{
    return ShellFrame::CreateGlyphIcon(name, size, color);
}
