/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mouse keys notification icon handler
 * COPYRIGHT:   Copyright 2022 Mark Jansen <mark.jansen@reactos.org>
 */

#include "precomp.h"
#include <shellframe.h>

#define MOUSE_GLYPH       L"cursor_20_regular"
#define MOUSE_GLYPH_DOWN  L"cursor_click_20_regular"

static BOOL g_MkVisible;
static HICON g_MkIcon;
static BOOL g_MkFrameStarted;

static void
MouseKeys_AppendLine(_Inout_ CStringW &Tip, UINT Id)
{
    CStringW Line;

    if (!Line.LoadStringW(Id))
        return;
    Tip += L"\n";
    Tip += Line;
}

static void
MouseKeys_AppendState(_Inout_ CStringW &Tip, DWORD dwFlags)
{
    if (!(dwFlags & MKF_MOUSEMODE))
    {
        MouseKeys_AppendLine(Tip, IDS_MOUSE_TIP_DIGITS);
        return;
    }
    switch (dwFlags & (MKF_LEFTBUTTONSEL | MKF_RIGHTBUTTONSEL))
    {
        case MKF_LEFTBUTTONSEL:
            MouseKeys_AppendLine(Tip, IDS_MOUSE_TIP_LEFT_SEL);
            break;
        case MKF_RIGHTBUTTONSEL:
            MouseKeys_AppendLine(Tip, IDS_MOUSE_TIP_RIGHT_SEL);
            break;
        case MKF_LEFTBUTTONSEL | MKF_RIGHTBUTTONSEL:
            MouseKeys_AppendLine(Tip, IDS_MOUSE_TIP_BOTH_SEL);
            break;
    }
    if (dwFlags & MKF_LEFTBUTTONDOWN)
        MouseKeys_AppendLine(Tip, IDS_MOUSE_TIP_LEFT_DOWN);
    if (dwFlags & MKF_RIGHTBUTTONDOWN)
        MouseKeys_AppendLine(Tip, IDS_MOUSE_TIP_RIGHT_DOWN);
}

static HICON
MouseKeys_CreateIcon(DWORD dwFlags)
{
    BOOL bDown = (dwFlags & MKF_MOUSEMODE) && (dwFlags & (MKF_LEFTBUTTONDOWN | MKF_RIGHTBUTTONDOWN));

    if (!g_MkFrameStarted)
        return NULL;
    return ShellFrame::CreateGlyphIcon(bDown ? MOUSE_GLYPH_DOWN : MOUSE_GLYPH, ShellTrayIconRenderSize(),
                                       ShellTrayBackgroundIsLight() ? RGB(25, 25, 25) : RGB(255, 255, 255));
}

HRESULT STDMETHODCALLTYPE
MouseKeys_Init(_In_ CSysTray *pSysTray)
{
    TRACE("MouseKeys_Init!\n");

    g_MkFrameStarted = ShellFrame::Startup();
    if (!g_MkFrameStarted)
        ERR("ShellFrame::Startup failed, no Mouse Keys icon\n");
    return MouseKeys_Update(pSysTray);
}

HRESULT STDMETHODCALLTYPE
MouseKeys_Shutdown(_In_ CSysTray *pSysTray)
{
    TRACE("MouseKeys_Shutdown!\n");

    if (g_MkVisible)
    {
        g_MkVisible = FALSE;
        pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_MOUSE, g_MkIcon, NULL);
    }
    if (g_MkIcon)
    {
        DestroyIcon(g_MkIcon);
        g_MkIcon = NULL;
    }
    if (g_MkFrameStarted)
    {
        ShellFrame::Shutdown();
        g_MkFrameStarted = FALSE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE
MouseKeys_Update(_In_ CSysTray *pSysTray)
{
    MOUSEKEYS Mk = { sizeof(Mk) };
    BOOL bShow;

    TRACE("MouseKeys_Update!\n");

    if (!SystemParametersInfoW(SPI_GETMOUSEKEYS, sizeof(Mk), &Mk, 0))
        Mk.dwFlags = 0;
    bShow = (Mk.dwFlags & (MKF_INDICATOR | MKF_MOUSEKEYSON)) == (MKF_INDICATOR | MKF_MOUSEKEYSON);

    if (!bShow)
    {
        if (!g_MkVisible)
            return S_OK;
        g_MkVisible = FALSE;
        return pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_MOUSE, g_MkIcon, NULL);
    }

    HICON hNewIcon = MouseKeys_CreateIcon(Mk.dwFlags);
    if (!hNewIcon)
        return E_FAIL;

    CStringW Tip;
    Tip.LoadStringW(IDS_KEYS_MOUSE);
    MouseKeys_AppendState(Tip, Mk.dwFlags);

    HRESULT hr = pSysTray->NotifyIcon(g_MkVisible ? NIM_MODIFY : NIM_ADD, ID_ICON_MOUSE, hNewIcon, Tip);
    if (g_MkIcon)
        DestroyIcon(g_MkIcon);
    g_MkIcon = hNewIcon;
    if (SUCCEEDED(hr))
        g_MkVisible = TRUE;
    return hr;
}

#define MOUSE_SETTINGS_URI L"ms-settings:easeofaccess-mouse"

static void
MouseKeys_TurnOff(void)
{
    MOUSEKEYS Mk = { sizeof(Mk) };

    if (!SystemParametersInfoW(SPI_GETMOUSEKEYS, sizeof(Mk), &Mk, 0))
        return;
    Mk.dwFlags &= ~MKF_MOUSEKEYSON;
    SystemParametersInfoW(SPI_SETMOUSEKEYS, sizeof(Mk), &Mk, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

static void
MouseKeys_ShowContextMenu(_In_ CSysTray *pSysTray)
{
    WCHAR szSettings[128], szOff[128];
    HMENU hPopup;
    POINT pt;
    UINT id;

    if (!LoadStringW(g_hInstance, IDS_ACCESS_MENU_SETTINGS, szSettings, _countof(szSettings)) ||
        !LoadStringW(g_hInstance, IDS_MOUSE_MENU_OFF, szOff, _countof(szOff)))
    {
        return;
    }
    hPopup = CreatePopupMenu();
    if (!hPopup)
        return;
    AppendMenuW(hPopup, MF_STRING, IDS_ACCESS_MENU_SETTINGS, szSettings);
    AppendMenuW(hPopup, MF_STRING, IDS_MOUSE_MENU_OFF, szOff);
    SetMenuDefaultItem(hPopup, IDS_ACCESS_MENU_SETTINGS, FALSE);
    SetForegroundWindow(pSysTray->GetHWnd());
    GetCursorPos(&pt);
    id = TrackPopupMenuEx(hPopup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
                          pt.x, pt.y, pSysTray->GetHWnd(), NULL);
    DestroyMenu(hPopup);

    if (id == IDS_ACCESS_MENU_SETTINGS)
        ShellExecuteW(NULL, NULL, MOUSE_SETTINGS_URI, NULL, NULL, SW_SHOWNORMAL);
    else if (id == IDS_MOUSE_MENU_OFF)
        MouseKeys_TurnOff();
}

HRESULT STDMETHODCALLTYPE MouseKeys_Message(_In_ CSysTray * pSysTray, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult)
{
    if (ShellTrayColorsChanged(uMsg, lParam))
    {
        if (g_MkVisible)
            MouseKeys_Update(pSysTray);
        return S_FALSE;
    }

    switch (uMsg)
    {
        case ID_ICON_MOUSE:
            switch (lParam)
            {
                case WM_LBUTTONDBLCLK:
                case WM_RBUTTONDBLCLK:
                    ShellExecuteW(NULL, NULL, MOUSE_SETTINGS_URI, NULL, NULL, SW_SHOWNORMAL);
                    return S_OK;

                case WM_RBUTTONUP:
                    MouseKeys_ShowContextMenu(pSysTray);
                    return S_OK;
            }
            break;
    }
    return S_FALSE;
}
