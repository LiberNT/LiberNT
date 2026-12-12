/*
 * PROJECT:     LiberNT visual styles
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop style selection and non-client rendering policy
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#include <uxtheme.h>

#define THEME_WALLPAPER_RESOURCE 5008
#define UXTHEME_PROP_NC_ATTRIBUTES L"LiberNT.UxTheme.NonClientAttributes"

static inline DWORD
UXTHEME_NonClientAttributes(HWND Window)
{
    return (DWORD)(ULONG_PTR)GetPropW(Window, UXTHEME_PROP_NC_ATTRIBUTES) & WTNCA_VALIDBITS;
}

static inline BOOL
ThemeWallpaperName(LPCWSTR Name)
{
    LPCWSTR p;

    for (p = Name; (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                   (*p >= '0' && *p <= '9') || *p == '-' || *p == '_'; ++p)
        ;
    return p != Name && !lstrcmpiW(p, L".png");
}

static inline BOOL
ThemeSelectWallpaper(LPWSTR Path, LPCWSTR Root, LPCWSTR Current, LPCWSTR Previous, LPCWSTR Next)
{
    static const WCHAR Folder[] = L"\\Web\\Wallpaper\\";
    UINT Prefix = lstrlenW(Root) + ARRAYSIZE(Folder) - 1;

    if (!Root[0] || !Current[0] || !ThemeWallpaperName(Previous) || !ThemeWallpaperName(Next) ||
        !lstrcmpiW(Previous, Next) || Prefix + max(lstrlenW(Previous), lstrlenW(Next)) >= MAX_PATH)
        return FALSE;
    lstrcpyW(Path, Root);
    lstrcatW(Path, Folder);
    lstrcatW(Path, Previous);
    if (lstrcmpiW(Path, Current))
        return FALSE;
    lstrcpyW(Path + Prefix, Next);
    return TRUE;
}

static inline BOOL
ThemeRetainCaptionArtwork(UINT Dpi, HRESULT Artwork)
{
    return Dpi <= 96 || SUCCEEDED(Artwork);
}

static inline BOOL
ThemeHasOpaqueMaterial(INT CornerWidth, INT Opacity, BOOL Basic)
{
    return CornerWidth >= 0 && (Basic || Opacity == 255);
}

static inline BOOL
ThemeCaptionJoin(const RECT *Caption, RECT *Join, int Inset, UINT Dpi, ULONG_PTR ExtendTop, BOOL Alpha)
{
    if (ExtendTop <= 1 || Alpha || Inset < 0)
        return FALSE;
    Join->left = Caption->left + Inset;
    Join->right = Caption->right - Inset;
    Join->top = max(Caption->top, Caption->bottom - MulDiv(2, Dpi, 96));
    Join->bottom = Caption->bottom;
    return !IsRectEmpty(Join);
}
