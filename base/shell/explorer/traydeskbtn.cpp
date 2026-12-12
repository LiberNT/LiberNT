/*
 * PROJECT:     ReactOS Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Show Desktop tray button implementation
 * COPYRIGHT:   Copyright 2006-2007 Thomas Weidenmueller <w3seek@reactos.org>
 *              Copyright 2018-2022 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 *              Copyright 2023 Ethan Rodensky <splitwirez@gmail.com>
 */

#include "precomp.h"
#include <commoncontrols.h>
#include <uxtheme.h>
#include <libernt/desktoppeek.h>
#include "../../system/dwm/settings.h"

#define IDI_SHELL32_DESKTOP 35
#define IDI_IMAGERES_DESKTOP 110

#define SHOW_DESKTOP_TIMER_ID 999
#define SHOW_DESKTOP_TIMER_INTERVAL 200

CTrayShowDesktopButton::CTrayShowDesktopButton() :
    m_nClickedTime(0),
    m_inset({ShellScaleForDpi(2), ShellScaleForDpi(2)}),
    m_icon(NULL),
    m_highContrastMode(FALSE),
    m_drawWithDedicatedBackground(FALSE),
    m_bHovering(FALSE),
    m_hWndTaskbar(NULL),
    m_bPressed(FALSE),
    m_bHorizontal(FALSE),
    m_bModern(FALSE)
{
}

INT CTrayShowDesktopButton::WidthOrHeight() const
{
    if (m_bModern)
        return ShellScaleForDpi(ShellDesktopButtonWidth(m_Style));

    if (IsThemeActive() && !m_highContrastMode)
    {
        if (m_drawWithDedicatedBackground)
        {
            if (GetSystemMetrics(SM_TABLETPC))
            {
                return ShellScaleForDpi(24);
            }
            else
                return ShellScaleForDpi(15);
        }
        else
        {
            INT CurMargin = m_bHorizontal
                ? (m_ContentMargins.cxLeftWidth + m_ContentMargins.cxRightWidth)
                : (m_ContentMargins.cyTopHeight + m_ContentMargins.cyBottomHeight);
            return max(ShellScaleForDpi(16) + CurMargin, ShellScaleForDpi(18)) + ShellScaleForDpi(6);
        }
    }
    else
    {
        return max(2 * GetSystemMetrics(SM_CXBORDER) + GetSystemMetrics(SM_CXSMICON),
                   2 * GetSystemMetrics(SM_CYBORDER) + GetSystemMetrics(SM_CYSMICON));
    }
}

HRESULT CTrayShowDesktopButton::DoCreate(HWND hwndParent)
{
    const DWORD style = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_DEFPUSHBUTTON;
    Create(hwndParent, NULL, NULL, style);

    if (!m_hWnd)
        return E_FAIL;

    // Get desktop icon
    bool bIconRetrievalFailed = ExtractIconExW(L"imageres.dll", -IDI_IMAGERES_DESKTOP, NULL, &m_icon, 1) == UINT_MAX;
    if (bIconRetrievalFailed || !m_icon)
        ExtractIconExW(L"shell32.dll", -IDI_SHELL32_DESKTOP, NULL, &m_icon, 1);

    // Get appropriate size at which to display desktop icon
    m_szIcon.cx = GetSystemMetrics(SM_CXSMICON);
    m_szIcon.cy = GetSystemMetrics(SM_CYSMICON);

    // Create tooltip
    m_tooltip.Create(m_hWnd, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP);

    TOOLINFOW ti = { 0 };
    ti.cbSize = TTTOOLINFOW_V1_SIZE;
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = m_hWnd;
    ti.uId = reinterpret_cast<UINT_PTR>(m_hWnd);
    ti.hinst = hExplorerInstance;
    ti.lpszText = MAKEINTRESOURCEW(IDS_TRAYDESKBTN_TOOLTIP);

    m_tooltip.AddTool(&ti);

    // Prep visual style
    EnsureWindowTheme(TRUE);

    // Get HWND of Taskbar
    m_hWndTaskbar = ::GetParent(hwndParent);
    if (!::IsWindow(m_hWndTaskbar))
        return E_FAIL;

    return S_OK;
}

LRESULT CTrayShowDesktopButton::OnClick(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    // The actual action can be delayed as an expected behaviour.
    // But a too late action is an unexpected behaviour.
    LONG nTime0 = m_nClickedTime;
    LONG nTime1 = ::GetMessageTime();
    if (nTime1 - nTime0 >= 600) // Ignore after 0.6 sec
        return 0;

    // Show/Hide Desktop
    ::SendMessage(m_hWndTaskbar, WM_COMMAND, TRAYCMD_TOGGLE_DESKTOP, 0);

    return 0;
}

// This function is called from OnLButtonDown and parent.
VOID CTrayShowDesktopButton::Click()
{
    // The actual action can be delayed as an expected behaviour.
    m_nClickedTime = ::GetMessageTime();
    PostMessage(TSDB_CLICK, 0, 0);
}

LRESULT CTrayShowDesktopButton::OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (!m_bPressed)
        return 0;
    m_bPressed = FALSE;
    if (::GetCapture() == m_hWnd)
        ReleaseCapture();
    Invalidate(TRUE);

    POINT pt;
    if (::GetCursorPos(&pt) && PtInButton(&pt))
        Click(); // Left-click
    return 0;
}

LRESULT CTrayShowDesktopButton::OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    EndHovering();
    m_bPressed = TRUE;
    SetCapture();
    m_bPressed = ::GetCapture() == m_hWnd;
    Invalidate(TRUE);
    return 0;
}

LRESULT CTrayShowDesktopButton::OnSettingChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    return OnThemeChanged(uMsg, wParam, lParam, bHandled);
}

LRESULT CTrayShowDesktopButton::OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    EndHovering();
    HIGHCONTRAST hcInfo;
    hcInfo.cbSize = sizeof(hcInfo);
    if (SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(hcInfo), &hcInfo, FALSE))
        m_highContrastMode = (hcInfo.dwFlags & HCF_HIGHCONTRASTON);

    EnsureWindowTheme(FALSE);

    Invalidate(TRUE);
    return 0;
}

LRESULT CTrayShowDesktopButton::OnWindowPosChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    EnsureWindowTheme(TRUE);
    return 0;
}

VOID CTrayShowDesktopButton::CloseThemes()
{
    if (m_hTheme)
    {
        ::CloseThemeData(m_hTheme);
        m_hTheme = NULL;
    }
    if (m_hFallbackTheme)
    {
        ::CloseThemeData(m_hFallbackTheme);
        m_hFallbackTheme = NULL;
    }
}

VOID CTrayShowDesktopButton::EnsureWindowTheme(BOOL setTheme)
{
    if (setTheme)
        SetWindowTheme(m_hWnd, m_bHorizontal ? L"ShowDesktop" : L"VerticalShowDesktop", NULL);

    CloseThemes();
    if (::IsWindow(m_hWndTaskbar))
    {
        m_hFallbackTheme = ::OpenThemeData(m_hWndTaskbar, L"Toolbar");
        GetThemeMargins(m_hFallbackTheme, NULL, TP_BUTTON, 0, TMT_CONTENTMARGINS, NULL, &m_ContentMargins);
    }
    else
    {
        m_hFallbackTheme = NULL;
    }

    MARGINS contentMargins;
    if (GetThemeMargins(GetWindowTheme(GetParent().m_hWnd), NULL, TNP_BACKGROUND, 0, TMT_CONTENTMARGINS, NULL, &contentMargins) == S_OK)
    {
        m_inset.cx = max(0, contentMargins.cxRightWidth - ShellScaleForDpi(5));
        m_inset.cy = max(0, contentMargins.cyBottomHeight - ShellScaleForDpi(5));
    }
    else
    {
        m_inset.cx = ShellScaleForDpi(2);
        m_inset.cy = ShellScaleForDpi(2);
    }

    m_drawWithDedicatedBackground = FALSE;
    if (IsThemeActive())
    {
        m_hTheme = OpenThemeData(m_hWnd, L"Button");
        if (m_hTheme != NULL)
            m_drawWithDedicatedBackground = !IsThemePartDefined(m_hTheme, BP_PUSHBUTTON, 0);
    }
}

LRESULT CTrayShowDesktopButton::OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    RECT rc;
    GetClientRect(&rc);

    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(&ps);
    OnDraw(hdc, &rc);
    EndPaint(&ps);

    return 0;
}

LRESULT CTrayShowDesktopButton::OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if ((lParam & PRF_CHECKVISIBLE) && !IsWindowVisible())
        return 0;

    RECT rc;
    GetClientRect(&rc);

    HDC hdc = (HDC)wParam;
    OnDraw(hdc, &rc);

    return 0;
}

BOOL CTrayShowDesktopButton::PtInButton(LPPOINT ppt) const
{
    return ppt && IsWindow() && DwmDesktopButtonContains(m_hWnd, m_hWndTaskbar, *ppt);
}

VOID CTrayShowDesktopButton::SetPeek(BOOL Enable)
{
    if (Enable == m_Peeking)
        return;
    HWND dwm = ::FindWindowW(DWM_SETTINGS_CLASS, NULL);
    if (Enable)
    {
        HWND desktop = GetShellWindow();
        if (!dwm || !desktop || !::SetPropW(m_hWnd, DWM_PROP_PEEK_DESKTOP, desktop))
            return;
    }
    else
        ::RemovePropW(m_hWnd, DWM_PROP_PEEK_DESKTOP);
    m_Peeking = Enable;
    if (dwm && !::PostMessageW(dwm, DWM_SETTINGS_PEEK, (WPARAM)m_hWnd, 0) && Enable)
    {
        ::RemovePropW(m_hWnd, DWM_PROP_PEEK_DESKTOP);
        m_Peeking = FALSE;
    }
}

VOID CTrayShowDesktopButton::EndHovering()
{
    SetPeek(FALSE);
    if (!m_bHovering)
        return;
    m_bHovering = FALSE;
    KillTimer(SHOW_DESKTOP_TIMER_ID);
    Invalidate(TRUE);
    if (m_hWndTaskbar)
        ::PostMessage(m_hWndTaskbar, WM_NCPAINT, 0, 0);
}

LRESULT CTrayShowDesktopButton::OnCancel(UINT msg, WPARAM wp, LPARAM, BOOL &handled)
{
    if (msg != WM_SHOWWINDOW || !wp)
    {
        m_bPressed = FALSE;
        EndHovering();
        Invalidate(TRUE);
    }
    handled = FALSE;
    return 0;
}

VOID CTrayShowDesktopButton::StartHovering()
{
    if (m_bHovering || m_bPressed || !IsWindowVisible())
        return;

    m_HoverStart = GetTickCount();
    m_HoverDelay = 400;
    if (m_Style == DesktopSeven)
        SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &m_HoverDelay, 0);
    if (!SetTimer(SHOW_DESKTOP_TIMER_ID, m_Style == DesktopSeven ? 60 : SHOW_DESKTOP_TIMER_INTERVAL, NULL))
        return;
    m_bHovering = TRUE;
    Invalidate(TRUE);


    ::PostMessage(m_hWndTaskbar, WM_NCPAINT, 0, 0);
}

LRESULT CTrayShowDesktopButton::OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    StartHovering();
    return 0;
}

LRESULT CTrayShowDesktopButton::OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (wParam != SHOW_DESKTOP_TIMER_ID || !m_bHovering)
        return 0;

    POINT pt;
    if (!::GetCursorPos(&pt) || !PtInButton(&pt))
        EndHovering();
    else if (m_Style == DesktopSeven && !m_highContrastMode && !m_bPressed &&
             GetTickCount() - m_HoverStart >= m_HoverDelay)
        SetPeek(TRUE);

    return 0;
}

LRESULT CTrayShowDesktopButton::OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    EndHovering();
    CloseThemes();
    if (m_icon)
    {
        DestroyIcon(m_icon);
        m_icon = NULL;
    }
    return 0;
}

VOID CTrayShowDesktopButton::OnDraw(HDC hdc, LPRECT prc)
{
    RECT rc = { prc->left, prc->top, prc->right, prc->bottom };
    LPRECT lpRc = &rc;
    HBRUSH hbrBackground = NULL;

    if (m_bModern)
    {
        ::DrawThemeParentBackground(m_hWnd, hdc, prc);
        if (m_Style == DesktopSeven)
        {
            RECT pane = *prc;
            COLORREF material = RGB(96, 131, 166);
            ShellGetTaskbarMaterial(&material);
            HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);
            SetDCBrushColor(hdc, ShellLiftColor(material, -61));
            FrameRect(hdc, &pane, brush);
            InflateRect(&pane, -1, -1);
            SetDCBrushColor(hdc, ShellLiftColor(material, m_bHovering ? 116 : 73));
            FrameRect(hdc, &pane, brush);
            InflateRect(&pane, -1, -1);
            SetDCBrushColor(hdc, ShellLiftColor(material, m_bPressed ? -16 : m_bHovering ? 58 : 26));
            FillRect(hdc, &pane, brush);
            pane.top = pane.top + (pane.bottom - pane.top) / 2;
            SetDCBrushColor(hdc, ShellLiftColor(material, m_bPressed ? -29 : m_bHovering ? 36 : 5));
            FillRect(hdc, &pane, brush);
            return;
        }
        if (m_Style == DesktopMetro)
        {
            if (m_bHovering || m_bPressed)
            {
                SetDCBrushColor(hdc, m_bPressed ? RGB(48, 113, 163) : RGB(151, 208, 244));
                FillRect(hdc, prc, (HBRUSH)GetStockObject(DC_BRUSH));
            }
            return;
        }
        if (m_bHovering || m_bPressed)
        {
            INT x = prc->left + ShellScaleForDpi(6);
            INT cyLine = ShellScaleForDpi(16);
            INT y = (prc->top + prc->bottom - cyLine) / 2;
            COLORREF crBack = GetPixel(hdc, x, y);
            BOOL bLight = (crBack != CLR_INVALID) &&
                          (GetRValue(crBack) * 299 + GetGValue(crBack) * 587 + GetBValue(crBack) * 114) / 1000 >= 140;
            RECT rcLine = { x, y, x + ShellScaleForDpi(1), y + cyLine };
            HBRUSH hbrLine = CreateSolidBrush(bLight ? RGB(118, 118, 118) : RGB(152, 152, 152));
            if (hbrLine)
            {
                FillRect(hdc, &rcLine, hbrLine);
                DeleteObject(hbrLine);
            }
        }
        return;
    }

    if (m_hTheme)
    {
        HTHEME theme;
        int part = 0;
        int state = 0;
        if (m_drawWithDedicatedBackground)
        {
            theme = m_hTheme;

            if (m_bPressed)
                state = PBS_PRESSED;
            else if (m_bHovering)
                state = PBS_HOT;
            else
                state = PBS_NORMAL;
        }
        else
        {
            part = TP_BUTTON;
            theme = m_hFallbackTheme;

            if (m_bPressed)
                state = TS_PRESSED;
            else if (m_bHovering)
                state = TS_HOT;
            else
                state = TS_NORMAL;

            if (m_bHorizontal)
                rc.right -= m_inset.cx;
            else
                rc.bottom -= m_inset.cy;
        }

        if (::IsThemeBackgroundPartiallyTransparent(theme, part, state))
            ::DrawThemeParentBackground(m_hWnd, hdc, NULL);

        ::DrawThemeBackground(theme, hdc, part, state, lpRc, lpRc);
    }
    else
    {
        hbrBackground = ::GetSysColorBrush(COLOR_3DFACE);
        ::FillRect(hdc, lpRc, hbrBackground);

        if (m_bPressed || m_bHovering)
        {
            UINT edge = m_bPressed ? BDR_SUNKENOUTER : BDR_RAISEDINNER;
            DrawEdge(hdc, lpRc, edge, BF_RECT);
        }
    }

    if (m_highContrastMode || !m_drawWithDedicatedBackground)
    {
        /* Prepare to draw icon */

        // Determine X-position of icon's top-left corner
        int iconX = rc.left;
        iconX += (rc.right - iconX) / 2;
        iconX -= m_szIcon.cx / 2;

        // Determine Y-position of icon's top-left corner
        int iconY = rc.top;
        iconY += (rc.bottom - iconY) / 2;
        iconY -= m_szIcon.cy / 2;

        // Ok now actually draw the icon itself
        if (m_icon)
        {
            DrawIconEx(hdc, iconX, iconY,
                       m_icon, 0, 0,
                       0, hbrBackground, DI_NORMAL);
        }
    }
}
