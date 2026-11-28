/*
 * PROJECT:     LiberNT system tray
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Sticky Keys notification icon handler
 * COPYRIGHT:   Copyright 2026 Prashanth Kamath <prashanth_kamath_2001@hotmail.com>
 */

#include "precomp.h"
#include <shellframe.h>

#define STICKY_GLYPH_IDLE    L"keyboard_20_regular"
#define STICKY_GLYPH_LATCHED L"keyboard_shift_20_regular"
#define STICKY_GLYPH_LOCKED  L"lock_closed_20_regular"

static BOOL g_SkVisible;
static HICON g_SkIcon;
static BOOL g_SkFrameStarted;

static const struct
{
    UINT NameId;
    DWORD Latched;
    DWORD Locked;
} g_SkModifiers[] =
{
    { IDS_STICKY_SHIFT, SKF_LSHIFTLATCHED | SKF_RSHIFTLATCHED, SKF_LSHIFTLOCKED | SKF_RSHIFTLOCKED },
    { IDS_STICKY_CTRL,  SKF_LCTLLATCHED | SKF_RCTLLATCHED,     SKF_LCTLLOCKED | SKF_RCTLLOCKED },
    { IDS_STICKY_ALT,   SKF_LALTLATCHED | SKF_RALTLATCHED,     SKF_LALTLOCKED | SKF_RALTLOCKED },
    { IDS_STICKY_WIN,   SKF_LWINLATCHED | SKF_RWINLATCHED,     SKF_LWINLOCKED | SKF_RWINLOCKED },
};

static void
StickyKeys_AppendGroup(_Inout_ CStringW &Tip, DWORD Flags, BOOL bLocked, UINT LabelId)
{
    CStringW Names, Name;

    for (UINT i = 0; i < _countof(g_SkModifiers); i++)
    {
        if (!(Flags & (bLocked ? g_SkModifiers[i].Locked : g_SkModifiers[i].Latched)))
            continue;
        Name.LoadStringW(g_SkModifiers[i].NameId);
        if (!Names.IsEmpty())
            Names += L", ";
        Names += Name;
    }
    if (Names.IsEmpty())
        return;

    CStringW Label;
    Label.LoadStringW(LabelId);
    Tip += L"\n";
    Tip += Label;
    Tip += Names;
}

static LPCWSTR
StickyKeys_Glyph(DWORD dwFlags)
{
    DWORD Latched = 0, Locked = 0;

    for (UINT i = 0; i < _countof(g_SkModifiers); i++)
    {
        Latched |= dwFlags & g_SkModifiers[i].Latched;
        Locked |= dwFlags & g_SkModifiers[i].Locked;
    }
    if (Locked)
        return STICKY_GLYPH_LOCKED;
    if (Latched)
        return STICKY_GLYPH_LATCHED;
    return STICKY_GLYPH_IDLE;
}

static HICON
StickyKeys_CreateIcon(DWORD dwFlags)
{
    if (!g_SkFrameStarted)
        return NULL;
    return ShellFrame::CreateGlyphIcon(StickyKeys_Glyph(dwFlags), ShellTrayIconRenderSize(),
                                       ShellTrayBackgroundIsLight() ? RGB(25, 25, 25) : RGB(255, 255, 255));
}

HRESULT STDMETHODCALLTYPE
StickyKeys_Init(_In_ CSysTray *pSysTray)
{
    TRACE("StickyKeys_Init!\n");

    g_SkFrameStarted = ShellFrame::Startup();
    if (!g_SkFrameStarted)
        ERR("ShellFrame::Startup failed, no Sticky Keys icon\n");
    return StickyKeys_Update(pSysTray);
}

HRESULT STDMETHODCALLTYPE
StickyKeys_Shutdown(_In_ CSysTray *pSysTray)
{
    TRACE("StickyKeys_Shutdown!\n");

    if (g_SkVisible)
    {
        g_SkVisible = FALSE;
        pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_STICKY, g_SkIcon, NULL);
    }
    if (g_SkIcon)
    {
        DestroyIcon(g_SkIcon);
        g_SkIcon = NULL;
    }
    if (g_SkFrameStarted)
    {
        ShellFrame::Shutdown();
        g_SkFrameStarted = FALSE;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE
StickyKeys_Update(_In_ CSysTray *pSysTray)
{
    STICKYKEYS Sk = { sizeof(Sk) };
    BOOL bShow;

    TRACE("StickyKeys_Update!\n");

    if (!SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof(Sk), &Sk, 0))
        Sk.dwFlags = 0;
    bShow = (Sk.dwFlags & (SKF_STICKYKEYSON | SKF_INDICATOR)) == (SKF_STICKYKEYSON | SKF_INDICATOR);

    if (!bShow)
    {
        if (!g_SkVisible)
            return S_OK;
        g_SkVisible = FALSE;
        return pSysTray->NotifyIcon(NIM_DELETE, ID_ICON_STICKY, g_SkIcon, NULL);
    }

    HICON hNewIcon = StickyKeys_CreateIcon(Sk.dwFlags);
    if (!hNewIcon)
        return E_FAIL;

    CStringW Tip;
    Tip.LoadStringW(IDS_KEYS_STICKY);
    StickyKeys_AppendGroup(Tip, Sk.dwFlags, FALSE, IDS_STICKY_LATCHED);
    StickyKeys_AppendGroup(Tip, Sk.dwFlags, TRUE, IDS_STICKY_LOCKED);

    HRESULT hr = pSysTray->NotifyIcon(g_SkVisible ? NIM_MODIFY : NIM_ADD, ID_ICON_STICKY, hNewIcon, Tip);
    if (g_SkIcon)
        DestroyIcon(g_SkIcon);
    g_SkIcon = hNewIcon;
    if (SUCCEEDED(hr))
        g_SkVisible = TRUE;
    return hr;
}

#define STICKY_SETTINGS_URI L"ms-settings:easeofaccess-keyboard"

static void
StickyKeys_TurnOff(void)
{
    STICKYKEYS Sk = { sizeof(Sk) };

    if (!SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof(Sk), &Sk, 0))
        return;
    Sk.dwFlags &= ~SKF_STICKYKEYSON;
    SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(Sk), &Sk, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

static void
StickyKeys_ShowContextMenu(_In_ CSysTray *pSysTray)
{
    WCHAR szSettings[128], szOff[128];
    HMENU hPopup;
    POINT pt;
    UINT id;

    if (!LoadStringW(g_hInstance, IDS_ACCESS_MENU_SETTINGS, szSettings, _countof(szSettings)) ||
        !LoadStringW(g_hInstance, IDS_STICKY_MENU_OFF, szOff, _countof(szOff)))
    {
        return;
    }
    hPopup = CreatePopupMenu();
    if (!hPopup)
        return;
    AppendMenuW(hPopup, MF_STRING, IDS_ACCESS_MENU_SETTINGS, szSettings);
    AppendMenuW(hPopup, MF_STRING, IDS_STICKY_MENU_OFF, szOff);
    SetMenuDefaultItem(hPopup, IDS_ACCESS_MENU_SETTINGS, FALSE);
    SetForegroundWindow(pSysTray->GetHWnd());
    GetCursorPos(&pt);
    id = TrackPopupMenuEx(hPopup, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTALIGN | TPM_BOTTOMALIGN,
                          pt.x, pt.y, pSysTray->GetHWnd(), NULL);
    DestroyMenu(hPopup);

    if (id == IDS_ACCESS_MENU_SETTINGS)
        ShellExecuteW(NULL, NULL, STICKY_SETTINGS_URI, NULL, NULL, SW_SHOWNORMAL);
    else if (id == IDS_STICKY_MENU_OFF)
        StickyKeys_TurnOff();
}

HRESULT STDMETHODCALLTYPE
StickyKeys_Message(_In_ CSysTray *pSysTray, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT &lResult)
{
    if (ShellTrayColorsChanged(uMsg, lParam))
    {
        if (g_SkVisible)
            StickyKeys_Update(pSysTray);
        return S_FALSE;
    }

    switch (uMsg)
    {
        case ID_ICON_STICKY:
            switch (lParam)
            {
                case WM_LBUTTONDBLCLK:
                case WM_RBUTTONDBLCLK:
                    ShellExecuteW(NULL, NULL, STICKY_SETTINGS_URI, NULL, NULL, SW_SHOWNORMAL);
                    return S_OK;

                case WM_RBUTTONUP:
                    StickyKeys_ShowContextMenu(pSysTray);
                    return S_OK;
            }
            break;
    }
    return S_FALSE;
}
