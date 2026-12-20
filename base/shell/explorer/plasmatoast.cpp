/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Notification pop-ups laid out and placed like the Plasma notification pop-ups
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <windowsx.h>
#include <libernt/dwmframe.h>
#include "plasmapopup.h"
#include <libernt/shelltoast.h>

enum
{
    PTS_TIMER_EXPIRE = 1,
    PTS_TIMER_TICK = 2,
    PTS_TIMER_REPOSITION = 3,
    PTS_TIMER_GHOST = 4,
    PTS_TIMEOUT_MS = 5000,
    PTS_REPOSITION_MS = 250,
    PTS_SLIDE_MS = 390
};

enum PTSHIT
{
    PTSH_NONE,
    PTSH_CLOSE,
    PTSH_BODY
};

static ULONG g_PtsTransitionSeq;

static VOID
PtsTransition(HWND hWnd, const RECT &rcFrom, BYTE FromAlpha, BYTE ToAlpha)
{
    ULONG Seq = (++g_PtsTransitionSeq) & 0xFFu;

    if (!Seq)
        Seq = g_PtsTransitionSeq = 1;
    SetPropW(hWnd, DWM_PROP_TRANSITION_FROM_LT, (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(rcFrom.left, rcFrom.top));
    SetPropW(hWnd, DWM_PROP_TRANSITION_FROM_RB, (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(rcFrom.right, rcFrom.bottom));
    /* FIXME: the compositor eases with its own curve, not the critically damped springs of the Plasma slide effect */
    SetPropW(hWnd, DWM_PROP_TRANSITION,
             (HANDLE)(ULONG_PTR)DWM_TRANSITION_PACK(Seq, FromAlpha, ToAlpha, PTS_SLIDE_MS));
}

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED>
    CPlasmaToastGhostTraits;

class CPlasmaToastGhost : public CWindowImpl<CPlasmaToastGhost, CWindow, CPlasmaToastGhostTraits>
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaNotificationGhost", 0, COLOR_WINDOW)

    HBITMAP m_hbm;
    SIZE m_Size;

    CPlasmaToastGhost(HBITMAP hbm, SIZE Size) : m_hbm(hbm), m_Size(Size)
    {
    }

    ~CPlasmaToastGhost()
    {
        if (m_hbm)
            DeleteObject(m_hbm);
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (wParam == PTS_TIMER_GHOST)
            DestroyWindow();
        return 0;
    }

    VOID OnFinalMessage(HWND) override
    {
        delete this;
    }

    BEGIN_MSG_MAP(CPlasmaToastGhost)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
    END_MSG_MAP()
};

class CPlasmaToastWnd;

static CAtlArray<CPlasmaToastWnd *> g_PtsToasts;

static VOID PtsReposition(VOID);
static VOID PtsRetire(CPlasmaToastWnd *pToast, UINT uReason);

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED> CPlasmaToastTraits;

class CPlasmaToastWnd : public CWindowImpl<CPlasmaToastWnd, CWindow, CPlasmaToastTraits>, public CPlasmaPainter
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaNotificationPopup", 0, COLOR_WINDOW)

    PFN_PLASMA_TOAST_CLOSED m_pfnClosed;
    PVOID m_Context;
    PVOID m_Key;
    WCHAR m_szApp[128];
    WCHAR m_szTitle[128];
    WCHAR m_szText[1024];
    HICON m_hAppIcon;
    PCWSTR m_ImageGlyph;
    HFONT m_hNormal;
    HFONT m_hSummary;
    INT m_NormalH;
    INT m_SummaryLineH;
    LNT_FRAME_MARGINS m_Dialog;
    SIZE m_Size;
    INT m_GridTop;
    INT m_ColW;
    INT m_SummaryH;
    INT m_BodyH;
    RECT m_rcClose;
    BOOL m_bPlaced;
    BOOL m_bHover;
    BOOL m_bTracking;
    BOOL m_bRunning;
    BOOL m_bHotClose;
    PTSHIT m_Press;
    UINT m_Total;
    ULONGLONG m_T0;
    RECT m_rcSlide;

    CPlasmaToastWnd()
        : m_pfnClosed(NULL), m_Context(NULL), m_Key(NULL), m_hAppIcon(NULL), m_ImageGlyph(NULL), m_hNormal(NULL),
          m_hSummary(NULL), m_NormalH(0), m_SummaryLineH(0), m_GridTop(0), m_ColW(0), m_SummaryH(0), m_BodyH(0),
          m_bPlaced(FALSE), m_bHover(FALSE), m_bTracking(FALSE), m_bRunning(FALSE), m_bHotClose(FALSE), m_Press(PTSH_NONE),
          m_Total(PTS_TIMEOUT_MS), m_T0(0)
    {
        m_szApp[0] = m_szTitle[0] = m_szText[0] = UNICODE_NULL;
        ZeroMemory(&m_Dialog, sizeof(m_Dialog));
        ZeroMemory(&m_Size, sizeof(m_Size));
        SetRectEmpty(&m_rcClose);
        SetRectEmpty(&m_rcSlide);
    }

    ~CPlasmaToastWnd()
    {
        DeleteFonts();
        if (m_hAppIcon)
            DestroyIcon(m_hAppIcon);
    }

    VOID DeleteFonts()
    {
        if (m_hNormal)
            DeleteObject(m_hNormal);
        if (m_hSummary)
            DeleteObject(m_hSummary);
        m_hNormal = m_hSummary = NULL;
    }

    VOID CreateFonts()
    {
        LOGFONTW Base, Summary;

        DeleteFonts();
        MessageFont(&Base);
        Summary = Base;
        Summary.lfHeight = MulDiv(Base.lfHeight, 110, 100);
        Summary.lfWeight = FW_SEMIBOLD;
        m_hNormal = CreateFontIndirectW(&Base);
        m_hSummary = CreateFontIndirectW(&Summary);
        m_NormalH = LineHeight(m_hNormal);
        m_SummaryLineH = LineHeight(m_hSummary);
    }

    BOOL HasImage() const
    {
        return m_ImageGlyph != NULL;
    }

    VOID Measure()
    {
        HDC hdc = ::GetDC(NULL);
        INT Content = Sc(18) * 18, Rows = 0;

        FrameMargins(L"dialogs/background", NULL, &m_Dialog);
        m_GridTop = m_Dialog.Top - Sc(4);
        m_ColW = HasImage() ? Content - Sc(4) - Sc(48) : Content;
        m_SummaryH = WrappedHeight(hdc, m_hSummary, m_szTitle, m_ColW, 3, m_SummaryLineH);
        m_BodyH = min(WrappedHeight(hdc, m_hNormal, m_szText, m_ColW - Sc(18), 0, m_NormalH), Sc(18) * 8);
        ::ReleaseDC(NULL, hdc);
        if (m_SummaryH)
            Rows += ((m_BodyH || HasImage()) ? Sc(4) : 0) + m_SummaryH;
        if (m_BodyH)
            Rows += (m_SummaryH ? 0 : Sc(4)) + m_BodyH;
        if (HasImage())
            Rows = max(Rows, Sc(4) + Sc(48));
        m_Size.cx = Content + m_Dialog.Left + m_Dialog.Right;
        m_Size.cy = Sc(30) + Rows + m_Dialog.Top + m_Dialog.Bottom;
        SetRect(&m_rcClose, m_Dialog.Left + Content + Sc(4) - Sc(30), m_GridTop, m_Dialog.Left + Content + Sc(4),
                m_GridTop + Sc(30));
    }

    VOID Set(HLNTSTYLE Style, PFN_PLASMA_TOAST_CLOSED pfnClosed, PVOID Context, PVOID Key, PCWSTR pszApp,
             HICON hAppIcon, PCWSTR pszTitle, PCWSTR pszText, DWORD dwInfoFlags)
    {
        static const PCWSTR Glyphs[] = { NULL, L"info", L"warning", L"error_circle" };
        DWORD Icon = dwInfoFlags & NIIF_ICON_MASK;

        TakeStyle(Style);
        m_pfnClosed = pfnClosed;
        m_Context = Context;
        m_Key = Key;
        StringCchCopyW(m_szApp, _countof(m_szApp), pszApp ? pszApp : L"");
        StringCchCopyW(m_szTitle, _countof(m_szTitle), pszTitle ? pszTitle : L"");
        StringCchCopyW(m_szText, _countof(m_szText), pszText ? pszText : L"");
        if (m_hAppIcon)
            DestroyIcon(m_hAppIcon);
        m_hAppIcon = hAppIcon ? CopyIcon(hAppIcon) : NULL;
        m_ImageGlyph = Icon < _countof(Glyphs) ? Glyphs[Icon] : NULL;
        CreateFonts();
        Measure();
        SetWindowPos(NULL, 0, 0, m_Size.cx, m_Size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        ShellPlasmaBlurBehind(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, LNT_FRAME_BORDER_ALL);
        ShellPlasmaShadow(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, LNT_FRAME_BORDER_ALL);
        if (m_bRunning)
            StartTimer();
        Present();
    }

    INT BarWidth() const
    {
        ULONGLONG Elapsed;

        if (!m_bRunning || !m_Total)
            return 0;
        Elapsed = min((ULONGLONG)m_Total, GetTickCount64() - m_T0);
        return (INT)(((ULONGLONG)m_Size.cx * (m_Total - Elapsed) + m_Total / 2) / m_Total);
    }

    VOID InvalidateBar()
    {
        Present();
    }

    VOID StartTimer()
    {
        if (m_bHover || !m_Total)
            return;
        m_bRunning = TRUE;
        m_T0 = GetTickCount64();
        SetTimer(PTS_TIMER_EXPIRE, m_Total, NULL);
        SetTimer(PTS_TIMER_TICK, max(10u, m_Total / (UINT)max(1L, m_Size.cx)), NULL);
        InvalidateBar();
    }

    VOID StopTimer()
    {
        m_bRunning = FALSE;
        KillTimer(PTS_TIMER_EXPIRE);
        KillTimer(PTS_TIMER_TICK);
        InvalidateBar();
    }

    static VOID PaintContent(PVOID Context, HDC hdc)
    {
        static_cast<CPlasmaToastWnd *>(Context)->Paint(hdc);
    }

    VOID Paint(HDC hdc)
    {
        RECT rc;
        COLORREF Ink = Color(LntColorSetWindow, LntForegroundNormal);
        COLORREF HeaderInk = Color(LntColorSetHeader, LntForegroundNormal);
        HBRUSH hbr;
        INT X = m_Dialog.Left, SummaryTop = m_GridTop + Sc(30), Bar;

        SetRect(&rc, 0, m_GridTop, m_Size.cx, m_GridTop + Sc(30));
        if (HasPrefix(L"widgets/plasmoidheading", L"header"))
            DrawFrame(hdc, rc, L"widgets/plasmoidheading", L"header", LntColorSetHeader, 255, LNT_FRAME_BORDER_ALL);
        if (m_hAppIcon)
        {
            SetRect(&rc, X, m_GridTop + (Sc(30) - Sc(16)) / 2, X + Sc(16), m_GridTop + (Sc(30) - Sc(16)) / 2 + Sc(16));
            DrawHIcon(hdc, m_hAppIcon, rc);
            X += Sc(16) + Sc(4);
        }
        SetRect(&rc, X, m_GridTop, m_rcClose.left - Sc(4), m_GridTop + Sc(30));
        DrawText2(hdc, m_szApp, rc, Mix(HeaderInk, Color(LntColorSetHeader, LntBackgroundNormal), 230), m_hNormal,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_PATH_ELLIPSIS);
        DrawToolIcon(hdc, m_rcClose, L"dismiss", m_bHotClose, m_bHotClose && m_Press == PTSH_CLOSE, FALSE, Sc(22));
        if (m_SummaryH)
        {
            SummaryTop += (m_BodyH || HasImage()) ? Sc(4) : Sc(2);
            SetRect(&rc, m_Dialog.Left, SummaryTop, m_Dialog.Left + m_ColW, SummaryTop + m_SummaryH);
            DrawText2(hdc, m_szTitle, rc, Ink, m_hSummary, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS);
        }
        if (m_BodyH)
        {
            INT BodyTop = m_SummaryH ? SummaryTop + m_SummaryH : SummaryTop + Sc(4);

            SetRect(&rc, m_Dialog.Left, BodyTop, m_Dialog.Left + m_ColW - Sc(18), BodyTop + m_BodyH);
            DrawText2(hdc, m_szText, rc, Ink, m_hNormal, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL);
        }
        if (HasImage())
        {
            SetRect(&rc, m_Dialog.Left + m_ColW + Sc(4), m_GridTop + Sc(30) + Sc(4), m_Dialog.Left + m_ColW + Sc(4) + Sc(48),
                    m_GridTop + Sc(30) + Sc(4) + Sc(48));
            DrawIcon(hdc, m_ImageGlyph, rc, Ink);
        }
        Bar = BarWidth();
        if (Bar > 0)
        {
            SetRect(&rc, 0, m_GridTop + Sc(28), Bar, m_GridTop + Sc(30));
            hbr = CreateSolidBrush(Color(LntColorSetSelection, LntBackgroundNormal));
            FillRect(hdc, &rc, hbr);
            DeleteObject(hbr);
        }
    }

    HBITMAP Snapshot()
    {
        if (!m_Style || !m_Engine)
            return NULL;
        return ShellComposePlasmaDialog(m_Style, m_Size.cx, m_Size.cy, m_Dpi, LNT_FRAME_BORDER_ALL, PaintContent, this);
    }

    VOID Present()
    {
        HBITMAP hbm = Snapshot();

        if (!hbm)
            return;
        ShellPresentLayered(m_hWnd, hbm, m_Size.cx, m_Size.cy);
        DeleteObject(hbm);
    }

    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        HBITMAP hbm = Snapshot();
        HDC hdcMem;

        if (!hbm)
            return 0;
        hdcMem = CreateCompatibleDC((HDC)wParam);
        SelectObject(hdcMem, hbm);
        BitBlt((HDC)wParam, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
        DeleteDC(hdcMem);
        DeleteObject(hbm);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    PTSHIT HitTest(POINT pt)
    {
        if (PtInRect(&m_rcClose, pt))
            return PTSH_CLOSE;
        return PTSH_BODY;
    }

    BOOL PointerInside()
    {
        POINT pt;

        return GetCursorPos(&pt) && WindowFromPoint(pt) == m_hWnd;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        BOOL bHot = HitTest(pt) == PTSH_CLOSE;

        if (PointerInside())
        {
            if (!m_bTracking)
            {
                TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, m_hWnd, 0 };

                m_bTracking = TrackMouseEvent(&Track);
            }
            if (!m_bHover)
            {
                m_bHover = TRUE;
                StopTimer();
            }
        }
        if (bHot != m_bHotClose)
        {
            m_bHotClose = bHot;
            Present();
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_bTracking = FALSE;
        if (!m_bHover || PointerInside())
            return 0;
        m_bHover = FALSE;
        m_bHotClose = FALSE;
        m_Press = PTSH_NONE;
        StartTimer();
        Present();
        return 0;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        m_Press = HitTest(pt);
        m_bHotClose = m_Press == PTSH_CLOSE;
        Present();
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PTSHIT Press = m_Press;

        m_Press = PTSH_NONE;
        if (Press == PTSH_NONE || HitTest(pt) != Press)
        {
            Present();
            return 0;
        }
        PtsRetire(this, Press == PTSH_CLOSE ? PLASMA_TOAST_CLOSED : PLASMA_TOAST_CLICKED);
        return 0;
    }

    LRESULT OnMButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PtsRetire(this, PLASMA_TOAST_CLOSED);
        return 0;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        switch (wParam)
        {
            case PTS_TIMER_EXPIRE:
                PtsRetire(this, PLASMA_TOAST_TIMED_OUT);
                break;
            case PTS_TIMER_TICK:
                InvalidateBar();
                break;
            case PTS_TIMER_REPOSITION:
                KillTimer(PTS_TIMER_REPOSITION);
                PtsReposition();
                break;
        }
        return 0;
    }

    VOID OnFinalMessage(HWND) override
    {
        delete this;
    }

    VOID MoveTo(const RECT &rcTarget, const RECT &rcSlide, BOOL bVisible)
    {
        RECT rcOld;

        if (!bVisible)
        {
            if (m_bPlaced)
            {
                StopTimer();
                ShowWindow(SW_HIDE);
                m_bPlaced = FALSE;
            }
            return;
        }
        m_rcSlide = rcSlide;
        GetWindowRect(&rcOld);
        if (!m_bPlaced)
        {
            ShellClearBackdrop(m_hWnd);
            PtsTransition(m_hWnd, rcSlide, 0, 255);
            SetWindowPos(HWND_TOPMOST, rcTarget.left, rcTarget.top, m_Size.cx, m_Size.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            m_bPlaced = TRUE;
            StartTimer();
            return;
        }
        if (rcOld.left == rcTarget.left && rcOld.top == rcTarget.top)
            return;
        if (rcOld.right - rcOld.left == m_Size.cx && rcOld.bottom - rcOld.top == m_Size.cy)
            PtsTransition(m_hWnd, rcOld, 255, 255);
        SetWindowPos(NULL, rcTarget.left, rcTarget.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    VOID Retire()
    {
        RECT rcWindow;
        HBITMAP hbm;
        CPlasmaToastGhost *pGhost;

        StopTimer();
        KillTimer(PTS_TIMER_REPOSITION);
        if (m_bPlaced && IsWindowVisible() && GetWindowRect(&rcWindow) && (hbm = Snapshot()) != NULL)
        {
            pGhost = new CPlasmaToastGhost(hbm, m_Size);
            if (pGhost && pGhost->Create(NULL, rcWindow, NULL))
            {
                ShellPresentLayered(pGhost->m_hWnd, hbm, m_Size.cx, m_Size.cy);
                ShellPlasmaBlurBehind(pGhost->m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, LNT_FRAME_BORDER_ALL);
                ShellPlasmaShadow(pGhost->m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, LNT_FRAME_BORDER_ALL);
                PtsTransition(pGhost->m_hWnd, rcWindow, 255, 0);
                pGhost->SetWindowPos(HWND_TOPMOST, m_rcSlide.left, m_rcSlide.top, 0, 0,
                                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                pGhost->SetTimer(PTS_TIMER_GHOST, PTS_SLIDE_MS, NULL);
            }
            else if (pGhost)
                delete pGhost;
            else
                DeleteObject(hbm);
        }
        ::DestroyWindow(m_hWnd);
    }

    BEGIN_MSG_MAP(CPlasmaToastWnd)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_MBUTTONUP, OnMButtonUp)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
    END_MSG_MAP()
};

static VOID
PtsRemoveAt(SIZE_T Index)
{
    SIZE_T Count = g_PtsToasts.GetCount();

    for (SIZE_T i = Index; i + 1 < Count; i++)
        g_PtsToasts[i] = g_PtsToasts[i + 1];
    g_PtsToasts.SetCount(Count - 1);
}

static CPlasmaToastWnd *
PtsFind(PVOID Key)
{
    for (SIZE_T i = 0; i < g_PtsToasts.GetCount(); i++)
    {
        if (g_PtsToasts[i]->m_Key == Key)
            return g_PtsToasts[i];
    }
    return NULL;
}

static BOOL
PtsRemove(CPlasmaToastWnd *pToast)
{
    for (SIZE_T i = 0; i < g_PtsToasts.GetCount(); i++)
    {
        if (g_PtsToasts[i] == pToast)
        {
            PtsRemoveAt(i);
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
PtsScheduleReposition(VOID)
{
    if (g_PtsToasts.GetCount())
        g_PtsToasts[0]->SetTimer(PTS_TIMER_REPOSITION, PTS_REPOSITION_MS, NULL);
}

static VOID
PtsRetire(CPlasmaToastWnd *pToast, UINT uReason)
{
    PFN_PLASMA_TOAST_CLOSED pfnClosed = pToast->m_pfnClosed;
    PVOID Context = pToast->m_Context, Key = pToast->m_Key;

    if (!PtsRemove(pToast))
        return;
    pToast->Retire();
    PtsScheduleReposition();
    if (uReason && pfnClosed)
        pfnClosed(Context, Key, uReason);
}

static BOOL
PtsIsObstacle(HWND hWnd)
{
    static const PCWSTR Classes[] = { L"PlasmaSystemTray", L"PlasmaDigitalClock", L"PlasmaKickoff" };
    WCHAR szClass[64];
    DWORD Process = 0;

    if (!hWnd || !IsWindowVisible(hWnd) || !GetWindowThreadProcessId(hWnd, &Process) ||
        Process != GetCurrentProcessId() || !GetClassNameW(hWnd, szClass, _countof(szClass)))
    {
        return FALSE;
    }
    for (UINT i = 0; i < _countof(Classes); i++)
    {
        if (!lstrcmpW(szClass, Classes[i]))
            return TRUE;
    }
    return FALSE;
}

static VOID
PtsReposition(VOID)
{
    HWND hwndPanel = FindWindowW(L"Shell_TrayWnd", NULL), hwndNotify, hwndObstacle = GetForegroundWindow();
    MONITORINFO Monitor = { sizeof(Monitor) };
    POINT ptOrigin = { 0, 0 };
    RECT Area, rcPanel = { 0, 0, 0, 0 }, rcNotify, rcObstacle, rcTarget, rcSlide, rcTemp;
    UINT uEdge = ShellPlasmaPanelEdge(hwndPanel);
    BOOL bRight, bBottom, bObstacle, bVisible;
    LONG Cursor, AreaH, MonitorCenterX;
    SIZE_T Count = g_PtsToasts.GetCount(), Limit;
    INT D, S;

    if (!Count)
        return;
    D = g_PtsToasts[0]->Sc(36);
    S = g_PtsToasts[0]->Sc(18);
    if (hwndPanel && IsWindowVisible(hwndPanel))
        ::GetWindowRect(hwndPanel, &rcPanel);
    GetMonitorInfoW(hwndPanel ? MonitorFromWindow(hwndPanel, MONITOR_DEFAULTTOPRIMARY)
                              : MonitorFromPoint(ptOrigin, MONITOR_DEFAULTTOPRIMARY),
                    &Monitor);
    Area = Monitor.rcWork;
    if ((uEdge == ABE_TOP || uEdge == ABE_BOTTOM) && !IsRectEmpty(&rcPanel))
    {
        Area.left = max(Area.left, rcPanel.left);
        Area.right = min(Area.right, rcPanel.right);
    }
    hwndNotify = hwndPanel ? FindWindowExW(hwndPanel, NULL, L"TrayNotifyWnd", NULL) : NULL;
    if (!hwndNotify || !::GetWindowRect(hwndNotify, &rcNotify))
        rcNotify = IsRectEmpty(&rcPanel) ? Area : rcPanel;
    bRight = uEdge == ABE_RIGHT ||
             (uEdge != ABE_LEFT && (rcNotify.left + rcNotify.right) / 2 >= (rcPanel.left + rcPanel.right) / 2);
    bBottom = uEdge == ABE_BOTTOM ||
              (uEdge != ABE_TOP && (rcNotify.top + rcNotify.bottom) / 2 >= (Area.top + Area.bottom) / 2);
    bObstacle = PtsIsObstacle(hwndObstacle) && ::GetWindowRect(hwndObstacle, &rcObstacle);
    AreaH = Area.bottom - Area.top;
    Limit = (SIZE_T)max(1L, (AreaH + 2 * D - 1) / (2 * D));
    MonitorCenterX = (Monitor.rcMonitor.left + Monitor.rcMonitor.right) / 2;
    Cursor = bBottom ? Area.bottom - D : Area.top + D;
    for (SIZE_T i = 0; i < Count; i++)
    {
        CPlasmaToastWnd *pToast = g_PtsToasts[i];
        LONG W = pToast->m_Size.cx, H = pToast->m_Size.cy, X, Y, Dx = 0, Dy = 0;

        if (Area.right - Area.left < W)
            X = Area.left + (Area.right - Area.left - W) / 2;
        else
            X = bRight ? Area.right - D - W : Area.left + D;
        Y = bBottom ? Cursor - H : Cursor;
        SetRect(&rcTarget, X, Y, X + W, Y + H);
        if (bObstacle && IntersectRect(&rcTemp, &rcTarget, &rcObstacle))
        {
            Y = bBottom ? rcObstacle.top - H - D : rcObstacle.bottom + D;
            SetRect(&rcTarget, X, Y, X + W, Y + H);
        }
        bVisible = i < Limit &&
                   (i == 0 || (bBottom ? (double)Y > Area.top + 0.2 * AreaH : (double)(Y + H) < Area.top + 0.8 * AreaH));
        if (bBottom)
            Cursor = H > 0 ? Y - S : Y;
        else
            Cursor = Y + H + (H > 0 ? S : 0);
        if (X < MonitorCenterX && X + W > MonitorCenterX)
        {
            if (Y + H / 2 >= (Monitor.rcMonitor.top + Monitor.rcMonitor.bottom) / 2)
            {
                if (uEdge == ABE_BOTTOM && rcPanel.top >= Y + H && rcPanel.top - (Y + H) <= H)
                    Dy = rcPanel.top - (Y + H);
                else if (!(bBottom && i > 0) && Monitor.rcMonitor.bottom - (Y + H) < H)
                    Dy = H;
            }
            else
            {
                if (uEdge == ABE_TOP && Y >= rcPanel.bottom && Y - rcPanel.bottom <= H)
                    Dy = -(Y - rcPanel.bottom);
                else if (!(!bBottom && i > 0) && Y - Monitor.rcMonitor.top < H)
                    Dy = -H;
            }
        }
        else if (X + W / 2 >= MonitorCenterX)
        {
            if (uEdge == ABE_RIGHT && rcPanel.left >= X + W && rcPanel.left - (X + W) <= W)
                Dx = rcPanel.left - (X + W);
            else
                Dx = Monitor.rcMonitor.right - (X + W) < W / 2 ? W : W / 2;
        }
        else
        {
            if (uEdge == ABE_LEFT && X >= rcPanel.right && X - rcPanel.right <= W)
                Dx = -(X - rcPanel.right);
            else
                Dx = X - Monitor.rcMonitor.left < W / 2 ? -W : -W / 2;
        }
        rcSlide = rcTarget;
        OffsetRect(&rcSlide, Dx, Dy);
        pToast->MoveTo(rcTarget, rcSlide, bVisible);
    }
}

BOOL
PlasmaToast_Available(VOID)
{
    HLNTSTYLE Style = ShellOpenPlasmaDialogStyle(LNT_STYLE_TRANSLUCENT);

    if (!Style)
        return FALSE;
    ShellClosePlasmaStyle(&Style);
    return TRUE;
}

BOOL
PlasmaToast_Show(IN PFN_PLASMA_TOAST_CLOSED pfnClosed, IN PVOID Context, IN PVOID Key, IN LPCWSTR pszApp,
                 IN HICON hAppIcon, IN LPCWSTR pszTitle, IN LPCWSTR pszText, IN DWORD dwInfoFlags)
{
    HLNTSTYLE Style = ShellOpenPlasmaDialogStyle(LNT_STYLE_TRANSLUCENT);
    CPlasmaToastWnd *pToast;

    if (!Style)
        return FALSE;
    pToast = PtsFind(Key);
    if (!pToast)
    {
        pToast = new CPlasmaToastWnd();
        if (!pToast)
        {
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
        if (!pToast->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete pToast;
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
        g_PtsToasts.Add(pToast);
    }
    pToast->Set(Style, pfnClosed, Context, Key, pszApp, hAppIcon, pszTitle, pszText, dwInfoFlags);
    PtsReposition();
    return TRUE;
}

BOOL
PlasmaToast_Close(IN PVOID Key)
{
    CPlasmaToastWnd *pToast = PtsFind(Key);

    if (!pToast)
        return FALSE;
    PtsRetire(pToast, PLASMA_TOAST_RETIRED);
    return TRUE;
}

VOID
PlasmaToast_DismissAll(VOID)
{
    while (g_PtsToasts.GetCount())
        PtsRetire(g_PtsToasts[0], PLASMA_TOAST_TIMED_OUT);
}

VOID
PlasmaToast_DialogChanged(VOID)
{
    PtsScheduleReposition();
}

typedef struct _PTS_REMOTE
{
    WCHAR Key[SHELL_TOAST_KEY_LENGTH];
    HWND hwndReply;
    DWORD dwProcess;
} PTS_REMOTE;

static CAtlArray<PTS_REMOTE *> g_PtsRemote;

static PTS_REMOTE *
PtsFindRemote(PCWSTR Key, DWORD dwProcess)
{
    for (SIZE_T i = 0; i < g_PtsRemote.GetCount(); i++)
    {
        if (g_PtsRemote[i]->dwProcess == dwProcess && !wcscmp(g_PtsRemote[i]->Key, Key))
            return g_PtsRemote[i];
    }
    return NULL;
}

static BOOL
PtsIsLocalFile(PCWSTR Path)
{
    WCHAR Root[] = L"?:\\";

    if (PathGetDriveNumberW(Path) < 0 || Path[1] != L':' || Path[2] != L'\\')
        return FALSE;
    Root[0] = Path[0];
    return GetDriveTypeW(Root) != DRIVE_REMOTE;
}

static VOID
PtsForgetRemote(PTS_REMOTE *pRemote)
{
    for (SIZE_T i = 0; i < g_PtsRemote.GetCount(); i++)
    {
        if (g_PtsRemote[i] == pRemote)
        {
            for (SIZE_T j = i; j + 1 < g_PtsRemote.GetCount(); j++)
                g_PtsRemote[j] = g_PtsRemote[j + 1];
            g_PtsRemote.SetCount(g_PtsRemote.GetCount() - 1);
            break;
        }
    }
    delete pRemote;
}

static VOID
PtsRemoteClosed(PVOID Context, PVOID Key, UINT uReason)
{
    PTS_REMOTE *pRemote = static_cast<PTS_REMOTE *>(Key);
    SHELL_TOAST_KEY_DATA Result;
    COPYDATASTRUCT Data = { SHELL_TOAST_RESULT, sizeof(Result), &Result };
    HWND hwndReply = pRemote->hwndReply;

    ZeroMemory(&Result, sizeof(Result));
    StringCchCopyW(Result.Key, _countof(Result.Key), pRemote->Key);
    PtsForgetRemote(pRemote);
    Result.Outcome = uReason == PLASMA_TOAST_CLICKED  ? ShellToastActivated
                     : uReason == PLASMA_TOAST_CLOSED ? ShellToastClosed
                                                      : ShellToastTimedOut;
    SendMessageTimeoutW(hwndReply, WM_COPYDATA, (WPARAM)Context, (LPARAM)&Data, SMTO_ABORTIFHUNG, 5000, NULL);
}

static LRESULT
PtsRemoteShow(HWND hwndTray, const SHELL_TOAST_SHOW_DATA *pData)
{
    SHELL_TOAST_SHOW_DATA *pShow = new SHELL_TOAST_SHOW_DATA(*pData);
    PTS_REMOTE *pRemote;
    HWND hwndReply;
    HICON hIcon = NULL;
    DWORD dwProcess = 0;
    BOOL bNew, bShown;

    if (!pShow)
        return FALSE;
    pShow->Key[_countof(pShow->Key) - 1] = UNICODE_NULL;
    pShow->IconPath[_countof(pShow->IconPath) - 1] = UNICODE_NULL;
    pShow->App[_countof(pShow->App) - 1] = UNICODE_NULL;
    pShow->Title[_countof(pShow->Title) - 1] = UNICODE_NULL;
    pShow->Text[_countof(pShow->Text) - 1] = UNICODE_NULL;
    hwndReply = (HWND)(ULONG_PTR)pShow->Reply;
    if (!pShow->Key[0] || !GetWindowThreadProcessId(hwndReply, &dwProcess) || !PlasmaToast_Available())
    {
        delete pShow;
        return FALSE;
    }
    pRemote = PtsFindRemote(pShow->Key, dwProcess);
    bNew = pRemote == NULL;
    if (bNew)
    {
        pRemote = new PTS_REMOTE;
        if (!pRemote)
        {
            delete pShow;
            return FALSE;
        }
        StringCchCopyW(pRemote->Key, _countof(pRemote->Key), pShow->Key);
        pRemote->dwProcess = dwProcess;
        g_PtsRemote.Add(pRemote);
    }
    pRemote->hwndReply = hwndReply;
    if (PtsIsLocalFile(pShow->IconPath) && ExtractIconExW(pShow->IconPath, pShow->IconIndex, NULL, &hIcon, 1) != 1)
        hIcon = NULL;
    bShown = PlasmaToast_Show(PtsRemoteClosed, hwndTray, pRemote, pShow->App, hIcon, pShow->Title, pShow->Text, 0);
    if (hIcon)
        DestroyIcon(hIcon);
    if (!bShown && bNew)
        PtsForgetRemote(pRemote);
    delete pShow;
    return bShown;
}

LRESULT
PlasmaToast_CopyData(IN HWND hwndTray, IN HWND hwndSender, IN const COPYDATASTRUCT *pData)
{
    SHELL_TOAST_KEY_DATA Request;
    PTS_REMOTE *pRemote;
    DWORD dwProcess = 0;

    if (!pData || !pData->lpData)
        return FALSE;
    switch (pData->dwData)
    {
        case SHELL_TOAST_SHOW:
            if (pData->cbData != sizeof(SHELL_TOAST_SHOW_DATA))
                return FALSE;
            return PtsRemoteShow(hwndTray, static_cast<const SHELL_TOAST_SHOW_DATA *>(pData->lpData));
        case SHELL_TOAST_CLOSE:
            if (pData->cbData != sizeof(SHELL_TOAST_KEY_DATA))
                return FALSE;
            Request = *static_cast<const SHELL_TOAST_KEY_DATA *>(pData->lpData);
            Request.Key[_countof(Request.Key) - 1] = UNICODE_NULL;
            if (!GetWindowThreadProcessId(hwndSender, &dwProcess))
                return FALSE;
            pRemote = PtsFindRemote(Request.Key, dwProcess);
            if (pRemote)
            {
                PlasmaToast_Close(pRemote);
                PtsForgetRemote(pRemote);
            }
            return TRUE;
    }
    return FALSE;
}

VOID
PlasmaToast_Destroy(VOID)
{
    while (g_PtsToasts.GetCount())
    {
        CPlasmaToastWnd *pToast = g_PtsToasts[0];

        PtsRemoveAt(0);
        if (pToast->IsWindow())
            ::DestroyWindow(pToast->m_hWnd);
        else
            delete pToast;
    }
    while (g_PtsRemote.GetCount())
        PtsForgetRemote(g_PtsRemote[0]);
}
