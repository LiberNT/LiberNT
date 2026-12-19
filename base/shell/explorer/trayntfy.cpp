/*
 * ReactOS Explorer
 *
 * Copyright 2006 - 2007 Thomas Weidenmueller <w3seek@reactos.org>
 * Copyright 2018 Ged Murphy <gedmurphy@reactos.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "precomp.h"
#include <commoncontrols.h>
#include <shellframe.h>

static const WCHAR szTrayNotifyWndClass[] = L"TrayNotifyWnd";

#define TRAY_NOTIFY_WND_SPACING_X   ShellScaleForDpi(1)
#define TRAY_NOTIFY_WND_SPACING_Y   ShellScaleForDpi(1)
#define TRAY_CHEVRON_WIDTH          ShellScaleForDpi(32)
#define TRAY_QS_WIDTH               ShellScaleForDpi(32)

static const WCHAR szTrayChevronClass[] = L"TrayChevronButton";
static const WCHAR szTrayQuickSettingsClass[] = L"TrayQuickSettingsButton";

static VOID
TrayPaintBuffered(HWND hWnd, HDC hdc, VOID (*pfnPaint)(HWND, HDC, const RECT *, PVOID), PVOID pContext)
{
    RECT rc;
    HDC hdcMem;
    HBITMAP hbm;
    HGDIOBJ hbmOld;

    ::GetClientRect(hWnd, &rc);
    hdcMem = CreateCompatibleDC(hdc);
    hbm = hdcMem ? CreateCompatibleBitmap(hdc, rc.right, rc.bottom) : NULL;
    if (!hbm)
    {
        if (hdcMem)
            DeleteDC(hdcMem);
        DrawThemeParentBackground(hWnd, hdc, &rc);
        pfnPaint(hWnd, hdc, &rc, pContext);
        return;
    }
    hbmOld = SelectObject(hdcMem, hbm);
    DrawThemeParentBackground(hWnd, hdcMem, &rc);
    pfnPaint(hWnd, hdcMem, &rc, pContext);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
}

class CTrayChevronButton :
    public CWindowImpl<CTrayChevronButton, CWindow, CControlWinTraits>
{
    HWND m_hwndPager;
    BOOL m_bHot;
    BOOL m_bPressed;
    BOOL m_bTracking;
    CTooltips m_Tooltip;
    WCHAR m_szTip[64];

    static VOID Paint(HWND hWnd, HDC hdc, const RECT *prc, PVOID pContext)
    {
        CTrayChevronButton *pThis = (CTrayChevronButton *)pContext;
        BOOL bOpen = TrayOverflow_IsOpen();
        INT iState = 0;
        RECT rcPill;

        if (pThis->m_bPressed)
            iState = TRAY_PILL_PRESSED;
        else if (bOpen)
            iState = TRAY_PILL_CHECKED;
        else if (pThis->m_bHot)
            iState = TRAY_PILL_HOT;
        ShellGetTrayPillRect(prc, &rcPill);
        ShellDrawTrayPill(hdc, &rcPill, iState);
        if (ShellOnFlatBar(hWnd))
        {
            ShellDrawFlatTrayGlyph(hdc, &rcPill, bOpen ? L"tray-collapse" : L"tray-expand",
                                   bOpen ? L"chevron_down_16_regular" : L"chevron_up_16_regular",
                                   ShellTrayIsLight(hWnd));
            return;
        }
        ShellDrawTrayGlyphEx(hdc, &rcPill, bOpen ? IDI_FLU_TRAYCHEVDOWN : IDI_FLU_TRAYCHEVUP, ShellTrayIsLight(hWnd),
                             ShellTrayOnWallpaper(hWnd));
    }

public:
    CTrayChevronButton() : m_hwndPager(NULL), m_bHot(FALSE), m_bPressed(FALSE), m_bTracking(FALSE)
    {
        m_szTip[0] = UNICODE_NULL;
    }

    DECLARE_WND_CLASS_EX(szTrayChevronClass, CS_HREDRAW | CS_VREDRAW, COLOR_3DFACE)

    HWND DoCreate(HWND hwndParent, HWND hwndPager)
    {
        m_hwndPager = hwndPager;
        Create(hwndParent, NULL, NULL, WS_CHILD | WS_CLIPSIBLINGS);
        if (!m_hWnd)
            return NULL;

        if (!LoadStringW(hExplorerInstance, IDS_TRAYCHEVRON_TOOLTIP, m_szTip, _countof(m_szTip)))
            StringCchCopyW(m_szTip, _countof(m_szTip), L"Show hidden icons");
        m_Tooltip.Create(m_hWnd, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP);
        TTTOOLINFOW ti = { 0 };
        ti.cbSize = TTTOOLINFOW_V1_SIZE;
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = m_hWnd;
        ti.uId = reinterpret_cast<UINT_PTR>(m_hWnd);
        ti.lpszText = m_szTip;
        m_Tooltip.AddTool(&ti);
        return m_hWnd;
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return TRUE;
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        PAINTSTRUCT ps;
        HDC hdc = (uMsg == WM_PRINTCLIENT) ? (HDC)wParam : BeginPaint(&ps);

        if (hdc)
            TrayPaintBuffered(m_hWnd, hdc, Paint, this);
        if (uMsg != WM_PRINTCLIENT)
            EndPaint(&ps);
        return 0;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (!m_bTracking)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
            TrackMouseEvent(&tme);
            m_bTracking = TRUE;
        }
        if (!m_bHot)
        {
            m_bHot = TRUE;
            Invalidate(FALSE);
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        m_bTracking = FALSE;
        m_bHot = FALSE;
        Invalidate(FALSE);
        return 0;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        m_bPressed = TRUE;
        SetCapture();
        Invalidate(FALSE);
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT rc;

        if (!m_bPressed)
            return 0;
        m_bPressed = FALSE;
        ReleaseCapture();
        GetClientRect(&rc);
        if (PtInRect(&rc, pt))
        {
            m_Tooltip.Pop();
            GetWindowRect(&rc);
            TrayOverflow_Toggle(m_hWnd, &rc, m_hwndPager);
        }
        Invalidate(FALSE);
        return 0;
    }

    LRESULT OnCaptureChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_bPressed && (HWND)lParam != m_hWnd)
        {
            m_bPressed = FALSE;
            Invalidate(FALSE);
        }
        return 0;
    }

    BEGIN_MSG_MAP(CTrayChevronButton)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPaint)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
    END_MSG_MAP()
};

class CTrayQuickSettingsButton :
    public CWindowImpl<CTrayQuickSettingsButton, CWindow, CControlWinTraits>
{
    BOOL m_bHot;
    BOOL m_bPressed;
    BOOL m_bTracking;
    BOOL m_bFrameStarted;
    HWND m_hwndPager;
    CTooltips m_Tooltip;
    WCHAR m_szTip[64];

    BOOL GetPanelIcons(PTRAYICONLIST pList)
    {
        pList->cItems = 0;
        return m_hwndPager && ShellTrayOnPanel(m_hWnd) &&
               ::SendMessageW(m_hwndPager, TNWM_GETSYSTEMICONS, 0, (LPARAM)pList) && pList->cItems > 0;
    }

    static VOID PaintPanelIcons(HWND hWnd, HDC hdc, const RECT *prc, const TRAYICONLIST *pList)
    {
        INT Cell = ShellScaleForDpi(SHELL_PANEL_TRAY_CELL), Gap = ShellScaleForDpi(SHELL_PANEL_TRAY_ICON_GAP);
        INT x = prc->left + ShellScaleForDpi(SHELL_PANEL_TRAY_PAD), cx, cy;

        if (!pList->himl || !ImageList_GetIconSize(pList->himl, &cx, &cy))
            return;
        for (UINT i = 0; i < pList->cItems; i++, x += Cell + Gap)
        {
            HICON hIcon = ImageList_GetIcon(pList->himl, pList->Items[i].iImage, ILD_TRANSPARENT);
            INT xIcon = x + (Cell - cx) / 2, yIcon = prc->top + (prc->bottom - prc->top - cy) / 2;

            if (!hIcon)
                continue;
            if (ShellTrayOnWallpaper(hWnd))
                ShellDrawIconShadowed(hdc, xIcon, yIcon, hIcon, cx, cy);
            else if (ShellTrayIsLight(hWnd))
                ShellDrawIconTinted(hdc, xIcon, yIcon, hIcon, cx, cy, RGB(25, 25, 25));
            else
                DrawIconEx(hdc, xIcon, yIcon, hIcon, cx, cy, 0, NULL, DI_NORMAL);
            DestroyIcon(hIcon);
        }
    }

    static VOID Paint(HWND hWnd, HDC hdc, const RECT *prc, PVOID pContext)
    {
        CTrayQuickSettingsButton *pThis = (CTrayQuickSettingsButton *)pContext;
        INT iState = 0, cx = GetSystemMetrics(SM_CXSMICON);
        TRAYICONLIST List;
        RECT rcPill;
        HICON hIcon;

        if (pThis->m_bPressed)
            iState = TRAY_PILL_PRESSED;
        else if (TrayQuickSettings_IsOpen())
            iState = TRAY_PILL_CHECKED;
        else if (pThis->m_bHot)
            iState = TRAY_PILL_HOT;
        ShellGetTrayPillRect(prc, &rcPill);
        ShellDrawTrayPill(hdc, &rcPill, iState);
        if (pThis->GetPanelIcons(&List))
        {
            PaintPanelIcons(hWnd, hdc, &rcPill, &List);
            return;
        }
        if (!pThis->m_bFrameStarted)
            return;
        if (ShellOnFlatBar(hWnd))
        {
            ShellDrawFlatTrayGlyph(hdc, &rcPill, L"tray-settings", L"options_16_regular", ShellTrayIsLight(hWnd));
            return;
        }
        hIcon = ShellFrame::CreateGlyphIcon(L"toggle_multiple_20_regular", cx,
                                            ShellTrayIsLight(hWnd) ? RGB(25, 25, 25) : RGB(255, 255, 255));
        if (!hIcon)
            return;
        if (ShellTrayOnWallpaper(hWnd))
            ShellDrawIconShadowed(hdc, rcPill.left + (rcPill.right - rcPill.left - cx) / 2,
                                  rcPill.top + (rcPill.bottom - rcPill.top - cx) / 2, hIcon, cx, cx);
        else
            DrawIconEx(hdc, rcPill.left + (rcPill.right - rcPill.left - cx) / 2,
                       rcPill.top + (rcPill.bottom - rcPill.top - cx) / 2, hIcon, cx, cx, 0, NULL, DI_NORMAL);
        DestroyIcon(hIcon);
    }

public:
    CTrayQuickSettingsButton() : m_bHot(FALSE), m_bPressed(FALSE), m_bTracking(FALSE), m_bFrameStarted(FALSE),
                                 m_hwndPager(NULL)
    {
        m_szTip[0] = UNICODE_NULL;
    }

    VOID SetPager(HWND hwndPager)
    {
        m_hwndPager = hwndPager;
    }

    INT Width()
    {
        TRAYICONLIST List;

        if (!GetPanelIcons(&List))
            return TRAY_QS_WIDTH;
        return max(TRAY_QS_WIDTH, (INT)(2 * ShellScaleForDpi(SHELL_PANEL_TRAY_PAD) +
                                        List.cItems * ShellScaleForDpi(SHELL_PANEL_TRAY_CELL) +
                                        (List.cItems - 1) * ShellScaleForDpi(SHELL_PANEL_TRAY_ICON_GAP)));
    }

    DECLARE_WND_CLASS_EX(szTrayQuickSettingsClass, CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS, COLOR_3DFACE)

    HWND DoCreate(HWND hwndParent)
    {
        Create(hwndParent, NULL, NULL, WS_CHILD | WS_CLIPSIBLINGS);
        if (!m_hWnd)
            return NULL;

        m_bFrameStarted = ShellFrame::Startup();
        if (!LoadStringW(hExplorerInstance, IDS_TRAYQUICKSETTINGS_TOOLTIP, m_szTip, _countof(m_szTip)))
            StringCchCopyW(m_szTip, _countof(m_szTip), L"Quick settings");
        m_Tooltip.Create(m_hWnd, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP);
        TTTOOLINFOW ti = { 0 };
        ti.cbSize = TTTOOLINFOW_V1_SIZE;
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = m_hWnd;
        ti.uId = reinterpret_cast<UINT_PTR>(m_hWnd);
        ti.lpszText = m_szTip;
        m_Tooltip.AddTool(&ti);
        return m_hWnd;
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return TRUE;
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        PAINTSTRUCT ps;
        HDC hdc = (uMsg == WM_PRINTCLIENT) ? (HDC)wParam : BeginPaint(&ps);

        if (hdc)
            TrayPaintBuffered(m_hWnd, hdc, Paint, this);
        if (uMsg != WM_PRINTCLIENT)
            EndPaint(&ps);
        return 0;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (!m_bTracking)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
            TrackMouseEvent(&tme);
            m_bTracking = TRUE;
        }
        if (!m_bHot)
        {
            m_bHot = TRUE;
            Invalidate(FALSE);
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        m_bTracking = FALSE;
        m_bHot = FALSE;
        Invalidate(FALSE);
        return 0;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        m_bPressed = TRUE;
        SetCapture();
        Invalidate(FALSE);
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT rc;

        if (!m_bPressed)
            return 0;
        m_bPressed = FALSE;
        ReleaseCapture();
        GetClientRect(&rc);
        if (PtInRect(&rc, pt))
        {
            m_Tooltip.Pop();
            GetWindowRect(&rc);
            TrayQuickSettings_Toggle(m_hWnd, &rc);
        }
        Invalidate(FALSE);
        return 0;
    }

    LRESULT OnCaptureChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_bPressed && (HWND)lParam != m_hWnd)
        {
            m_bPressed = FALSE;
            Invalidate(FALSE);
        }
        return 0;
    }

    LRESULT OnRButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        static const UINT Messages[] = { WM_RBUTTONDOWN, WM_RBUTTONUP, WM_CONTEXTMENU };
        INT Step = ShellScaleForDpi(SHELL_PANEL_TRAY_CELL) + ShellScaleForDpi(SHELL_PANEL_TRAY_ICON_GAP);
        INT x = GET_X_LPARAM(lParam) - ShellScaleForDpi(SHELL_PANEL_TRAY_PAD) +
                ShellScaleForDpi(SHELL_PANEL_TRAY_ICON_GAP) / 2;
        TRAYICONLIST List;
        TRAYICONEVENT Event;
        UINT Index;

        if (!GetPanelIcons(&List))
        {
            bHandled = FALSE;
            return 0;
        }
        Index = (UINT)min(max(x / Step, 0), (INT)List.cItems - 1);
        Event.hWnd = List.Items[Index].hWnd;
        Event.uID = List.Items[Index].uID;
        for (UINT i = 0; i < _countof(Messages); i++)
        {
            Event.uMsg = Messages[i];
            /* The click only closed the menu of this icon */
            if (!::SendMessageW(m_hwndPager, TNWM_TRAYICONEVENT, 0, (LPARAM)&Event))
                break;
        }
        return 0;
    }

    BEGIN_MSG_MAP(CTrayQuickSettingsButton)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPaint)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
        MESSAGE_HANDLER(WM_RBUTTONUP, OnRButtonUp)
    END_MSG_MAP()
};

/*
 * TrayNotifyWnd
 */

class CTrayNotifyWnd :
    public CComCoClass<CTrayNotifyWnd>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CWindowImpl < CTrayNotifyWnd, CWindow, CControlWinTraits >,
    public IOleWindow
{
    CComPtr<IUnknown> m_clock;
    CTrayShowDesktopButton m_ShowDesktopButton;
    CComPtr<IUnknown> m_pager;
    CTrayChevronButton m_Chevron;
    CTrayQuickSettingsButton m_QuickSettings;

    HWND m_hwndClock;
    HWND m_hwndShowDesktop;
    HWND m_hwndPager;

    HTHEME TrayTheme;
    SIZE trayClockMinSize;
    SIZE trayShowDesktopSize;
    SIZE trayNotifySize;
    MARGINS ContentMargin;
    BOOL IsHorizontal;
    BOOL m_bModern;
    BOOL m_bChevron;
    BOOL m_bFlat;
    INT m_cxQuickSettings;

public:
    CTrayNotifyWnd() :
        m_hwndClock(NULL),
        m_hwndPager(NULL),
        TrayTheme(NULL),
        IsHorizontal(FALSE),
        m_bModern(FALSE),
        m_bChevron(FALSE),
        m_bFlat(FALSE),
        m_cxQuickSettings(0)
    {
        ZeroMemory(&trayClockMinSize, sizeof(trayClockMinSize));
        ZeroMemory(&trayShowDesktopSize, sizeof(trayShowDesktopSize));
        ZeroMemory(&trayNotifySize, sizeof(trayNotifySize));
        ZeroMemory(&ContentMargin, sizeof(ContentMargin));
    }
    ~CTrayNotifyWnd() { }

    LRESULT OnThemeChanged()
    {
        if (TrayTheme)
            CloseThemeData(TrayTheme);

        if (IsThemeActive())
            TrayTheme = OpenThemeData(m_hWnd, L"TrayNotify");
        else
            TrayTheme = NULL;

        if (TrayTheme)
        {
            SetWindowExStyle(m_hWnd, WS_EX_STATICEDGE, 0);

            GetThemeMargins(TrayTheme,
                NULL,
                TNP_BACKGROUND,
                0,
                TMT_CONTENTMARGINS,
                NULL,
                &ContentMargin);
        }
        else
        {
            SetWindowExStyle(m_hWnd, WS_EX_STATICEDGE, WS_EX_STATICEDGE);

            ContentMargin.cxLeftWidth = ShellScaleForDpi(2);
            ContentMargin.cxRightWidth = ShellScaleForDpi(2);
            ContentMargin.cyTopHeight = ShellScaleForDpi(2);
            ContentMargin.cyBottomHeight = ShellScaleForDpi(2);
        }

        if (m_hwndClock)
            ::SendMessageW(m_hwndClock, WM_THEMECHANGED, 0, 0);
        if (m_Chevron.m_hWnd)
            m_Chevron.Invalidate(FALSE);

        return TRUE;
    }

    LRESULT OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return OnThemeChanged();
    }

    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HRESULT hr;

        hr = CTrayClockWnd_CreateInstance(m_hWnd, IID_PPV_ARG(IUnknown, &m_clock));
        if (FAILED_UNEXPECTEDLY(hr))
            return FALSE;

        hr = IUnknown_GetWindow(m_clock, &m_hwndClock);
        if (FAILED_UNEXPECTEDLY(hr))
            return FALSE;

        hr = CSysPagerWnd_CreateInstance(m_hWnd, IID_PPV_ARG(IUnknown, &m_pager));
        if (FAILED_UNEXPECTEDLY(hr))
            return FALSE;

        hr = IUnknown_GetWindow(m_pager, &m_hwndPager);
        if (FAILED_UNEXPECTEDLY(hr))
            return FALSE;

        /* Create the 'Show Desktop' button */
        m_ShowDesktopButton.DoCreate(m_hWnd);
        m_hwndShowDesktop = m_ShowDesktopButton.m_hWnd;

        m_Chevron.DoCreate(m_hWnd, m_hwndPager);
        m_QuickSettings.DoCreate(m_hWnd);
        m_QuickSettings.SetPager(m_hwndPager);

        return TRUE;
    }

    UINT GetOverflowCount()
    {
        TRAYICONLIST List;

        ZeroMemory(&List, sizeof(List));
        ::SendMessage(m_hwndPager, TNWM_GETTRAYICONS, 0, (LPARAM)&List);
        return List.cItems;
    }

    BOOL GetModernMinimumSize(IN OUT PSIZE pSize)
    {
        SIZE clockSize = { 0, pSize->cy };
        SIZE traySize = { 0, pSize->cy };

        m_bFlat = ShellOnFlatBar(m_hWnd);
        ZeroMemory(&trayClockMinSize, sizeof(trayClockMinSize));
        if (!GetHideClock() && pSize->cy > 0)
        {
            ::SendMessage(m_hwndClock, TNWM_GETMINIMUMSIZE, TNWM_MINSIZE_MODERN, (LPARAM)&clockSize);
            trayClockMinSize = clockSize;
        }

        ::SendMessage(m_hwndPager, TNWM_GETMINIMUMSIZE, TNWM_MINSIZE_MODERN, (LPARAM)&traySize);
        trayNotifySize = traySize;

        m_bChevron = (GetOverflowCount() != 0);

        m_ShowDesktopButton.m_bModern = TRUE;
        trayShowDesktopSize.cx = (g_TaskbarSettings.bShowDesktopButton && ::GetParent(m_hwndShowDesktop) == m_hWnd) ?
                                 m_ShowDesktopButton.WidthOrHeight() : 0;
        trayShowDesktopSize.cy = pSize->cy;

        m_cxQuickSettings = m_QuickSettings.Width();
        pSize->cx = (m_bChevron ? TRAY_CHEVRON_WIDTH : 0) + trayNotifySize.cx +
                    m_cxQuickSettings + trayClockMinSize.cx + trayShowDesktopSize.cx;
        pSize->cx += PanelGap() * ((m_bChevron ? 1 : 0) + (trayNotifySize.cx > 0 ? 1 : 0) + (trayClockMinSize.cx > 0 ? 1 : 0));
        pSize->cx += FlatEdge();
        return TRUE;
    }

    INT PanelGap()
    {
        return (m_bFlat || ShellTrayOnPanel(m_hWnd)) ? ShellScaleForDpi(SHELL_PANEL_TRAY_GAP) : 0;
    }

    /* On a flat bar the last button keeps its distance from the display's edge with and without the show desktop strip */
    INT FlatEdge()
    {
        return m_bFlat ? max(0, ShellScaleForDpi(SHELL_FLAT_TRAY_EDGE) - trayShowDesktopSize.cx) : 0;
    }

    VOID AlignModernControls(IN CONST RECT *prcClient)
    {
        CONST UINT swpFlags = SWP_NOCOPYBITS | SWP_NOZORDER | SWP_NOACTIVATE;
        INT cy = prcClient->bottom - prcClient->top;
        INT x = prcClient->right;

        if (g_TaskbarSettings.bShowDesktopButton && ::GetParent(m_hwndShowDesktop) == m_hWnd)
        {
            x -= trayShowDesktopSize.cx;
            ::SetWindowPos(m_hwndShowDesktop, NULL, x, prcClient->top, trayShowDesktopSize.cx, cy, swpFlags);
        }
        x -= FlatEdge();

        if (!GetHideClock())
        {
            x -= trayClockMinSize.cx;
            ::SetWindowPos(m_hwndClock, NULL, x, prcClient->top, trayClockMinSize.cx, cy, swpFlags);
            if (trayClockMinSize.cx > 0)
                x -= PanelGap();
        }

        x -= m_cxQuickSettings;
        ::SetWindowPos(m_QuickSettings, NULL, x, prcClient->top, m_cxQuickSettings, cy, swpFlags | SWP_SHOWWINDOW);
        m_QuickSettings.Invalidate(FALSE);

        if (trayNotifySize.cx > 0)
            x -= PanelGap();
        x -= trayNotifySize.cx;
        ::SetWindowPos(m_hwndPager, NULL, x, prcClient->top, trayNotifySize.cx, cy, swpFlags);

        if (m_bChevron)
            x -= PanelGap();
        x -= TRAY_CHEVRON_WIDTH;
        ::SetWindowPos(m_Chevron, NULL, x, prcClient->top, TRAY_CHEVRON_WIDTH, cy,
                       swpFlags | (m_bChevron ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }

    BOOL GetMinimumSize(IN OUT PSIZE pSize)
    {
        SIZE clockSize = { 0, 0 };
        SIZE traySize = { 0, 0 };
        SIZE showDesktopSize = { 0, 0 };
        BOOL bHideClock = GetHideClock();

        m_bModern = ShellIsModernTray(IsHorizontal);
        if (m_bModern)
            return GetModernMinimumSize(pSize);

        m_bChevron = FALSE;
        m_ShowDesktopButton.m_bModern = FALSE;
        if (m_Chevron.m_hWnd)
            m_Chevron.ShowWindow(SW_HIDE);
        if (m_QuickSettings.m_hWnd)
            m_QuickSettings.ShowWindow(SW_HIDE);

        if (!bHideClock)
        {
            if (IsHorizontal)
            {
                clockSize.cy = pSize->cy;
                if (clockSize.cy <= 0)
                    goto NoClock;
            }
            else
            {
                clockSize.cx = pSize->cx;
                if (clockSize.cx <= 0)
                    goto NoClock;
            }

            ::SendMessage(m_hwndClock, TNWM_GETMINIMUMSIZE, (WPARAM) IsHorizontal, (LPARAM) &clockSize);

            trayClockMinSize = clockSize;
        }
        else
        NoClock:
        trayClockMinSize = clockSize;

        if (IsHorizontal)
        {
            traySize.cy = pSize->cy - 2 * TRAY_NOTIFY_WND_SPACING_Y;
        }
        else
        {
            traySize.cx = pSize->cx - 2 * TRAY_NOTIFY_WND_SPACING_X;
        }

        ::SendMessage(m_hwndPager, TNWM_GETMINIMUMSIZE, (WPARAM) IsHorizontal, (LPARAM) &traySize);

        trayNotifySize = traySize;

        INT showDesktopButtonExtent = 0;
        if (g_TaskbarSettings.bShowDesktopButton)
        {
            showDesktopButtonExtent = m_ShowDesktopButton.WidthOrHeight();
            if (IsHorizontal)
            {
                showDesktopSize.cx = showDesktopButtonExtent;
                showDesktopSize.cy = pSize->cy;
            }
            else
            {
                showDesktopSize.cx = pSize->cx;
                showDesktopSize.cy = showDesktopButtonExtent;
            }
        }
        trayShowDesktopSize = showDesktopSize;

        if (IsHorizontal)
        {
            pSize->cx = ContentMargin.cxLeftWidth + TRAY_NOTIFY_WND_SPACING_X + traySize.cx;

            if (!bHideClock)
                pSize->cx += TRAY_NOTIFY_WND_SPACING_X + trayClockMinSize.cx;

            if (g_TaskbarSettings.bShowDesktopButton)
                pSize->cx += showDesktopButtonExtent;
            else
                pSize->cx += ContentMargin.cxRightWidth;
        }
        else
        {
            pSize->cy = ContentMargin.cyTopHeight + TRAY_NOTIFY_WND_SPACING_Y + traySize.cy;

            if (!bHideClock)
                pSize->cy += TRAY_NOTIFY_WND_SPACING_Y + trayClockMinSize.cy;

            if (g_TaskbarSettings.bShowDesktopButton)
                pSize->cy += showDesktopButtonExtent;
            else
                pSize->cy += ContentMargin.cyBottomHeight;
        }

        return TRUE;
    }

    VOID Size(IN OUT SIZE *pszClient)
    {
        RECT rcClient = {0, 0, pszClient->cx, pszClient->cy};
        AlignControls(&rcClient);
        pszClient->cx = rcClient.right - rcClient.left;
        pszClient->cy = rcClient.bottom - rcClient.top;
    }

    VOID AlignControls(IN CONST PRECT prcClient OPTIONAL)
    {
        RECT rcClient;
        if (prcClient != NULL)
            rcClient = *prcClient;
        else
            GetClientRect(&rcClient);

        if (m_bModern)
        {
            AlignModernControls(&rcClient);
            return;
        }

        rcClient.left += ContentMargin.cxLeftWidth;
        rcClient.top += ContentMargin.cyTopHeight;
        rcClient.right -= ContentMargin.cxRightWidth;
        rcClient.bottom -= ContentMargin.cyBottomHeight;

        CONST UINT swpFlags = SWP_DRAWFRAME | SWP_NOCOPYBITS | SWP_NOZORDER;

        if (g_TaskbarSettings.bShowDesktopButton)
        {
            POINT ptShowDesktop =
            {
                rcClient.left,
                rcClient.top
            };
            SIZE showDesktopSize =
            {
                rcClient.right - rcClient.left,
                rcClient.bottom - rcClient.top
            };

            INT cxyShowDesktop = m_ShowDesktopButton.WidthOrHeight();
            if (IsHorizontal)
            {
                if (!TrayTheme)
                {
                    ptShowDesktop.y -= ContentMargin.cyTopHeight;
                    showDesktopSize.cy += ContentMargin.cyTopHeight + ContentMargin.cyBottomHeight;
                }

                rcClient.right -= (cxyShowDesktop - ContentMargin.cxRightWidth);

                ptShowDesktop.x = rcClient.right;
                showDesktopSize.cx = cxyShowDesktop;
            }
            else
            {
                if (!TrayTheme)
                {
                    ptShowDesktop.x -= ContentMargin.cxLeftWidth;
                    showDesktopSize.cx += ContentMargin.cxLeftWidth + ContentMargin.cxRightWidth;
                }

                rcClient.bottom -= (cxyShowDesktop - ContentMargin.cyBottomHeight);

                ptShowDesktop.y = rcClient.bottom;
                showDesktopSize.cy = cxyShowDesktop;
            }

            /* Resize and reposition the button */
            ::SetWindowPos(m_hwndShowDesktop,
                NULL,
                ptShowDesktop.x,
                ptShowDesktop.y,
                showDesktopSize.cx,
                showDesktopSize.cy,
                swpFlags);
        }

        if (!GetHideClock())
        {
            POINT ptClock = { rcClient.left, rcClient.top };
            SIZE clockSize = { rcClient.right - rcClient.left, rcClient.bottom - rcClient.top };

            if (IsHorizontal)
            {
                rcClient.right -= trayClockMinSize.cx;

                ptClock.x = rcClient.right;
                clockSize.cx = trayClockMinSize.cx;
            }
            else
            {
                rcClient.bottom -= trayClockMinSize.cy;

                ptClock.y = rcClient.bottom;
                clockSize.cy = trayClockMinSize.cy;
            }

            ::SetWindowPos(m_hwndClock,
                NULL,
                ptClock.x,
                ptClock.y,
                clockSize.cx,
                clockSize.cy,
                swpFlags);
        }

        POINT ptPager;
        if (IsHorizontal)
        {
            ptPager.x = ContentMargin.cxLeftWidth + TRAY_NOTIFY_WND_SPACING_X;
            ptPager.y = ((rcClient.bottom - rcClient.top) - trayNotifySize.cy) / 2;
            if (g_TaskbarSettings.UseCompactTrayIcons())
                ptPager.y += ContentMargin.cyTopHeight;
        }
        else
        {
            ptPager.x = ((rcClient.right - rcClient.left) - trayNotifySize.cx) / 2;
            if (g_TaskbarSettings.UseCompactTrayIcons())
                ptPager.x += ContentMargin.cxLeftWidth;
            ptPager.y = ContentMargin.cyTopHeight + TRAY_NOTIFY_WND_SPACING_Y;
        }

        ::SetWindowPos(m_hwndPager,
            NULL,
            ptPager.x,
            ptPager.y,
            trayNotifySize.cx,
            trayNotifySize.cy,
            swpFlags);

        if (prcClient != NULL)
        {
            prcClient->left = rcClient.left - ContentMargin.cxLeftWidth;
            prcClient->top = rcClient.top - ContentMargin.cyTopHeight;
            prcClient->right = rcClient.right + ContentMargin.cxRightWidth;
            prcClient->bottom = rcClient.bottom + ContentMargin.cyBottomHeight;
        }
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HDC hdc = (HDC) wParam;

        if (!TrayTheme)
        {
            bHandled = FALSE;
            return 0;
        }

        RECT rect;
        GetClientRect(&rect);
        if (m_bModern)
        {
            DrawThemeParentBackground(m_hWnd, hdc, &rect);
            return TRUE;
        }

        if (IsThemeBackgroundPartiallyTransparent(TrayTheme, TNP_BACKGROUND, 0))
            DrawThemeParentBackground(m_hWnd, hdc, &rect);

        DrawThemeBackground(TrayTheme, hdc, TNP_BACKGROUND, 0, &rect, 0);

        return TRUE;
    }

    LRESULT OnGetIconAnchor(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT *ppt = (POINT *)lParam;
        RECT rc;

        if (!ppt)
            return FALSE;
        if (m_bChevron && m_Chevron.IsWindowVisible() && m_Chevron.GetWindowRect(&rc))
        {
            ppt->x = (rc.left + rc.right) / 2;
            ppt->y = (rc.top + rc.bottom) / 2;
            return TRUE;
        }
        GetWindowRect(&rc);
        ppt->x = (rc.left + rc.right) / 2;
        ppt->y = (rc.top + rc.bottom) / 2;
        return TRUE;
    }

    LRESULT OnIconsChanged(INT uCode, LPNMHDR hdr, BOOL& bHandled)
    {
        if (!m_bModern)
            return 0;
        if ((GetOverflowCount() != 0) != m_bChevron)
        {
            NMHDR Realign = { m_hWnd, 0, NTNWM_REALIGN };

            GetParent().SendMessage(WM_NOTIFY, 0, (LPARAM)&Realign);
        }
        m_Chevron.Invalidate(FALSE);
        TrayOverflow_Refresh();
        return 0;
    }

    LRESULT OnGetMinimumSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        BOOL Horizontal = (BOOL) wParam;

        if (Horizontal != IsHorizontal)
            IsHorizontal = Horizontal;

        SetWindowTheme(m_hWnd,
                       IsHorizontal ? L"TrayNotifyHoriz" : L"TrayNotifyVert",
                       NULL);
        m_ShowDesktopButton.m_bHorizontal = Horizontal;

        return (LRESULT)GetMinimumSize((PSIZE)lParam);
    }

    LRESULT OnGetShowDesktopButton(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (wParam == NULL)
            return 0;

        CTrayShowDesktopButton** ptr = (CTrayShowDesktopButton**)wParam;
        if (!m_ShowDesktopButton)
        {
            *ptr = NULL;
            return 0;
        }

        *ptr = &m_ShowDesktopButton;
        bHandled = TRUE;
        return 0;
    }

    LRESULT OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        SIZE clientSize;

        clientSize.cx = LOWORD(lParam);
        clientSize.cy = HIWORD(lParam);

        Size(&clientSize);

        return TRUE;
    }

    LRESULT OnNcHitTest(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt;
        pt.x = GET_X_LPARAM(lParam);
        pt.y = GET_Y_LPARAM(lParam);

        if (m_ShowDesktopButton && m_ShowDesktopButton.PtInButton(&pt))
            return HTCLIENT;

        return HTTRANSPARENT;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt;
        ::GetCursorPos(&pt);

        if (m_ShowDesktopButton && m_ShowDesktopButton.PtInButton(&pt))
            m_ShowDesktopButton.StartHovering();

        return TRUE;
    }

    LRESULT OnCtxMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        bHandled = TRUE;

        if (reinterpret_cast<HWND>(wParam) == m_hwndClock)
            return GetParent().SendMessage(uMsg, wParam, lParam);
        else
            return 0;
    }

    LRESULT OnClockMessage(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return SendMessageW(m_hwndClock, uMsg, wParam, lParam);
    }

    LRESULT OnTaskbarSettingsChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        TaskbarSettings* newSettings = (TaskbarSettings*)lParam;

        /* Toggle show desktop button */
        if (newSettings->bShowDesktopButton != g_TaskbarSettings.bShowDesktopButton)
        {
            g_TaskbarSettings.bShowDesktopButton = newSettings->bShowDesktopButton;
            ::ShowWindow(m_hwndShowDesktop, g_TaskbarSettings.bShowDesktopButton ? SW_SHOW : SW_HIDE);

            /* Ask the parent to resize */
            NMHDR nmh = {m_hWnd, 0, NTNWM_REALIGN};
            SendMessage(WM_NOTIFY, 0, (LPARAM) &nmh);
        }

        g_TaskbarSettings.bHideInactiveIcons = newSettings->bHideInactiveIcons;

        return OnClockMessage(uMsg, wParam, lParam, bHandled);
    }

    LRESULT OnPagerMessage(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return SendMessageW(m_hwndPager, uMsg, wParam, lParam);
    }

    LRESULT OnRealign(INT uCode, LPNMHDR hdr, BOOL& bHandled)
    {
        hdr->hwndFrom = m_hWnd;
        return GetParent().SendMessage(WM_NOTIFY, 0, (LPARAM)hdr);
    }

    // *** IOleWindow methods ***

    STDMETHODIMP
    GetWindow(HWND* phwnd) override
    {
        if (!phwnd)
            return E_INVALIDARG;
        *phwnd = m_hWnd;
        return S_OK;
    }

    STDMETHODIMP
    ContextSensitiveHelp(BOOL fEnterMode) override
    {
        return E_NOTIMPL;
    }

    HRESULT Initialize(IN HWND hwndParent)
    {
        const DWORD dwStyle = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
        Create(hwndParent, 0, NULL, dwStyle, WS_EX_STATICEDGE);
        return m_hWnd ? S_OK : E_FAIL;
    }

    DECLARE_NOT_AGGREGATABLE(CTrayNotifyWnd)

    DECLARE_PROTECT_FINAL_CONSTRUCT()
    BEGIN_COM_MAP(CTrayNotifyWnd)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IOleWindow)
    END_COM_MAP()

    DECLARE_WND_CLASS_EX(szTrayNotifyWndClass, CS_DBLCLKS, COLOR_3DFACE)

    BEGIN_MSG_MAP(CTrayNotifyWnd)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_THEMECHANGED, OnThemeChanged)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_NCHITTEST, OnNcHitTest)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_NCMOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnCtxMenu)
        MESSAGE_HANDLER(WM_NCLBUTTONDBLCLK, OnClockMessage)
        MESSAGE_HANDLER(WM_SETFONT, OnClockMessage)
        MESSAGE_HANDLER(WM_TIMECHANGE, OnClockMessage)
        MESSAGE_HANDLER(WM_SETTINGCHANGE, OnPagerMessage)
        MESSAGE_HANDLER(WM_COPYDATA, OnPagerMessage)
        MESSAGE_HANDLER(TWM_SETTINGSCHANGED, OnTaskbarSettingsChanged)
        NOTIFY_CODE_HANDLER(NTNWM_REALIGN, OnRealign)
        NOTIFY_CODE_HANDLER(NTNWM_ICONSCHANGED, OnIconsChanged)
        MESSAGE_HANDLER(TNWM_GETMINIMUMSIZE, OnGetMinimumSize)
        MESSAGE_HANDLER(TNWM_GETICONANCHOR, OnGetIconAnchor)
        MESSAGE_HANDLER(TNWM_GETSHOWDESKTOPBUTTON, OnGetShowDesktopButton)
    END_MSG_MAP()
};

HRESULT CTrayNotifyWnd_CreateInstance(HWND hwndParent, REFIID riid, void **ppv)
{
    return ShellObjectCreatorInit<CTrayNotifyWnd>(hwndParent, riid, ppv);
}
