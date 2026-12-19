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

/*
 * TrayClockWnd
 */

const struct
{
    BOOL IsTime;
    DWORD dwFormatFlags;
    LPCWSTR lpFormat;
} ClockWndFormats[] = {
    { TRUE, 0, NULL },
    { FALSE, 0, L"dddd" },
    { FALSE, DATE_SHORTDATE, NULL }
};
const UINT ClockWndFormatsCount = _ARRAYSIZE(ClockWndFormats);

#define CLOCKWND_FORMAT_COUNT ClockWndFormatsCount
#define CLOCKWND_FORMAT_TIME 0
#define CLOCKWND_FORMAT_DAY  1
#define CLOCKWND_FORMAT_DATE 2

static const WCHAR szTrayClockWndClass[] = L"TrayClockWClass";

class CTrayClockWnd :
    public CComCoClass<CTrayClockWnd>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CWindowImpl < CTrayClockWnd, CWindow, CControlWinTraits >,
    public IOleWindow
{
    HFONT hFont;
    HFONT hThemedFont;
    COLORREF textColor;
    RECT rcText;
    SYSTEMTIME LocalTime;
    CTooltips m_tooltip;

    union
    {
        DWORD dwFlags;
        struct
        {
            DWORD IsTimerEnabled : 1;
            DWORD IsInitTimerEnabled : 1;
            DWORD LinesMeasured : 1;
            DWORD IsHorizontal : 1;
        };
    };
    DWORD LineSpacing;
    SIZE CurrentSize;
    BOOL m_bModern;
    BOOL m_bFlat;
    BOOL m_bOverBell;
    HBITMAP m_hbmShadow;
    INT m_ShadowPad;
    BOOL m_bHot;
    BOOL m_bPressed;
    BOOL m_bTracking;
    WORD VisibleLines;
    SIZE LineSizes[CLOCKWND_FORMAT_COUNT];
    WCHAR szLines[CLOCKWND_FORMAT_COUNT][48];

public:
    CTrayClockWnd();
    virtual ~CTrayClockWnd();

private:
    LRESULT OnThemeChanged();
    LRESULT OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);

    BOOL MeasureLines();
    WORD GetMinimumSize(IN BOOL Horizontal, IN OUT PSIZE pSize);
    VOID UpdateWnd();
    VOID Update();
    UINT CalculateDueTime();
    BOOL ResetTime();
    VOID CalibrateTimer();
    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    VOID SetFont(IN HFONT hNewFont, IN BOOL bRedraw);
    HFONT GetClockFont();
    LRESULT DrawBackground(HDC hdc);
    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnTimeChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnGetMinimumSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnContextMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnSetFont(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnTaskbarSettingsChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnLButtonDblClick(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    VOID PaintLine(IN HDC hDC, IN OUT RECT *rcClient, IN UINT LineNumber, IN UINT szLinesIndex);
    VOID PaintModern(IN HDC hDC);
    PULONG BuildTextLayer(IN const RECT *prcClient, IN ULONG Opacity, IN ULONG Level, OUT HBITMAP *phbm);
    VOID DropTextShadow();
    LRESULT OnDrawTextShadow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    VOID UpdateTooltip();
    DWORD GetLineSpacing() { return m_bModern ? 0 : LineSpacing; }
    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnCaptureChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);
    LRESULT OnNotificationsChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled);

public:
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

    DECLARE_NOT_AGGREGATABLE(CTrayClockWnd)

    DECLARE_PROTECT_FINAL_CONSTRUCT()
    BEGIN_COM_MAP(CTrayClockWnd)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IOleWindow)
    END_COM_MAP()

    DECLARE_WND_CLASS_EX(szTrayClockWndClass, CS_DBLCLKS, COLOR_3DFACE)

    BEGIN_MSG_MAP(CTrayClockWnd)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPaint)
        MESSAGE_HANDLER(WM_THEMECHANGED, OnThemeChanged)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_TIMECHANGE, OnTimeChange)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        MESSAGE_HANDLER(WM_SETFONT, OnSetFont)
        MESSAGE_HANDLER(TNWM_GETMINIMUMSIZE, OnGetMinimumSize)
        MESSAGE_HANDLER(TWM_SETTINGSCHANGED, OnTaskbarSettingsChanged)
        MESSAGE_HANDLER(WM_LBUTTONDBLCLK, OnLButtonDblClick)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
        MESSAGE_HANDLER(TCWM_NOTIFICATIONSCHANGED, OnNotificationsChanged)
        MESSAGE_HANDLER(TNWM_DRAWTEXTSHADOW, OnDrawTextShadow)
    END_MSG_MAP()

    HRESULT Initialize(IN HWND hWndParent);
};

#define ID_TRAYCLOCK_TIMER  0
#define ID_TRAYCLOCK_TIMER_INIT 1

#define TRAY_CLOCK_WND_SPACING_X    ShellScaleForDpi(5)
#define TRAY_CLOCK_WND_SPACING_Y    ShellScaleForDpi(0)
#define TRAY_CLOCK_MODERN_PAD       ShellScaleForDpi(8)
#define TRAY_CLOCK_MODERN_BELL      ShellScaleForDpi(16)
#define TRAY_CLOCK_FLAT_BELL        ShellScaleForDpi(SHELL_FLAT_TRAY_BUTTON)
#define TRAY_CLOCK_FLAT_GAP         ShellScaleForDpi(SHELL_PANEL_TRAY_GAP)
#define TRAY_CLOCK_PANEL_PAD        ShellScaleForDpi(SHELL_PANEL_TRAY_PAD)

CTrayClockWnd::CTrayClockWnd() :
        hFont(NULL),
        hThemedFont(NULL),
        textColor(0),
        dwFlags(0),
        LineSpacing(0),
        m_bModern(FALSE),
        m_bFlat(FALSE),
        m_bOverBell(FALSE),
        m_hbmShadow(NULL),
        m_ShadowPad(0),
        m_bHot(FALSE),
        m_bPressed(FALSE),
        m_bTracking(FALSE),
        VisibleLines(0)
{
    ZeroMemory(&rcText, sizeof(rcText));
    ZeroMemory(&LocalTime, sizeof(LocalTime));
    ZeroMemory(&CurrentSize, sizeof(CurrentSize));
    ZeroMemory(LineSizes, sizeof(LineSizes));
    ZeroMemory(szLines, sizeof(szLines));
}

CTrayClockWnd::~CTrayClockWnd()
{
    if (hThemedFont)
        DeleteObject(hThemedFont);
    DropTextShadow();
}

VOID CTrayClockWnd::DropTextShadow()
{
    if (m_hbmShadow)
        DeleteObject(m_hbmShadow);
    m_hbmShadow = NULL;
    m_ShadowPad = 0;
}

PULONG CTrayClockWnd::BuildTextLayer(IN const RECT *prcClient, IN ULONG Opacity, IN ULONG Level, OUT HBITMAP *phbm)
{
    BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER), prcClient->right, -prcClient->bottom, 1, 32, BI_RGB } };
    UINT Lines[2], cLines = 0, i;
    PULONG pText = NULL;
    HDC hdcText;
    HGDIOBJ hbmOld, hFontOld;
    INT xRight = ShellTrayOnPanel(m_hWnd) ? prcClient->right - TRAY_CLOCK_PANEL_PAD
                 : m_bFlat ? prcClient->right - TRAY_CLOCK_FLAT_BELL - TRAY_CLOCK_FLAT_GAP - TRAY_CLOCK_MODERN_PAD
                           : prcClient->right - 2 * TRAY_CLOCK_MODERN_PAD - TRAY_CLOCK_MODERN_BELL;
    INT y = (prcClient->bottom - CurrentSize.cy) / 2;

    *phbm = NULL;
    if (prcClient->right <= 0 || prcClient->bottom <= 0)
        return NULL;
    hdcText = CreateCompatibleDC(NULL);
    *phbm = hdcText ? CreateDIBSection(hdcText, &bmi, DIB_RGB_COLORS, (PVOID *)&pText, NULL, 0) : NULL;
    if (!*phbm || !pText)
    {
        if (*phbm)
            DeleteObject(*phbm);
        if (hdcText)
            DeleteDC(hdcText);
        *phbm = NULL;
        return NULL;
    }
    Lines[cLines++] = CLOCKWND_FORMAT_TIME;
    if (VisibleLines > 1)
        Lines[cLines++] = CLOCKWND_FORMAT_DATE;
    hbmOld = SelectObject(hdcText, *phbm);
    SetBkMode(hdcText, TRANSPARENT);
    ::SetTextColor(hdcText, RGB(255, 255, 255));
    hFontOld = SelectObject(hdcText, GetClockFont());
    for (i = 0; i < cLines; i++)
    {
        UINT Line = Lines[i];

        if (LineSizes[Line].cx == 0)
            continue;
        TextOut(hdcText, xRight - LineSizes[Line].cx, y, szLines[Line], wcslen(szLines[Line]));
        y += LineSizes[Line].cy + GetLineSpacing();
    }
    SelectObject(hdcText, hFontOld);
    SelectObject(hdcText, hbmOld);
    DeleteDC(hdcText);
    GdiFlush();
    for (i = 0; i < (UINT)(prcClient->right * prcClient->bottom); i++)
    {
        ULONG Cover = max((pText[i] >> 16) & 0xFF, max((pText[i] >> 8) & 0xFF, pText[i] & 0xFF));
        ULONG Alpha = Cover * Opacity / 255, Ink = Level * Alpha / 255;

        pText[i] = (Alpha << 24) | (Ink << 16) | (Ink << 8) | Ink;
    }
    return pText;
}

LRESULT CTrayClockWnd::OnDrawTextShadow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    const POINT *ppt = (const POINT *)lParam;
    RECT rcClient;

    if (!wParam || !ppt || !m_bModern || !LinesMeasured || !ShellTrayOnWallpaper(m_hWnd) || !GetClientRect(&rcClient))
        return FALSE;
    if (!m_hbmShadow)
    {
        HBITMAP hbmText;
        PULONG pText = BuildTextLayer(&rcClient, 0xF5, 255, &hbmText);

        if (pText)
            m_hbmShadow = ShellRenderTextShadow(pText, rcClient.right, rcClient.bottom, &m_ShadowPad);
        if (hbmText)
            DeleteObject(hbmText);
    }
    ShellBlendShadow((HDC)wParam, ppt->x, ppt->y, m_hbmShadow, m_ShadowPad);
    return m_hbmShadow != NULL;
}

LRESULT CTrayClockWnd::OnThemeChanged()
{
    LOGFONTW clockFont;
    HTHEME clockTheme;
    HFONT hFont;

    clockTheme = OpenThemeData(m_hWnd, L"Clock");

    if (clockTheme)
    {
        GetThemeFont(clockTheme, NULL, CLP_TIME, 0, TMT_FONT, &clockFont);

        clockFont.lfQuality = ANTIALIASED_QUALITY;
        hFont = CreateFontIndirectW(&clockFont);

        GetThemeColor(clockTheme, CLP_TIME, 0, TMT_TEXTCOLOR, &textColor);
        if (ShellTaskbarIsLight())
            textColor = RGB(25, 25, 25);

        if (this->hFont != NULL)
            DeleteObject(this->hFont);

        SetFont(hFont, FALSE);

        CloseThemeData(clockTheme);
    }

    return TRUE;
}

LRESULT CTrayClockWnd::OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    LRESULT Result = OnThemeChanged();

    DropTextShadow();

    Invalidate(TRUE);
    return Result;
}

BOOL CTrayClockWnd::MeasureLines()
{
    HDC hDC;
    HFONT hPrevFont = NULL;
    UINT c, i;
    BOOL bRet = TRUE;

    if (IsThemeActive())
        szLines[CLOCKWND_FORMAT_DAY][0] = L'\0';

    hDC = GetDC();
    if (hDC != NULL)
    {
        if (hFont)
            hPrevFont = (HFONT) SelectObject(hDC, GetClockFont());

        for (i = 0; i < CLOCKWND_FORMAT_COUNT && bRet; i++)
        {
            if (szLines[i][0] != L'\0' &&
                !GetTextExtentPointW(hDC, szLines[i], wcslen(szLines[i]),
                                        &LineSizes[i]))
            {
                bRet = FALSE;
                break;
            }
        }

        if (hFont)
            SelectObject(hDC, hPrevFont);

        ReleaseDC(hDC);

        if (bRet)
        {
            LineSpacing = 0;

            /* calculate the line spacing */
            for (i = 0, c = 0; i < CLOCKWND_FORMAT_COUNT; i++)
            {
                if (LineSizes[i].cx > 0)
                {
                    LineSpacing += LineSizes[i].cy;
                    c++;
                }
            }

            if (c > 0)
            {
                /* We want a spacing of 1/2 line */
                LineSpacing = (LineSpacing / c) / 2;
            }

            if (IsThemeActive() && LineSpacing > (DWORD)ShellScaleForDpi(2))
                LineSpacing = ShellScaleForDpi(2);

            return TRUE;
        }
    }

    return FALSE;
}

WORD CTrayClockWnd::GetMinimumSize(IN BOOL Horizontal, IN OUT PSIZE pSize)
{
    WORD iLinesVisible = 0;
    UINT i;
    SIZE szMax = { 0, 0 };

    if (!LinesMeasured)
        LinesMeasured = MeasureLines();

    if (!LinesMeasured)
        return 0;

    /* Prevents the date from being cut off when the day of the week is shorter than the date. */
    if (VisibleLines > 1 && g_TaskbarSettings.bPreferDate)
        szMax.cx = LineSizes[CLOCKWND_FORMAT_DATE].cx;

    for (i = 0; i < CLOCKWND_FORMAT_COUNT; i++)
    {
        if (LineSizes[i].cx != 0)
        {
            if (iLinesVisible > 0)
            {
                if (Horizontal)
                {
                    if (szMax.cy + LineSizes[i].cy + (LONG) GetLineSpacing() >
                        pSize->cy - (2 * TRAY_CLOCK_WND_SPACING_Y))
                    {
                        break;
                    }
                }
                else
                {
                    if (LineSizes[i].cx > pSize->cx - (2 * TRAY_CLOCK_WND_SPACING_X))
                        break;
                }

                /* Add line spacing */
                szMax.cy += GetLineSpacing();
            }

            iLinesVisible++;

            /* Increase maximum rectangle */
            szMax.cy += LineSizes[i].cy;
            if (LineSizes[i].cx > szMax.cx)
                szMax.cx = LineSizes[i].cx;
        }
    }

    if (m_bModern && ShellTrayOnPanel(m_hWnd))
        szMax.cx += 2 * TRAY_CLOCK_PANEL_PAD;
    else if (m_bModern && m_bFlat)
        szMax.cx += 2 * TRAY_CLOCK_MODERN_PAD + TRAY_CLOCK_FLAT_GAP + TRAY_CLOCK_FLAT_BELL;
    else if (m_bModern)
        szMax.cx += 3 * TRAY_CLOCK_MODERN_PAD + TRAY_CLOCK_MODERN_BELL;
    else
        szMax.cx += 2 * TRAY_CLOCK_WND_SPACING_X;
    szMax.cy += 2 * TRAY_CLOCK_WND_SPACING_Y;

    *pSize = szMax;

    return iLinesVisible;
}

VOID CTrayClockWnd::UpdateWnd()
{
    SIZE szPrevCurrent;
    UINT BufSize, i;
    INT iRet;
    RECT rcClient;

    ZeroMemory(LineSizes, sizeof(LineSizes));

    szPrevCurrent = CurrentSize;

    for (i = 0; i < CLOCKWND_FORMAT_COUNT; i++)
    {
        szLines[i][0] = L'\0';
        BufSize = _countof(szLines[0]);

        if (ClockWndFormats[i].IsTime)
        {
            iRet = GetTimeFormat(LOCALE_USER_DEFAULT,
                g_TaskbarSettings.bShowSeconds ? ClockWndFormats[i].dwFormatFlags : TIME_NOSECONDS,
                &LocalTime,
                ClockWndFormats[i].lpFormat,
                szLines[i],
                BufSize);
        }
        else
        {
            iRet = GetDateFormat(LOCALE_USER_DEFAULT,
                ClockWndFormats[i].dwFormatFlags,
                &LocalTime,
                ClockWndFormats[i].lpFormat,
                szLines[i],
                BufSize);
        }

        if (iRet != 0 && i == 0)
        {
            /* Set the window text to the time only */
            SetWindowText(szLines[i]);
        }
    }

    LinesMeasured = MeasureLines();

    if (LinesMeasured &&
        GetClientRect(&rcClient))
    {
        SIZE szWnd;

        szWnd.cx = rcClient.right;
        szWnd.cy = rcClient.bottom;

        VisibleLines = GetMinimumSize(IsHorizontal, &szWnd);
        CurrentSize = szWnd;
    }

    DropTextShadow();
    if (IsWindowVisible())
    {
        InvalidateRect(NULL, TRUE);
        if (ShellTrayOnWallpaper(m_hWnd))
        {
            HWND hwndRoot = GetAncestor(m_hWnd, GA_ROOT);
            RECT rcSpread;

            GetWindowRect(&rcSpread);
            ::MapWindowPoints(NULL, hwndRoot, (LPPOINT)&rcSpread, 2);
            InflateRect(&rcSpread, ShellScaleForDpi(SHELL_TEXT_SHADOW_SPREAD), ShellScaleForDpi(SHELL_TEXT_SHADOW_SPREAD));
            ::RedrawWindow(hwndRoot, &rcSpread, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
        }

        if (szPrevCurrent.cx != CurrentSize.cx ||
            szPrevCurrent.cy != CurrentSize.cy)
        {
            /* Ask the parent to resize */
            NMHDR nmh = {GetParent(), 0, NTNWM_REALIGN};
            GetParent().SendMessage(WM_NOTIFY, 0, (LPARAM) &nmh);
        }
    }

    UpdateTooltip();
}

VOID CTrayClockWnd::UpdateTooltip()
{
    UINT cUnread = TrayNotifications_GetUnread();

    if (m_bModern && cUnread)
    {
        WCHAR szFormat[64], szTip[80];
        UINT nId = (cUnread == 1) ? IDS_TRAYCLOCK_NEWNOTIFICATION : IDS_TRAYCLOCK_NEWNOTIFICATIONS;

        if (!LoadStringW(hExplorerInstance, nId, szFormat, _countof(szFormat)))
        {
            StringCchCopyW(szFormat, _countof(szFormat),
                           (cUnread == 1) ? L"%u new notification" : L"%u new notifications");
        }
        StringCchPrintfW(szTip, _countof(szTip), szFormat, cUnread);
        m_tooltip.UpdateTipText(m_hWnd, reinterpret_cast<UINT_PTR>(m_hWnd), szTip);
        return;
    }

    int iDateLength = GetDateFormat(LOCALE_USER_DEFAULT,
                                          DATE_LONGDATE,
                                          &LocalTime,
                                          NULL,
                                          NULL,
                                          0);
    if (iDateLength <= 0)
    {
        return;
    }

    WCHAR* szDate = new WCHAR[iDateLength];
    if (GetDateFormat(LOCALE_USER_DEFAULT,
                      DATE_LONGDATE,
                      &LocalTime,
                      NULL,
                      szDate,
                      iDateLength) > 0)
    {
        m_tooltip.UpdateTipText(m_hWnd,
                                reinterpret_cast<UINT_PTR>(m_hWnd),
                                szDate);
    }
    delete[] szDate;
}

VOID CTrayClockWnd::Update()
{
    GetLocalTime(&LocalTime);
    UpdateWnd();
}

UINT CTrayClockWnd::CalculateDueTime()
{
    UINT uiDueTime;

    GetLocalTime(&LocalTime);
    uiDueTime = 1000 - (UINT) LocalTime.wMilliseconds;
    if (!g_TaskbarSettings.bShowSeconds)
        uiDueTime += (59 - (UINT) LocalTime.wSecond) * 1000;

    return uiDueTime;
}

BOOL CTrayClockWnd::ResetTime()
{
    UINT uiDueTime;
    BOOL Ret;

    /* Disable all timers */
    if (IsTimerEnabled)
    {
        KillTimer(ID_TRAYCLOCK_TIMER);
        IsTimerEnabled = FALSE;
    }
    else if (IsInitTimerEnabled)
    {
        KillTimer(ID_TRAYCLOCK_TIMER_INIT);
    }

    uiDueTime = CalculateDueTime();

    /* Set the new timer */
    Ret = SetTimer(ID_TRAYCLOCK_TIMER_INIT, uiDueTime, NULL) != 0;
    IsInitTimerEnabled = Ret;

    return Ret;
}

VOID CTrayClockWnd::CalibrateTimer()
{
    UINT uiDueTime;
    BOOL Ret;
    UINT uiWait1, uiWait2;

    /* Kill the initialization timer */
    KillTimer(ID_TRAYCLOCK_TIMER_INIT);
    IsInitTimerEnabled = FALSE;

    uiDueTime = CalculateDueTime();

    if (g_TaskbarSettings.bShowSeconds)
    {
        uiWait1 = 1000 - 200;
        uiWait2 = 1000;
    }
    else
    {
        uiWait1 = 60 * 1000 - 200;
        uiWait2 = 60 * 1000;
    }

    if (uiDueTime > uiWait1)
    {
        /* The update of the clock will be up to 200 ms late, but that's
            acceptable. We're going to setup a timer that fires depending
            uiWait2. */
        Ret = SetTimer(ID_TRAYCLOCK_TIMER, uiWait2, NULL) != 0;
        IsTimerEnabled = Ret;
    }
    else
    {
        /* Recalibrate the timer and recalculate again when the current
            minute/second ends. */
        ResetTime();
    }

    /* Update the time */
    Update();
}

LRESULT CTrayClockWnd::OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    TrayNotifications_SetSink(NULL);

    /* Disable all timers */
    if (IsTimerEnabled)
    {
        KillTimer(ID_TRAYCLOCK_TIMER);
    }
    else if (IsInitTimerEnabled)
    {
        KillTimer(ID_TRAYCLOCK_TIMER_INIT);
    }

    return TRUE;
}

LRESULT CTrayClockWnd::OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    RECT rcClient;
    HFONT hPrevFont;
    INT iPrevBkMode;
    UINT i, line;
    PAINTSTRUCT ps;
    HDC hDC = (HDC) wParam;

    if (wParam == 0)
        hDC = BeginPaint(&ps);

    if (hDC == NULL)
        return FALSE;

    if (m_bModern && LinesMeasured)
    {
        PaintModern(hDC);
        if (wParam == 0)
            EndPaint(&ps);
        return TRUE;
    }

    if (LinesMeasured &&
        GetClientRect(&rcClient))
    {
        iPrevBkMode = SetBkMode(hDC, TRANSPARENT);

        if (!IsAppThemed())
            textColor = ::GetSysColor(COLOR_BTNTEXT);

        ::SetTextColor(hDC, textColor);

        hPrevFont = (HFONT) SelectObject(hDC, GetClockFont());

        rcClient.top = (rcClient.bottom - CurrentSize.cy) / 2;
        rcClient.bottom = rcClient.top + CurrentSize.cy;

        if (VisibleLines == 2)
        {
            /* Display either time and weekday (by default), or time and date (opt-in) */
            UINT SecondLine = (g_TaskbarSettings.bPreferDate || IsThemeActive())
                              ? CLOCKWND_FORMAT_DATE : CLOCKWND_FORMAT_DAY;
            PaintLine(hDC, &rcClient, 0, CLOCKWND_FORMAT_TIME);
            PaintLine(hDC, &rcClient, SecondLine, SecondLine);
        }
        else
        {
            for (i = 0, line = 0;
                 i < CLOCKWND_FORMAT_COUNT && line < VisibleLines;
                 i++)
            {
                PaintLine(hDC, &rcClient, i, i);
                line++;
            }
        }

        SelectObject(hDC, hPrevFont);

        SetBkMode(hDC, iPrevBkMode);
    }

    if (wParam == 0)
        EndPaint(&ps);

    return TRUE;
}

VOID CTrayClockWnd::PaintLine(IN HDC hDC, IN OUT RECT *rcClient, IN UINT LineNumber, IN UINT szLinesIndex)
{
    if (LineSizes[LineNumber].cx == 0)
        return;

    INT HShift = ((IsHorizontal && (VisibleLines <= 1 ||
                   g_TaskbarSettings.UseCompactTrayIcons())) ? 0 : TRAY_CLOCK_WND_SPACING_X);

    TextOut(hDC,
            ((rcClient->right - LineSizes[szLinesIndex].cx) / 2) + HShift,
            rcClient->top + TRAY_CLOCK_WND_SPACING_Y,
            szLines[szLinesIndex],
            wcslen(szLines[szLinesIndex]));

    rcClient->top += LineSizes[LineNumber].cy + GetLineSpacing();
}

VOID CTrayClockWnd::PaintModern(IN HDC hDC)
{
    RECT rcClient, rcPill, rcBell;
    HDC hdcMem;
    HBITMAP hbm, hbmText = NULL;
    HGDIOBJ hbmOld, hFontOld;
    INT iState = 0, xRight, y;
    UINT Lines[2], cLines = 0, i;
    PULONG pText = NULL;

    GetClientRect(&rcClient);
    hdcMem = CreateCompatibleDC(hDC);
    hbm = hdcMem ? CreateCompatibleBitmap(hDC, rcClient.right, rcClient.bottom) : NULL;
    if (!hbm)
    {
        if (hdcMem)
            DeleteDC(hdcMem);
        return;
    }
    hbmOld = SelectObject(hdcMem, hbm);
    DrawThemeParentBackground(m_hWnd, hdcMem, &rcClient);

    if (m_bPressed)
        iState = TRAY_PILL_PRESSED;
    else if (TrayCalendar_IsOpen())
        iState = TRAY_PILL_CHECKED;
    else if (m_bHot)
        iState = TRAY_PILL_HOT;
    ShellGetTrayPillRect(&rcClient, &rcPill);
    rcBell = rcPill;
    if (m_bFlat)
    {
        /* The time and the bell are two buttons; both show the open calendar */
        BOOL bBoth = iState == TRAY_PILL_CHECKED;

        rcBell.left = rcBell.right - TRAY_CLOCK_FLAT_BELL;
        rcPill.right = rcBell.left - TRAY_CLOCK_FLAT_GAP;
        ShellDrawTrayPill(hdcMem, &rcPill, (bBoth || !m_bOverBell) ? iState : 0);
        ShellDrawTrayPill(hdcMem, &rcBell, (bBoth || m_bOverBell) ? iState : 0);
        ShellDrawFlatTrayGlyph(hdcMem, &rcBell, TrayNotifications_GetUnread() ? L"tray-bell-unread" : L"tray-bell",
                               TrayNotifications_GetUnread() ? L"alert_badge_20_regular" : L"alert_20_regular",
                               ShellTrayIsLight(m_hWnd));
        rcBell.left = rcPill.right;
    }
    else
    {
        ShellDrawTrayPill(hdcMem, &rcPill, iState);
        rcBell.right = rcClient.right - TRAY_CLOCK_MODERN_PAD;
        rcBell.left = rcBell.right - TRAY_CLOCK_MODERN_BELL;
    }
    if (!m_bFlat && !ShellTrayOnPanel(m_hWnd))
        ShellDrawTrayGlyphEx(hdcMem, &rcBell, TrayNotifications_GetUnread() ? IDI_FLU_BELLUNREAD : IDI_FLU_BELL,
                             ShellTrayIsLight(m_hWnd), ShellTrayOnWallpaper(m_hWnd));

    Lines[cLines++] = CLOCKWND_FORMAT_TIME;
    if (VisibleLines > 1)
        Lines[cLines++] = CLOCKWND_FORMAT_DATE;

    xRight = rcBell.left - TRAY_CLOCK_MODERN_PAD;
    y = (rcClient.bottom - CurrentSize.cy) / 2;
    if (m_bFlat || ShellTrayOnPanel(m_hWnd))
    {
        BOOL bDark = !ShellTrayOnWallpaper(m_hWnd) && ShellTrayIsLight(m_hWnd);

        pText = BuildTextLayer(&rcClient, bDark ? 0xE6 : 0xF5, bDark ? 0 : 255, &hbmText);
        if (pText)
            ShellDrawTextLayer(hdcMem, 0, 0, rcClient.right, rcClient.bottom, pText, FALSE);
        if (hbmText)
            DeleteObject(hbmText);
    }
    else
    {
        SetBkMode(hdcMem, TRANSPARENT);
        ::SetTextColor(hdcMem, textColor);
        hFontOld = SelectObject(hdcMem, GetClockFont());
        for (i = 0; i < cLines; i++)
        {
            UINT Line = Lines[i];

            if (LineSizes[Line].cx == 0)
                continue;
            TextOut(hdcMem, xRight - LineSizes[Line].cx, y, szLines[Line], wcslen(szLines[Line]));
            y += LineSizes[Line].cy + GetLineSpacing();
        }
        SelectObject(hdcMem, hFontOld);
    }

    BitBlt(hDC, 0, 0, rcClient.right, rcClient.bottom, hdcMem, 0, 0, SRCCOPY);
    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
}

VOID CTrayClockWnd::SetFont(IN HFONT hNewFont, IN BOOL bRedraw)
{
    hFont = hNewFont;
    LinesMeasured = MeasureLines();
    if (bRedraw)
    {
        InvalidateRect(NULL, TRUE);
    }
}

HFONT CTrayClockWnd::GetClockFont()
{
    if (IsThemeActive())
    {
        if (!hThemedFont)
        {
            hThemedFont = CreateFontW(-ShellScaleForDpi(m_bFlat ? 13 : 12), 0, 0, 0, FW_NORMAL,
                                      FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        }
        if (hThemedFont)
            return hThemedFont;
    }
    return hFont;
}

LRESULT CTrayClockWnd::DrawBackground(HDC hdc)
{
    RECT rect;

    GetClientRect(&rect);
    DrawThemeParentBackground(m_hWnd, hdc, &rect);

    return TRUE;
}

LRESULT CTrayClockWnd::OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    HDC hdc = (HDC) wParam;

    if (m_bModern)
        return TRUE;

    if (!IsAppThemed())
    {
        bHandled = FALSE;
        return 0;
    }

    return DrawBackground(hdc);
}

LRESULT CTrayClockWnd::OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    switch (wParam)
    {
    case ID_TRAYCLOCK_TIMER:
        Update();
        break;

    case ID_TRAYCLOCK_TIMER_INIT:
        CalibrateTimer();
        break;
    }
    return TRUE;
}

LRESULT CTrayClockWnd::OnTimeChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (!GetHideClock())
        ResetTime();
    Update();
    return 0;
}

LRESULT CTrayClockWnd::OnGetMinimumSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    BOOL bModern = ((INT)wParam == TNWM_MINSIZE_MODERN);

    BOOL bFlat = bModern && ShellOnFlatBar(m_hWnd);

    IsHorizontal = (wParam != 0);
    if (bModern != m_bModern || bFlat != m_bFlat)
    {
        m_bModern = bModern;
        if (bFlat != m_bFlat)
        {
            m_bFlat = bFlat;
            if (hThemedFont)
                DeleteObject(hThemedFont);
            hThemedFont = NULL;
            LinesMeasured = MeasureLines();
        }
        UpdateTooltip();
        InvalidateRect(NULL, TRUE);
    }

    return (LRESULT) GetMinimumSize(IsHorizontal, (PSIZE) lParam) != 0;
}

LRESULT CTrayClockWnd::OnContextMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    return GetParent().SendMessage(uMsg, wParam, lParam);
}

LRESULT CTrayClockWnd::OnSetFont(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    SetFont((HFONT) wParam, (BOOL) LOWORD(lParam));
    return TRUE;
}

LRESULT CTrayClockWnd::OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    m_tooltip.Create(m_hWnd, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP);

    TOOLINFOW ti = { 0 };
    ti.cbSize = TTTOOLINFOW_V1_SIZE;
    ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    ti.hwnd = m_hWnd;
    ti.uId = reinterpret_cast<UINT_PTR>(m_hWnd);
    ti.lpszText = NULL;
    ti.lParam = NULL;

    m_tooltip.AddTool(&ti);
    TrayNotifications_SetSink(m_hWnd);

    if (!GetHideClock())
    {
        ResetTime();
    }

    /* Update the time */
    Update();

    return TRUE;
}

LRESULT CTrayClockWnd::OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    SIZE szClient;

    szClient.cx = LOWORD(lParam);
    szClient.cy = HIWORD(lParam);

    VisibleLines = GetMinimumSize(IsHorizontal, &szClient);
    CurrentSize = szClient;

    UpdateWnd();
    return TRUE;
}

LRESULT CTrayClockWnd::OnTaskbarSettingsChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    BOOL bRealign = FALSE;
    BOOL bHideClock = GetHideClock();
    TaskbarSettings* newSettings = (TaskbarSettings*)lParam;

    if (newSettings->sr.HideClock != !IsWindowVisible())
    {
        g_TaskbarSettings.sr.HideClock = newSettings->sr.HideClock;
        bHideClock = GetHideClock();
        ShowWindow(bHideClock ? SW_HIDE : SW_SHOW);
        bRealign = TRUE;

        if (bHideClock)
        {
            /* Disable all timers */
            if (IsTimerEnabled)
            {
                KillTimer(ID_TRAYCLOCK_TIMER);
                IsTimerEnabled = FALSE;
            }
            else if (IsInitTimerEnabled)
            {
                KillTimer(ID_TRAYCLOCK_TIMER_INIT);
                IsInitTimerEnabled = FALSE;
            }
        }
        else
        {
            ResetTime();
        }
    }

    if (newSettings->bShowSeconds != g_TaskbarSettings.bShowSeconds)
    {
        g_TaskbarSettings.bShowSeconds = newSettings->bShowSeconds;
        if (!bHideClock)
        {
            bRealign = TRUE;
            ResetTime();
        }
    }

    if (newSettings->bPreferDate != g_TaskbarSettings.bPreferDate)
    {
        g_TaskbarSettings.bPreferDate = newSettings->bPreferDate;
        bRealign = TRUE;
    }

    if (bRealign)
    {
        /* Ask the parent to resize */
        NMHDR nmh = {GetParent(), 0, NTNWM_REALIGN};
        GetParent().SendMessage(WM_NOTIFY, 0, (LPARAM) &nmh);
        Update();
    }
    return 0;
}

LRESULT CTrayClockWnd::OnLButtonDblClick(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (IsWindowVisible())
    {
        ShellExecuteW(m_hWnd, NULL, L"ms-settings:dateandtime", NULL, NULL, SW_NORMAL);
    }
    return TRUE;
}

LRESULT CTrayClockWnd::OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    bHandled = FALSE;
    if (!m_bModern)
        return 0;
    if (!m_bTracking)
    {
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        TrackMouseEvent(&tme);
        m_bTracking = TRUE;
    }
    BOOL bOverBell = FALSE;

    if (m_bFlat)
    {
        RECT rcClient;

        GetClientRect(&rcClient);
        bOverBell = GET_X_LPARAM(lParam) >= rcClient.right - TRAY_CLOCK_FLAT_BELL;
    }
    if (!m_bHot || bOverBell != m_bOverBell)
    {
        m_bHot = TRUE;
        m_bOverBell = bOverBell;
        InvalidateRect(NULL, FALSE);
    }
    return 0;
}

LRESULT CTrayClockWnd::OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    m_bTracking = FALSE;
    if (m_bHot)
    {
        m_bHot = FALSE;
        InvalidateRect(NULL, FALSE);
    }
    return 0;
}

LRESULT CTrayClockWnd::OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (!m_bModern)
    {
        bHandled = FALSE;
        return 0;
    }
    m_bPressed = TRUE;
    SetCapture();
    InvalidateRect(NULL, FALSE);
    return 0;
}

LRESULT CTrayClockWnd::OnCaptureChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (m_bPressed && (HWND)lParam != m_hWnd)
    {
        m_bPressed = FALSE;
        InvalidateRect(NULL, FALSE);
    }
    return 0;
}

LRESULT CTrayClockWnd::OnNotificationsChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    UpdateTooltip();
    InvalidateRect(NULL, FALSE);
    return 0;
}

LRESULT CTrayClockWnd::OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
    if (m_bPressed)
    {
        m_bPressed = FALSE;
        ReleaseCapture();
        InvalidateRect(NULL, FALSE);
    }

    m_tooltip.Pop();
    if (IsWindowVisible() && IsThemeActive())
    {
        RECT rc;
        GetWindowRect(&rc);
        TrayCalendar_Toggle(m_hWnd, &rc);
        return TRUE;
    }
    bHandled = FALSE;
    return 0;
}


HRESULT CTrayClockWnd::Initialize(IN HWND hWndParent)
{
    IsHorizontal = TRUE;

    /* Create the window. The tray window is going to move it to the correct
        position and resize it as needed. */
    DWORD dwStyle = WS_CHILD | WS_CLIPSIBLINGS;
    if (!GetHideClock())
        dwStyle |= WS_VISIBLE;

    Create(hWndParent, 0, NULL, dwStyle);
    if (!m_hWnd)
        return E_FAIL;

    SetWindowTheme(m_hWnd, L"TrayNotify", NULL);

    return S_OK;

};

HRESULT CTrayClockWnd_CreateInstance(HWND hwndParent, REFIID riid, void **ppv)
{
    return ShellObjectCreatorInit<CTrayClockWnd>(hwndParent, riid, ppv);
}
