/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared notification area icon metric
 */

#pragma once

#include <wingdi.h>
#include <uxtheme.h>
#include <libernt/colorscheme.h>
#include <libernt/lnttheme.h>
#include <libernt/themeicons.h>

#define SHELL_TRAY_ICON_BASE 22
#define SHELL_TRAY_ICON_LIGHT 1000
#define SHELL_TRAY_ICON_CLASSIC 2000

#define SHELL_TMT_COMPOSITED 2204
#define SHELL_TMT_FILLCOLOR  3802

static inline INT
ShellTrayIconSize(VOID)
{
    INT nDpi = 0;
    HDC hdc = GetDC(NULL);

    if (hdc)
    {
        nDpi = GetDeviceCaps(hdc, LOGPIXELSY);
        ReleaseDC(NULL, hdc);
    }

    if (nDpi <= 0)
        nDpi = 96;

    return MulDiv(SHELL_TRAY_ICON_BASE, nDpi, 96);
}

/* A theme with the flat look (an inset sidebar) has 20 px icons instead of 18 */
static inline BOOL
ShellTrayIconsAreLarge(VOID)
{
    typedef LONG(WINAPI *PFN_SIDEBAR_INSET)(VOID);
    static PFN_SIDEBAR_INSET pSidebarInset;
    static BOOL bLoaded;

    if (!bLoaded)
    {
        HMODULE hEngine = LoadLibraryW(L"lnttheme.dll");

        if (hEngine)
            pSidebarInset = (PFN_SIDEBAR_INSET)GetProcAddress(hEngine, "LntThemeGetSidebarInset");
        bLoaded = TRUE;
    }
    return pSidebarInset && pSidebarInset() > 0;
}

static inline INT
ShellTrayIconRenderSize(VOID)
{
    if (ShellTrayIconsAreLarge())
        return MulDiv(ShellTrayIconSize(), 10, 11);
    return MulDiv(ShellTrayIconSize(), 4, 5);
}

static inline HTHEME
ShellOpenTaskbarMaterial(VOID)
{
    HTHEME hTheme;
    BOOL bComposited;

    if (DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_LIGHT)
    {
        hTheme = OpenThemeData(NULL, DWM_SHELL_MATERIAL(DWM_COLOR_SCHEME_LIGHT));
        bComposited = FALSE;
        if (hTheme && SUCCEEDED(GetThemeBool(hTheme, 0, 0, SHELL_TMT_COMPOSITED, &bComposited)) && bComposited)
            return hTheme;
        if (hTheme)
            CloseThemeData(hTheme);
    }
    return OpenThemeData(NULL, DWM_SHELL_MATERIAL(DWM_COLOR_SCHEME_DARK));
}

static inline BOOL
ShellColorIsLight(COLORREF cr)
{
    return (GetRValue(cr) * 299 + GetGValue(cr) * 587 + GetBValue(cr) * 114) / 1000 >= 128;
}

static inline BOOL
ShellPlasmaPanelColor(COLORREF *pcr)
{
    typedef HRESULT(WINAPI *PFN_ACTIVE_STYLE_COLOR)(LNT_COLOR_SET, LNT_COLOR_ROLE, COLORREF *);
    typedef HRESULT(WINAPI *PFN_PANEL_LAYOUT)(PLNT_PANEL_LAYOUT);
    typedef HRESULT(WINAPI *PFN_LAYOUT_STYLE)(DWORD, HLNTSTYLE *);
    typedef HLNTCOLORS(WINAPI *PFN_STYLE_COLORS)(HLNTSTYLE);
    typedef HRESULT(WINAPI *PFN_SCHEME_COLOR)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
    typedef VOID(WINAPI *PFN_CLOSE_STYLE)(HLNTSTYLE);
    static PFN_ACTIVE_STYLE_COLOR pActiveStyleColor;
    static PFN_PANEL_LAYOUT pPanelLayout;
    static PFN_LAYOUT_STYLE pLayoutStyle;
    static PFN_STYLE_COLORS pStyleColors;
    static PFN_SCHEME_COLOR pSchemeColor;
    static PFN_CLOSE_STYLE pCloseStyle;
    static BOOL bLoaded;
    LNT_PANEL_LAYOUT Layout;
    HLNTSTYLE Style = NULL;
    BOOL bFound;

    if (!bLoaded)
    {
        HMODULE hEngine = LoadLibraryW(L"lnttheme.dll");

        bLoaded = TRUE;
        if (hEngine)
        {
            pActiveStyleColor = (PFN_ACTIVE_STYLE_COLOR)GetProcAddress(hEngine, "LntThemeGetActiveStyleColor");
            pPanelLayout = (PFN_PANEL_LAYOUT)GetProcAddress(hEngine, "LntThemeGetActivePanelLayout");
            pLayoutStyle = (PFN_LAYOUT_STYLE)GetProcAddress(hEngine, "LntThemeOpenLayoutStyle");
            pStyleColors = (PFN_STYLE_COLORS)GetProcAddress(hEngine, "LntThemeGetStyleColors");
            pSchemeColor = (PFN_SCHEME_COLOR)GetProcAddress(hEngine, "LntThemeGetSchemeColor");
            pCloseStyle = (PFN_CLOSE_STYLE)GetProcAddress(hEngine, "LntThemeCloseStyle");
        }
    }
    if (pActiveStyleColor && pActiveStyleColor(LntColorSetWindow, LntBackgroundNormal, pcr) == S_OK)
        return TRUE;
    if (!pPanelLayout || !pLayoutStyle || !pStyleColors || !pSchemeColor || !pCloseStyle ||
        pPanelLayout(&Layout) != S_OK || !LntPanelIsDock(&Layout) || pLayoutStyle(0, &Style) != S_OK || !Style)
        return FALSE;
    bFound = pSchemeColor(pStyleColors(Style), LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, pcr) == S_OK;
    pCloseStyle(Style);
    return bFound;
}

static inline BOOL
ShellTrayPanelSplit(VOID)
{
    typedef HRESULT(WINAPI *PFN_PANEL_LAYOUT)(PLNT_PANEL_LAYOUT);
    typedef HRESULT(WINAPI *PFN_WIDGET_PANEL)(PCWSTR, PLNT_PANEL_LAYOUT, PUINT);
    static PFN_PANEL_LAYOUT pPanelLayout;
    static PFN_WIDGET_PANEL pWidgetPanel;
    static BOOL bLoaded;
    LNT_PANEL_LAYOUT Dock, Tray;
    UINT Index;

    if (!bLoaded)
    {
        HMODULE hEngine = LoadLibraryW(L"lnttheme.dll");

        bLoaded = TRUE;
        if (hEngine)
        {
            pPanelLayout = (PFN_PANEL_LAYOUT)GetProcAddress(hEngine, "LntThemeGetActivePanelLayout");
            pWidgetPanel = (PFN_WIDGET_PANEL)GetProcAddress(hEngine, "LntThemeGetActiveWidgetPanel");
        }
    }
    return pPanelLayout && pWidgetPanel && pPanelLayout(&Dock) == S_OK && LntPanelIsDock(&Dock) &&
           pWidgetPanel(L"org.kde.plasma.systemtray", &Tray, &Index) == S_OK && Index != 0 &&
           Tray.Location == LntPanelBottom && Tray.Alignment != LntPanelAlignCenter;
}

static inline BOOL
ShellTrayBackgroundIsLight(VOID)
{
    HTHEME hTheme;
    BOOL bComposited = FALSE;
    COLORREF cr = 0;

    if (ShellPlasmaPanelColor(&cr))
        return !ShellTrayPanelSplit() && ShellColorIsLight(cr);
    if (!IsThemeActive())
        return ShellColorIsLight(GetSysColor(COLOR_3DFACE));
    hTheme = ShellOpenTaskbarMaterial();
    if (!hTheme)
        return FALSE;
    if (FAILED(GetThemeBool(hTheme, 0, 0, SHELL_TMT_COMPOSITED, &bComposited)) || !bComposited ||
        FAILED(GetThemeColor(hTheme, 0, 0, SHELL_TMT_FILLCOLOR, &cr)))
    {
        cr = 0;
    }
    CloseThemeData(hTheme);
    return ShellColorIsLight(cr);
}

static inline UINT
ShellTrayIconId(HINSTANCE hInstance, UINT nId)
{
    if (!IsThemeActive() &&
        FindResourceW(hInstance, MAKEINTRESOURCEW(nId + SHELL_TRAY_ICON_CLASSIC), (LPCWSTR)RT_GROUP_ICON))
        return nId + SHELL_TRAY_ICON_CLASSIC;
    if (ShellTrayBackgroundIsLight() &&
        FindResourceW(hInstance, MAKEINTRESOURCEW(nId + SHELL_TRAY_ICON_LIGHT), (LPCWSTR)RT_GROUP_ICON))
        return nId + SHELL_TRAY_ICON_LIGHT;
    return nId;
}

/* The theme's drawing of a notification area icon, or the resource */
static inline HICON
ShellLoadTrayIcon(HINSTANCE hInstance, UINT nId, LPCWSTR pszThemeName)
{
    INT nSize = ShellTrayIconRenderSize();
    HICON hIcon = pszThemeName ? ShellLoadThemeIcon(pszThemeName, nSize) : NULL;

    if (hIcon)
        return hIcon;
    return (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(ShellTrayIconId(hInstance, nId)), IMAGE_ICON, nSize, nSize, 0);
}

static inline BOOL
ShellTrayColorsChanged(UINT uMsg, LPARAM lParam)
{
    return uMsg == WM_THEMECHANGED || uMsg == WM_SYSCOLORCHANGE ||
           (uMsg == WM_SETTINGCHANGE && lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet"));
}
