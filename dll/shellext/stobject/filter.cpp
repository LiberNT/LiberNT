/*
 * PROJECT:     LiberNT system tray
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Filter Keys notification icon handler
 * COPYRIGHT:   Copyright 2026 Prashanth Kamath <prashanth_kamath_2001@hotmail.com>
 */

#include "precomp.h"
#include <shellframe.h>

#define FILTER_GLYPH L"filter_20_regular"

static BOOL g_FkVisible;
static HICON g_FkIcon;
static BOOL g_FkFrameStarted;

#define TIP_SECONDS(ms) (UINT)((ms) / 1000), (UINT)(((ms) % 1000) / 100)

static void
FilterKeys_AppendLine(_Inout_ CStringW &Tip, const CStringW &Line)
{
    Tip += L"\n";
    Tip += Line;
}

static void
FilterKeys_AppendModes(_Inout_ CStringW &Tip, const FILTERKEYS &Fk)
{
    CStringW Line;

    if (Fk.iBounceMSec)
    {
        Line.Format(IDS_FILTER_BOUNCE_TIP, TIP_SECONDS(Fk.iBounceMSec));
        FilterKeys_AppendLine(Tip, Line);
        return;
    }
    if (Fk.iWaitMSec)
    {
        Line.Format(IDS_FILTER_SLOW_TIP, TIP_SECONDS(Fk.iWaitMSec));
        FilterKeys_AppendLine(Tip, Line);
    }
    if (Fk.iDelayMSec && Fk.iRepeatMSec)
    {
        Line.Format(IDS_FILTER_REPEAT_TIP, TIP_SECONDS(Fk.iDelayMSec), TIP_SECONDS(Fk.iRepeatMSec));
        FilterKeys_AppendLine(Tip, Line);
    }
}

static HICON
FilterKeys_CreateIcon(void)
{
    if (!g_FkFrameStarted)
        return NULL;
    return ShellFrame::CreateGlyphIcon(FILTER_GLYPH, ShellTrayIconRenderSize(),
                                       ShellTrayBackgroundIsLight() ? RGB(25, 25, 25) : RGB(255, 255, 255));
}

HRESULT STDMETHODCALLTYPE
FilterKeys_Init(_In_ CSysTray *pSysTray)
{
    TRACE("FilterKeys_Init!\n");

    g_FkFrameStarted = ShellFrame::Startup();
    if (!g_FkFrameStarted)
        ERR("ShellFrame::Startup failed, no Filter Keys icon\n");
    return FilterKeys_Update(pSysTray);
}

HRESULT STDMETHODCALLTYPE
FilterKeys_Shutdown(_In_ CSysTray *pSysTray)
{
    TRACE("FilterKeys_Shutdown!\n");

    if (g_FkVisible)
    {
        g_FkVisible = FALSE;
        pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_FILTER, g_FkIcon, NULL);
    }
    if (g_FkIcon)
    {
        DestroyIcon(g_FkIcon);
        g_FkIcon = NULL;
    }
    if (g_FkFrameStarted)
    {
        ShellFrame::Shutdown();
        g_FkFrameStarted = FALSE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE
FilterKeys_Update(_In_ CSysTray *pSysTray)
{
    FILTERKEYS Fk = { sizeof(Fk) };
    BOOL bShow;

    TRACE("FilterKeys_Update!\n");

    if (!SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof(Fk), &Fk, 0))
        Fk.dwFlags = 0;
    bShow = (Fk.dwFlags & (FKF_FILTERKEYSON | FKF_INDICATOR)) == (FKF_FILTERKEYSON | FKF_INDICATOR);

    if (!bShow)
    {
        if (!g_FkVisible)
            return S_OK;
        g_FkVisible = FALSE;
        return pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_FILTER, g_FkIcon, NULL);
    }

    HICON hNewIcon = FilterKeys_CreateIcon();
    if (!hNewIcon)
        return E_FAIL;

    CStringW Tip;
    Tip.LoadStringW(IDS_KEYS_FILTER);
    FilterKeys_AppendModes(Tip, Fk);

    HRESULT hr = pSysTray->NotifyIcon(g_FkVisible ? NIM_MODIFY : NIM_ADD, ID_ICON_FILTER, hNewIcon, Tip);
    if (g_FkIcon)
        DestroyIcon(g_FkIcon);
    g_FkIcon = hNewIcon;
    if (SUCCEEDED(hr))
        g_FkVisible = TRUE;
    return hr;
}

#define FILTER_SETTINGS_URI L"ms-settings:easeofaccess-keyboard"

static void
FilterKeys_TurnOff(void)
{
    FILTERKEYS Fk = { sizeof(Fk) };

    if (!SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof(Fk), &Fk, 0))
        return;
    Fk.dwFlags &= ~FKF_FILTERKEYSON;
    SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(Fk), &Fk, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

static void
FilterKeys_ShowContextMenu(_In_ CSysTray *pSysTray)
{
    WCHAR szSettings[128], szOff[128];
    HMENU hPopup;
    POINT pt;
    UINT id;

    if (!LoadStringW(g_hInstance, IDS_ACCESS_MENU_SETTINGS, szSettings, _countof(szSettings)) ||
        !LoadStringW(g_hInstance, IDS_FILTER_MENU_OFF, szOff, _countof(szOff)))
    {
        return;
    }
    hPopup = CreatePopupMenu();
    if (!hPopup)
        return;
    AppendMenuW(hPopup, MF_STRING, IDS_ACCESS_MENU_SETTINGS, szSettings);
    AppendMenuW(hPopup, MF_STRING, IDS_FILTER_MENU_OFF, szOff);
    SetMenuDefaultItem(hPopup, IDS_ACCESS_MENU_SETTINGS, FALSE);
    SetForegroundWindow(pSysTray->GetHWnd());
    GetCursorPos(&pt);
    id = TrackPopupMenuEx(hPopup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
                          pt.x, pt.y, pSysTray->GetHWnd(), NULL);
    DestroyMenu(hPopup);

    if (id == IDS_ACCESS_MENU_SETTINGS)
        ShellExecuteW(NULL, NULL, FILTER_SETTINGS_URI, NULL, NULL, SW_SHOWNORMAL);
    else if (id == IDS_FILTER_MENU_OFF)
        FilterKeys_TurnOff();
}

HRESULT STDMETHODCALLTYPE
FilterKeys_Message(_In_ CSysTray *pSysTray, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult)
{
    if (ShellTrayColorsChanged(uMsg, lParam))
    {
        if (g_FkVisible)
            FilterKeys_Update(pSysTray);
        return S_FALSE;
    }

    switch (uMsg)
    {
        case ID_ICON_FILTER:
            switch (lParam)
            {
                case WM_LBUTTONDBLCLK:
                case WM_RBUTTONDBLCLK:
                    ShellExecuteW(NULL, NULL, FILTER_SETTINGS_URI, NULL, NULL, SW_SHOWNORMAL);
                    return S_OK;

                case WM_RBUTTONUP:
                    FilterKeys_ShowContextMenu(pSysTray);
                    return S_OK;
            }
            break;
    }
    return S_FALSE;
}
