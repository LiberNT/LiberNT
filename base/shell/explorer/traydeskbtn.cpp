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
#include <math.h>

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
        return ShellScaleForDpi(ShellAeroActive() ? 15 : 12);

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
    m_bPressed = FALSE;
    ReleaseCapture();
    Invalidate(TRUE);

    POINT pt;
    ::GetCursorPos(&pt);
    if (PtInButton(&pt))
        Click(); // Left-click
    return 0;
}

LRESULT CTrayShowDesktopButton::OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    m_bPressed = TRUE;
    SetCapture();
    Invalidate(TRUE);
    return 0;
}

LRESULT CTrayShowDesktopButton::OnSettingChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    LRESULT ret = OnThemeChanged(uMsg, wParam, lParam, bHandled);
    EnsureWindowTheme(TRUE);
    return ret;
}

LRESULT CTrayShowDesktopButton::OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    HIGHCONTRAST hcInfo;
    hcInfo.cbSize = sizeof(hcInfo);
    if (SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(hcInfo), &hcInfo, FALSE))
        m_highContrastMode = (hcInfo.dwFlags & HCF_HIGHCONTRASTON);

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

    EnsureWindowTheme(FALSE);

    Invalidate(TRUE);
    return 0;
}

LRESULT CTrayShowDesktopButton::OnWindowPosChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    EnsureWindowTheme(TRUE);
    return 0;
}

VOID CTrayShowDesktopButton::EnsureWindowTheme(BOOL setTheme)
{
    if (setTheme)
        SetWindowTheme(m_hWnd, m_bHorizontal ? L"ShowDesktop" : L"VerticalShowDesktop", NULL);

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
    if (!ppt || !IsWindow())
        return FALSE;

    RECT rc;
    GetWindowRect(&rc);
    INT cxEdge = ::GetSystemMetrics(SM_CXEDGE), cyEdge = ::GetSystemMetrics(SM_CYEDGE);
    ::InflateRect(&rc, max(cxEdge, 1), max(cyEdge, 1));

    return m_bHorizontal
        ? (ppt->x > rc.left)
        : (ppt->y > rc.top);
}

VOID CTrayShowDesktopButton::StartHovering()
{
    if (m_bHovering)
        return;

    m_bHovering = TRUE;
    Invalidate(TRUE);

    SetTimer(SHOW_DESKTOP_TIMER_ID, SHOW_DESKTOP_TIMER_INTERVAL, NULL);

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
    ::GetCursorPos(&pt);
    if (!PtInButton(&pt)) // The end of hovering?
    {
        m_bHovering = FALSE;
        KillTimer(SHOW_DESKTOP_TIMER_ID);
        Invalidate(TRUE);

        ::PostMessage(m_hWndTaskbar, WM_NCPAINT, 0, 0);
    }

    return 0;
}

LRESULT CTrayShowDesktopButton::OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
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

    return 0;
}

static VOID
DrawPanelPeek(HDC hdc, const RECT *prc, BOOL bPressed)
{
    const INT cx = ShellScaleForDpi(2), cy = ShellScaleForDpi(bPressed ? 18 : 24), Pad = ShellScaleForDpi(6);
    const INT Width = cx + 2 * Pad, Height = cy + 2 * Pad, Offset = ShellScaleForDpi(1);
    const float Sigma = (float)ShellScaleForDpi(4) / 2.0f, Radius = cx / 2.0f;
    BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    float *Mask, *Row, *Shadow, Kernel[64], Sum = 0.0f;
    PULONG pBits = NULL;
    HBITMAP hbm;
    HDC hdcMem;
    HGDIOBJ hbmOld;
    INT x, y, i;

    if (Pad >= (INT)_countof(Kernel) / 2)
        return;
    Mask = (float *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 3 * sizeof(float) * Width * Height);
    if (!Mask)
        return;
    Row = Mask + Width * Height;
    Shadow = Row + Width * Height;
    for (y = 0; y < cy; y++)
    {
        for (x = 0; x < cx; x++)
        {
            INT Inside = 0;

            for (i = 0; i < 16; i++)
            {
                float px = x + ((i & 3) + 0.5f) / 4.0f, py = y + ((i >> 2) + 0.5f) / 4.0f;
                float dy = py < Radius ? Radius - py : py > cy - Radius ? py - (cy - Radius) : 0.0f, dx = px - Radius;

                Inside += dx * dx + dy * dy <= Radius * Radius;
            }
            Mask[(y + Pad) * Width + x + Pad] = Inside / 16.0f;
        }
    }
    for (i = -Pad; i <= Pad; i++)
        Sum += Kernel[i + Pad] = expf(-(float)(i * i) / (2.0f * Sigma * Sigma));
    for (i = 0; i <= 2 * Pad; i++)
        Kernel[i] /= Sum;
    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
            for (i = -Pad; i <= Pad; i++)
                if (x + i >= 0 && x + i < Width)
                    Row[y * Width + x] += Mask[y * Width + x + i] * Kernel[i + Pad];
    for (y = 0; y < Height; y++)
        for (x = 0; x < Width; x++)
            for (i = -Pad; i <= Pad; i++)
                if (y - Offset + i >= 0 && y - Offset + i < Height)
                    Shadow[y * Width + x] += Row[(y - Offset + i) * Width + x] * Kernel[i + Pad];
    hdcMem = CreateCompatibleDC(hdc);
    hbm = hdcMem ? CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0) : NULL;
    if (hbm && pBits)
    {
        for (i = 0; i < Width * Height; i++)
        {
            float Pill = Mask[i] * 0xE6 / 255.0f, Alpha = Pill + Shadow[i] * 0.4f * (1.0f - Pill);
            ULONG Ink = (ULONG)(Pill * 255.0f + 0.5f);

            pBits[i] = ((ULONG)(Alpha * 255.0f + 0.5f) << 24) | (Ink << 16) | (Ink << 8) | Ink;
        }
        hbmOld = SelectObject(hdcMem, hbm);
        GdiAlphaBlend(hdc, (prc->left + prc->right - cx) / 2 - Pad, (prc->top + prc->bottom - cy) / 2 - Pad, Width,
                      Height, hdcMem, 0, 0, Width, Height, Blend);
        SelectObject(hdcMem, hbmOld);
    }
    if (hbm)
        DeleteObject(hbm);
    if (hdcMem)
        DeleteDC(hdcMem);
    HeapFree(GetProcessHeap(), 0, Mask);
}

static VOID
DrawPanelPeekLine(HDC hdc, const RECT *prc, BOOL bLight)
{
    BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    const INT cx = ShellScaleForDpi(1), cy = ShellScaleForDpi(28);
    PULONG pBits = NULL;
    HDC hdcMem = CreateCompatibleDC(hdc);
    HBITMAP hbm = hdcMem ? CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0) : NULL;
    HGDIOBJ hbmOld;

    if (hbm && pBits)
    {
        *pBits = bLight ? 0x75000000u : 0x80808080u;
        hbmOld = SelectObject(hdcMem, hbm);
        GdiAlphaBlend(hdc, (prc->left + prc->right - cx) / 2, (prc->top + prc->bottom - cy) / 2, cx, cy, hdcMem, 0, 0, 1,
                      1, Blend);
        SelectObject(hdcMem, hbmOld);
    }
    if (hbm)
        DeleteObject(hbm);
    if (hdcMem)
        DeleteDC(hdcMem);
}

VOID CTrayShowDesktopButton::OnDraw(HDC hdc, LPRECT prc)
{
    RECT rc = { prc->left, prc->top, prc->right, prc->bottom };
    LPRECT lpRc = &rc;
    HBRUSH hbrBackground = NULL;

    if (m_bModern)
    {
        ::DrawThemeParentBackground(m_hWnd, hdc, prc);
        if (ShellAeroActive() && ShellAeroPaintPeek(hdc, prc, GetDeviceCaps(hdc, LOGPIXELSX), m_bHovering || m_bPressed))
            return;
        if ((m_bHovering || m_bPressed) && ShellTrayOnWallpaper(m_hWnd))
        {
            DrawPanelPeek(hdc, prc, m_bPressed);
            return;
        }
        if ((m_bHovering || m_bPressed) && ShellTrayOnPanel(m_hWnd))
        {
            DrawPanelPeekLine(hdc, prc, ShellTaskbarIsLight());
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
