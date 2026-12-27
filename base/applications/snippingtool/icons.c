/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Multi-resolution Papirus .ico resource loader and renderer
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * CREDITS:
 *   Icons come from the Papirus Icon Theme (GPL-3.0):
 *   https://github.com/PapirusDevelopmentTeam/papirus-icon-theme
 *   Converted into multi-resolution .ico files (keeping native 16x16, 18x18,
 *   22x22, 24x24, 32x32, 48x48, 64x64 frames) with:
 *   D:\LiberNT\PapyrusIconTheme\scripts\convertico.py
 *
 *   All icons are embedded as public Win32 RT_GROUP_ICON / RT_ICON resources
 *   in snippingtool.exe (see resource.h and snippingtool.rc) so external tools
 *   such as ResourceExtractor can read and extract them directly.
 */

#include "app.h"

/* Small cache of loaded HICON handles so painting doesn't reload every frame. */
#define ICON_CACHE_MAX 64

typedef struct _IconCacheEntry
{
    UINT  resId;
    int   size;
    HICON hIcon;
} IconCacheEntry;

static IconCacheEntry s_cache[ICON_CACHE_MAX];
static int s_cacheCount = 0;

/* Map an IconId + dark-glyph flag to its public RT_GROUP_ICON resource ID. */
static UINT IconResourceId(IconId icon, BOOL useDarkModeGlyph)
{
    UINT base = useDarkModeGlyph ? IDI_DARK_BASE : IDI_LIGHT_BASE;

    switch (icon)
    {
    case IC_SCISSORS:      return base + 1;  /* IDI_*_SCISSORS      */
    case IC_MODE_RECT:     return base + 2;  /* IDI_*_MODE_RECT     */
    case IC_MODE_FREEFORM: return base + 3;  /* IDI_*_MODE_FREEFORM */
    case IC_MODE_WINDOW:   return base + 4;  /* IDI_*_MODE_WINDOW   */
    case IC_CLOCK:         return base + 5;  /* IDI_*_CLOCK         */
    case IC_PEN:           return base + 6;  /* IDI_*_PEN           */
    case IC_HIGHLIGHTER:   return base + 7;  /* IDI_*_HIGHLIGHTER   */
    case IC_ERASER:        return base + 8;  /* IDI_*_ERASER        */
    case IC_UNDO:          return base + 9;  /* IDI_*_UNDO          */
    case IC_TRASH:         return base + 10; /* IDI_*_TRASH         */
    case IC_OPTIONS:       return base + 11; /* IDI_*_OPTIONS       */
    case IC_COPY:          return base + 12; /* IDI_*_COPY          */
    case IC_SAVE:          return base + 13; /* IDI_*_SAVE          */
    case IC_CHEV_D:        return base + 14; /* IDI_*_CHEV_D        */
    case IC_CHECK:         return base + 15; /* IDI_*_CHECK         */
    case IC_CLOSE:         return base + 16; /* IDI_*_CLOSE         */
    case IC_BACK:          return base + 17; /* IDI_*_BACK          */
    case IC_NONE:
    case IC_COUNT:
    default:
        return 0;
    }
}

/*
 * Return TRUE when the requested foreground color is bright (e.g. light text
 * in Dark mode, or white text on the blue Light-mode "New" accent button).
 * Using luminance automatically picks the right Papirus icon pair even on
 * inverted accent buttons.
 */
static BOOL IsBrightColor(COLORREF c)
{
    int lum = (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000;
    return lum >= 128;
}

static HICON GetCachedIcon(UINT resId, int size)
{
    int i;
    HICON hIcon;

    if (resId == 0 || size <= 0 || !g_app.hInst)
        return NULL;

    for (i = 0; i < s_cacheCount; i++)
    {
        if (s_cache[i].resId == resId && s_cache[i].size == size)
            return s_cache[i].hIcon;
    }

    /* LoadImageW picks the closest native resolution frame from the .ico. */
    hIcon = (HICON)LoadImageW(g_app.hInst, MAKEINTRESOURCEW(resId),
                              IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
    if (!hIcon)
        return NULL;

    if (s_cacheCount < ICON_CACHE_MAX)
    {
        s_cache[s_cacheCount].resId = resId;
        s_cache[s_cacheCount].size = size;
        s_cache[s_cacheCount].hIcon = hIcon;
        s_cacheCount++;
    }
    return hIcon;
}

/* Release all cached HICON handles (called on theme change and shutdown). */
void Icons_Free(void)
{
    int i;
    for (i = 0; i < s_cacheCount; i++)
    {
        if (s_cache[i].hIcon)
        {
            DestroyIcon(s_cache[i].hIcon);
            s_cache[i].hIcon = NULL;
        }
    }
    s_cacheCount = 0;
}

/* Draw the best-matching Papirus Light or Dark .ico frame centered inside r. */
void DrawGlyph(HDC dc, const RECT *r, IconId icon, COLORREF c)
{
    int w, h, size, x, y;
    BOOL useDarkModeGlyph;
    UINT resId;
    HICON hIcon;

    if (!dc || !r || icon == IC_NONE || icon >= IC_COUNT)
        return;

    w = r->right - r->left;
    h = r->bottom - r->top;
    if (w <= 0 || h <= 0)
        return;

    size = (w < h) ? w : h;
    x = r->left + (w - size) / 2;
    y = r->top + (h - size) / 2;

    useDarkModeGlyph = IsBrightColor(c);
    resId = IconResourceId(icon, useDarkModeGlyph);
    hIcon = GetCachedIcon(resId, size);
    if (!hIcon)
        return;

    DrawIconEx(dc, x, y, hIcon, size, size, 0, NULL, DI_NORMAL);
}
