/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the compositor's glass keeps the light or dark tone of the window's material
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include "../../../../base/system/dwm/material.h"

#define GLASS_WALLPAPER 0x0c142du

static ULONG
GlassLuma(ULONG Color)
{
    return (((Color >> 16) & 0xFFu) * 77 + ((Color >> 8) & 0xFFu) * 151 + (Color & 0xFFu) * 28) >> 8;
}

START_TEST(glass_tint)
{
    ULONG Dark = DwmMaterialGlassPixel(GLASS_WALLPAPER, 0x1c2028u, 0x272b33u);
    ULONG Light = DwmMaterialGlassPixel(GLASS_WALLPAPER, 0xeeeeeeu, 0xf3f3f3u);
    ULONG Flyout = DwmMaterialGlassPixel(GLASS_WALLPAPER, 0xffffffu, 0xffffffu);

    ok(Dark == 0x10131eu, "the dark non-client glass over a dark wallpaper is 0x%06lx instead of 0x10131e\n", Dark);
    ok(Light == 0x9a9da7u, "the light non-client glass over a dark wallpaper is 0x%06lx instead of 0x9a9da7\n", Light);
    ok(GlassLuma(Light) >= 128, "the light non-client glass is dark, luma %lu, so its dark caption text is unreadable\n",
       GlassLuma(Light));
    ok(Flyout == 0xa1a4aeu, "the light flyout glass over a dark wallpaper is 0x%06lx instead of 0xa1a4ae\n", Flyout);
}
