/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Toolbar icons
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include <shellframe.h>

#include "glyph.h"

BOOL
GlyphStartup(void)
{
    return ShellFrame::Startup();
}

void
GlyphShutdown(void)
{
    ShellFrame::Shutdown();
}

HICON
GlyphCreate(PCWSTR Name, int Size, COLORREF Color)
{
    return ShellFrame::CreateGlyphIcon(Name, Size, Color);
}
