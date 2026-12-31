/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Toolbar icons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

BOOL GlyphStartup(void);
void GlyphShutdown(void);
HICON GlyphCreate(PCWSTR Name, int Size, COLORREF Color);

#ifdef __cplusplus
}
#endif
