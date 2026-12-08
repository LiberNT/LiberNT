/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System tray pop-up laid out like the expanded Plasma system tray, drawn from the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <windowsx.h>
#include <libernt/dwmframe.h>
#include <shellframe.h>

enum PTHIT
{
    PTH_NONE,
    PTH_CONFIGURE,
    PTH_PIN,
    PTH_ITEM
};

enum
{
    PT_TIMER_ANIM = 1
};

typedef VOID (*PFN_PT_OPEN)(HWND hwndOwner, const RECT *prcAnchor);

struct PTITEM
{
    UINT Label;
    PCWSTR Glyph;
    PFN_PT_OPEN Open;
};

static VOID
PtOpenNotifications(HWND hwndOwner, const RECT *prcAnchor)
{
    TrayCalendar_Toggle(hwndOwner, prcAnchor);
}

static const PTITEM g_PtItems[] = {
    { IDS_KO_NOTIFICATIONS, L"alert_20_regular", PtOpenNotifications },
    { IDS_KO_AUDIO, L"speaker_2_20_regular", TrayVolume_Toggle },
    { IDS_KO_BLUETOOTH, L"bluetooth_20_regular", TrayBluetooth_Toggle },
    { IDS_KO_NETWORKS, L"wifi_1_20_regular", TrayNetwork_Toggle },
    { IDS_KO_POWER, L"battery_10_20_regular", TrayPower_Toggle },
};

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED> CPlasmaTrayTraits;

class CPlasmaTrayWnd : public CWindowImpl<CPlasmaTrayWnd, CWindow, CPlasmaTrayTraits>
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaSystemTray", 0, COLOR_WINDOW)

    HLNTSTYLE m_Style;
    const SHELL_THEME_ENGINE *m_Engine;
    HWND m_hwndOwner;
    HWND m_hwndPanel;
    RECT m_rcAnchor;
    INT m_Dpi;
    HFONT m_hFont;
    HFONT m_hTitle;
    INT m_FontH;
    INT m_TitleH;
    LNT_FRAME_MARGINS m_Dialog;
    LNT_FRAME_MARGINS m_Tool;
    PCWSTR m_ToolHover;
    PCWSTR m_ToolPressed;
    DWORD m_Borders;
    SIZE m_Size;
    INT m_RowH;
    INT m_ToolW;
    INT m_ToolH;
    INT m_CellW;
    INT m_CellH;
    RECT m_rcHeading;
    RECT m_rcTitle;
    RECT m_rcConfigure;
    RECT m_rcPin;
    RECT m_rcGrid;
    INT m_Current;
    PTHIT m_HotKind;
    INT m_HotIndex;
    PTHIT m_PressKind;
    INT m_PressIndex;
    BOOL m_bPinned;
    BOOL m_bTracking;
    UINT m_uEdge;
    POINT m_ptFinal;
    INT m_SlideLen;
    ULONGLONG m_AnimT0;
    ULONGLONG m_LastDismiss;

    CPlasmaTrayWnd() :
        m_Style(NULL), m_Engine(NULL), m_hwndOwner(NULL), m_hwndPanel(NULL), m_Dpi(96), m_hFont(NULL), m_hTitle(NULL),
        m_FontH(0), m_TitleH(0), m_ToolHover(NULL), m_ToolPressed(NULL), m_Borders(LNT_FRAME_BORDER_ALL), m_RowH(0),
        m_ToolW(0), m_ToolH(0), m_CellW(0), m_CellH(0), m_Current(0), m_HotKind(PTH_NONE), m_HotIndex(-1),
        m_PressKind(PTH_NONE), m_PressIndex(-1), m_bPinned(FALSE), m_bTracking(FALSE), m_uEdge(ABE_BOTTOM),
        m_SlideLen(0), m_AnimT0(0), m_LastDismiss(0)
    {
        ZeroMemory(&m_rcAnchor, sizeof(m_rcAnchor));
        ZeroMemory(&m_Dialog, sizeof(m_Dialog));
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        ZeroMemory(&m_Size, sizeof(m_Size));
        ZeroMemory(&m_ptFinal, sizeof(m_ptFinal));
        SetRectEmpty(&m_rcHeading);
        SetRectEmpty(&m_rcTitle);
        SetRectEmpty(&m_rcConfigure);
        SetRectEmpty(&m_rcPin);
        SetRectEmpty(&m_rcGrid);
    }

    ~CPlasmaTrayWnd()
    {
        ShellClosePlasmaStyle(&m_Style);
        DeleteFonts();
    }

    INT Sc(INT Value) const
    {
        return MulDiv(Value, m_Dpi, 96);
    }

    COLORREF Color(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role)
    {
        COLORREF Result = Role >= LntForegroundNormal ? RGB(0, 0, 0) : RGB(255, 255, 255);

        if (m_Engine && m_Style)
            m_Engine->SchemeColor(m_Engine->StyleColors(m_Style), Set, LntColorStateActive, Role, &Result);
        return Result;
    }

    VOID DeleteFonts()
    {
        if (m_hFont)
            DeleteObject(m_hFont);
        if (m_hTitle)
            DeleteObject(m_hTitle);
        m_hFont = m_hTitle = NULL;
    }

    INT LineHeight(HFONT hFont)
    {
        TEXTMETRICW Text;
        HDC hdc = GetDC();
        HGDIOBJ hOld = SelectObject(hdc, hFont);

        GetTextMetricsW(hdc, &Text);
        SelectObject(hdc, hOld);
        ReleaseDC(hdc);
        return Text.tmAscent + Text.tmDescent;
    }

    VOID CreateFonts()
    {
        NONCLIENTMETRICSW Metrics;
        LOGFONTW Font;

        DeleteFonts();
        Metrics.cbSize = sizeof(Metrics);
        if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
            GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(Font), &Metrics.lfMessageFont);
        Font = Metrics.lfMessageFont;
        m_hFont = CreateFontIndirectW(&Font);
        Font.lfHeight = MulDiv(Metrics.lfMessageFont.lfHeight, 135, 100);
        m_hTitle = CreateFontIndirectW(&Font);
        m_FontH = LineHeight(m_hFont);
        m_TitleH = LineHeight(m_hTitle);
    }

    BOOL FrameMargins(PCWSTR Image, PCWSTR Prefix, LNT_FRAME_MARGINS *Margins)
    {
        ZeroMemory(Margins, sizeof(*Margins));
        return m_Engine->HasFrame(m_Style, Image, Prefix) == S_OK &&
               SUCCEEDED(m_Engine->FrameMargins(m_Style, Image, Prefix, LNT_FRAME_BORDER_ALL, m_Dpi, Margins));
    }

    PCWSTR FirstPrefix(PCWSTR Image, PCWSTR First, PCWSTR Second)
    {
        if (m_Engine->HasFrame(m_Style, Image, First) == S_OK)
            return First;
        if (m_Engine->HasFrame(m_Style, Image, Second) == S_OK)
            return Second;
        return NULL;
    }

    VOID Layout()
    {
        INT Content = Sc(18) * 24, Grid = Sc(18), IconSm = Sc(22), Spacing = Sc(5), X0, Top;

        FrameMargins(L"dialogs/background", NULL, &m_Dialog);
        m_ToolHover = FirstPrefix(L"widgets/button", L"toolbutton-hover", L"normal");
        m_ToolPressed = FirstPrefix(L"widgets/button", L"toolbutton-pressed", L"pressed");
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        if (m_ToolHover)
            FrameMargins(L"widgets/button", m_ToolHover, &m_Tool);
        m_ToolW = max(Grid, IconSm) + m_Tool.Left + m_Tool.Right;
        m_ToolH = max(Grid, IconSm) + m_Tool.Top + m_Tool.Bottom;
        m_RowH = max(m_ToolH, m_TitleH);
        m_Size.cx = Content + m_Dialog.Left + m_Dialog.Right;
        m_Size.cy = Content + m_Dialog.Top + m_Dialog.Bottom;

        X0 = m_Dialog.Left;
        Top = m_Dialog.Top;
        SetRect(&m_rcHeading, 0, 0, m_Size.cx, Top + m_RowH + m_Dialog.Bottom);
        SetRect(&m_rcPin, X0 + Content - m_ToolW, Top + (m_RowH - m_ToolH) / 2, X0 + Content,
                Top + (m_RowH - m_ToolH) / 2 + m_ToolH);
        SetRect(&m_rcConfigure, m_rcPin.left - Spacing - m_ToolW, m_rcPin.top, m_rcPin.left - Spacing, m_rcPin.bottom);
        SetRect(&m_rcTitle, X0 + Sc(8), Top, m_rcConfigure.left - Spacing, Top + m_RowH);
        SetRect(&m_rcGrid, X0, Top + m_RowH + m_Dialog.Bottom + Sc(4), X0 + Content, Top + Content);
        m_CellW = (m_rcGrid.right - m_rcGrid.left) / 2;
        m_CellH = 2 * m_FontH + 2 * Sc(4);
    }

    RECT CellRect(INT i)
    {
        RECT rc;

        rc.left = m_rcGrid.left + (i % 2) * m_CellW;
        rc.top = m_rcGrid.top + (i / 2) * m_CellH;
        rc.right = rc.left + m_CellW;
        rc.bottom = rc.top + m_CellH;
        return rc;
    }

    VOID DrawFrame(HDC hdc, const RECT &rc, PCWSTR Image, PCWSTR Prefix, LNT_COLOR_SET Set,
                   DWORD Borders = LNT_FRAME_BORDER_ALL)
    {
        if (rc.right > rc.left && rc.bottom > rc.top && Prefix)
            m_Engine->DrawFrame(m_Style, hdc, &rc, Image, Prefix, Borders, m_Dpi, Set, LntSvgStatusNormal);
    }

    VOID DrawGlyph(HDC hdc, PCWSTR Name, INT X, INT Y, INT Size, COLORREF Color)
    {
        HICON hIcon = ShellFrame::CreateGlyphIcon(Name, Size, Color);

        if (hIcon)
        {
            DrawIconEx(hdc, X, Y, hIcon, Size, Size, 0, NULL, DI_NORMAL);
            DestroyIcon(hIcon);
        }
    }

    VOID DrawText2(HDC hdc, PCWSTR Text, RECT rc, COLORREF Color, HFONT hFont, UINT Flags)
    {
        HGDIOBJ hOld = SelectObject(hdc, hFont);

        SetTextColor(hdc, Color);
        DrawTextW(hdc, Text, -1, &rc, Flags | DT_NOPREFIX);
        SelectObject(hdc, hOld);
    }

    VOID DrawToolButton(HDC hdc, const RECT &rc, PTHIT Kind, PCWSTR Glyph, BOOL bChecked, COLORREF Ink)
    {
        INT IconSm = Sc(22);

        if (m_HotKind == Kind)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolHover, LntColorSetButton);
        if (bChecked || (m_PressKind == Kind && m_HotKind == Kind))
            DrawFrame(hdc, rc, L"widgets/button", m_ToolPressed, LntColorSetButton);
        DrawGlyph(hdc, Glyph, (rc.left + rc.right - IconSm) / 2, (rc.top + rc.bottom - IconSm) / 2, IconSm, Ink);
    }

    VOID Paint(HDC hdc)
    {
        RECT rcAll = { 0, 0, m_Size.cx, m_Size.cy };
        COLORREF Back = Color(LntColorSetWindow, LntBackgroundNormal), Ink = Color(LntColorSetWindow, LntForegroundNormal);
        HBRUSH hbr = CreateSolidBrush(Back);
        WCHAR szText[96];
        INT Icon = Sc(32), Inner = Sc(4);

        FillRect(hdc, &rcAll, hbr);
        DeleteObject(hbr);
        SetBkMode(hdc, TRANSPARENT);
        m_Engine->DrawFrame(m_Style, hdc, &rcAll, L"dialogs/background", NULL, m_Borders, m_Dpi, LntColorSetWindow,
                            LntSvgStatusNormal);
        if (m_Engine->HasFrame(m_Style, L"widgets/plasmoidheading", L"header") == S_OK)
        {
            DrawFrame(hdc, m_rcHeading, L"widgets/plasmoidheading", L"header", LntColorSetHeader,
                      LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_BOTTOM |
                          (m_Borders & (LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT)));
        }
        LoadStringW(hExplorerInstance, IDS_KO_STATUS, szText, _countof(szText));
        DrawText2(hdc, szText, m_rcTitle, Ink, m_hTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        DrawToolButton(hdc, m_rcConfigure, PTH_CONFIGURE, L"settings_20_regular", FALSE, Ink);
        DrawToolButton(hdc, m_rcPin, PTH_PIN, L"pin_20_regular", m_bPinned, Ink);
        for (INT i = 0; i < (INT)_countof(g_PtItems); i++)
        {
            RECT rc = CellRect(i), rcText;

            if (i == m_Current)
                DrawFrame(hdc, rc, L"widgets/viewitem", L"hover", LntColorSetWindow);
            DrawGlyph(hdc, g_PtItems[i].Glyph, rc.left + Inner, rc.top + (m_CellH - Icon) / 2, Icon, Ink);
            LoadStringW(hExplorerInstance, g_PtItems[i].Label, szText, _countof(szText));
            SetRect(&rcText, rc.left + Inner + Icon + Inner, rc.top + Inner, rc.right - Inner, rc.bottom - Inner);
            {
                RECT rcMeasure = rcText;
                HGDIOBJ hOld = SelectObject(hdc, m_hFont);
                INT Height = DrawTextW(hdc, szText, -1, &rcMeasure, DT_WORDBREAK | DT_CALCRECT | DT_NOPREFIX);

                SelectObject(hdc, hOld);
                Height = min(Height, 2 * m_FontH);
                rcText.top += (rcText.bottom - rcText.top - Height) / 2;
                rcText.bottom = rcText.top + Height;
            }
            DrawText2(hdc, szText, rcText, Ink, m_hFont, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
        }
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(&ps), hdcMem;
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), m_Size.cx, -m_Size.cy, 1, 32, BI_RGB } };
        PVOID Bits = NULL;
        HBITMAP hbm;
        HGDIOBJ hOld;

        if (m_Size.cx > 0 && m_Size.cy > 0 && m_Style && m_Engine)
        {
            hbm = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
            hdcMem = CreateCompatibleDC(hdc);
            if (hbm && hdcMem)
            {
                hOld = SelectObject(hdcMem, hbm);
                Paint(hdcMem);
                BitBlt(hdc, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
                SelectObject(hdcMem, hOld);
            }
            if (hdcMem)
                DeleteDC(hdcMem);
            if (hbm)
                DeleteObject(hbm);
        }
        EndPaint(&ps);
        return 0;
    }

    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (m_Style && m_Engine)
            Paint((HDC)wParam);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    VOID HitTest(POINT pt, PTHIT *Kind, INT *Index)
    {
        *Kind = PTH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcConfigure, pt))
            *Kind = PTH_CONFIGURE;
        else if (PtInRect(&m_rcPin, pt))
            *Kind = PTH_PIN;
        else
        {
            for (INT i = 0; i < (INT)_countof(g_PtItems); i++)
            {
                RECT rc = CellRect(i);

                if (PtInRect(&rc, pt))
                {
                    *Kind = PTH_ITEM;
                    *Index = i;
                    return;
                }
            }
        }
    }

    VOID Trigger(PTHIT Kind, INT Index)
    {
        HWND hwndOwner = m_hwndOwner;
        RECT rcAnchor = m_rcAnchor;

        switch (Kind)
        {
            case PTH_CONFIGURE:
                Hide();
                ShellExecuteW(NULL, NULL, L"ms-settings:taskbar", NULL, NULL, SW_SHOWNORMAL);
                break;
            case PTH_PIN:
                m_bPinned = !m_bPinned;
                InvalidateRect(NULL, FALSE);
                break;
            case PTH_ITEM:
                Hide();
                /* TODO: show the applet page inside this pop-up instead of the applet's own flyout */
                g_PtItems[Index].Open(hwndOwner, &rcAnchor);
                break;
            default:
                break;
        }
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PTHIT Kind;
        INT Index;

        if (!m_bTracking)
        {
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, m_hWnd, 0 };

            m_bTracking = TrackMouseEvent(&Track);
        }
        HitTest(pt, &Kind, &Index);
        if (Kind == PTH_ITEM)
            m_Current = Index;
        if (Kind != m_HotKind || Index != m_HotIndex)
        {
            m_HotKind = Kind;
            m_HotIndex = Index;
            InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_bTracking = FALSE;
        m_HotKind = PTH_NONE;
        m_HotIndex = -1;
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_HotKind = m_PressKind;
        m_HotIndex = m_PressIndex;
        if (m_PressKind == PTH_ITEM)
            m_Current = m_PressIndex;
        if (m_PressKind != PTH_NONE)
            SetCapture();
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        PTHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        if (GetCapture() == m_hWnd)
            ReleaseCapture();
        HitTest(pt, &Kind, &Index);
        m_PressKind = PTH_NONE;
        m_PressIndex = -1;
        InvalidateRect(NULL, FALSE);
        if (Kind != PTH_NONE && Kind == Pressed && Index == PressedIndex)
            Trigger(Kind, Index);
        return 0;
    }

    LRESULT OnKeyDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        INT Next = m_Current;

        switch (wParam)
        {
            case VK_ESCAPE:
                Hide();
                return 0;
            case VK_RETURN:
            case VK_SPACE:
                Trigger(PTH_ITEM, m_Current);
                return 0;
            case VK_LEFT:
                Next -= m_Current % 2 ? 1 : 0;
                break;
            case VK_RIGHT:
                Next += m_Current % 2 ? 0 : 1;
                break;
            case VK_UP:
                Next -= 2;
                break;
            case VK_DOWN:
                Next += 2;
                break;
            default:
                bHandled = FALSE;
                return 0;
        }
        if (Next >= 0 && Next < (INT)_countof(g_PtItems))
        {
            m_Current = Next;
            InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT OnActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (LOWORD(wParam) == WA_INACTIVE && !m_bPinned && IsWindowVisible())
            Hide();
        return 0;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        ULONGLONG Elapsed = GetTickCount64() - m_AnimT0;

        if (wParam != PT_TIMER_ANIM)
            return 0;
        ShellPlasmaSlideFrame(m_hWnd, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
                              ShellPlasmaSlideValue(Elapsed, FALSE));
        if (Elapsed >= SHELL_PLASMA_SLIDE_MS)
            KillTimer(PT_TIMER_ANIM);
        return 0;
    }

    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        KillTimer(PT_TIMER_ANIM);
        return 0;
    }

    VOID Place()
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        RECT rcPanel = { 0, 0, 0, 0 }, rcFinal;
        INT x, y;

        GetMonitorInfoW(MonitorFromRect(&m_rcAnchor, MONITOR_DEFAULTTONEAREST), &Monitor);
        if (m_hwndPanel)
            ::GetWindowRect(m_hwndPanel, &rcPanel);
        switch (m_uEdge)
        {
            case ABE_TOP:
                x = (m_rcAnchor.left + m_rcAnchor.right - m_Size.cx) / 2;
                y = rcPanel.bottom;
                break;
            case ABE_LEFT:
                x = rcPanel.right;
                y = (m_rcAnchor.top + m_rcAnchor.bottom - m_Size.cy) / 2;
                break;
            case ABE_RIGHT:
                x = rcPanel.left - m_Size.cx;
                y = (m_rcAnchor.top + m_rcAnchor.bottom - m_Size.cy) / 2;
                break;
            default:
                x = (m_rcAnchor.left + m_rcAnchor.right - m_Size.cx) / 2;
                y = rcPanel.top - m_Size.cy;
                break;
        }
        x = max(Monitor.rcMonitor.left, min(x, Monitor.rcMonitor.right - m_Size.cx));
        y = max(Monitor.rcMonitor.top, min(y, Monitor.rcMonitor.bottom - m_Size.cy));
        m_ptFinal.x = x;
        m_ptFinal.y = y;
        SetRect(&rcFinal, x, y, x + m_Size.cx, y + m_Size.cy);
        m_Borders = ShellPlasmaDialogBorders(NULL, &rcFinal);
    }

    HRESULT Popup(HLNTSTYLE Style, HWND hwndOwner, const RECT *prcAnchor)
    {
        HDC hdc;

        if (IsWindowVisible())
        {
            ShellClosePlasmaStyle(&Style);
            Hide();
            return S_FALSE;
        }
        if (GetTickCount64() - m_LastDismiss < 300)
        {
            ShellClosePlasmaStyle(&Style);
            return S_FALSE;
        }
        ShellClosePlasmaStyle(&m_Style);
        m_Style = Style;
        m_Engine = ShellThemeEngine();
        m_hwndOwner = hwndOwner;
        m_hwndPanel = FindWindowW(L"Shell_TrayWnd", NULL);
        m_rcAnchor = *prcAnchor;
        hdc = ::GetDC(NULL);
        m_Dpi = GetDeviceCaps(hdc, LOGPIXELSY);
        ::ReleaseDC(NULL, hdc);
        CreateFonts();
        Layout();
        m_uEdge = ShellPlasmaPanelEdge(m_hwndPanel);
        Place();
        m_Current = 0;
        m_HotKind = m_PressKind = PTH_NONE;
        m_HotIndex = m_PressIndex = -1;
        m_SlideLen = 8 * m_FontH;
        m_AnimT0 = GetTickCount64();
        ShellClearBackdrop(m_hWnd);
        SetWindowPos(HWND_TOPMOST, m_ptFinal.x, m_ptFinal.y, m_Size.cx, m_Size.cy, SWP_NOACTIVATE);
        ShellPlasmaSlideFrame(m_hWnd, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen, 0.0);
        ShowWindow(SW_SHOWNOACTIVATE);
        ::SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hWnd);
        InvalidateRect(NULL, FALSE);
        UpdateWindow();
        SetTimer(PT_TIMER_ANIM, 10, NULL);
        return S_OK;
    }

    VOID Hide()
    {
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), m_Size.cx, -m_Size.cy, 1, 32, BI_RGB } };
        PVOID Bits = NULL;
        HBITMAP hbm;
        HDC hdcMem;

        if (!IsWindow() || !IsWindowVisible())
            return;
        m_LastDismiss = GetTickCount64();
        KillTimer(PT_TIMER_ANIM);
        hbm = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
        hdcMem = CreateCompatibleDC(NULL);
        if (hbm && hdcMem)
        {
            HGDIOBJ hOld = SelectObject(hdcMem, hbm);

            Paint(hdcMem);
            SelectObject(hdcMem, hOld);
            ShellPlasmaSlideOut(hbm, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen);
            hbm = NULL;
        }
        if (hdcMem)
            DeleteDC(hdcMem);
        if (hbm)
            DeleteObject(hbm);
        ShowWindow(SW_HIDE);
    }

    BEGIN_MSG_MAP(CPlasmaTrayWnd)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    END_MSG_MAP()
};

static CPlasmaTrayWnd *g_pPlasmaTray;

BOOL PlasmaTray_Toggle(IN HWND hwndOwner, IN const RECT *prcAnchor)
{
    HLNTSTYLE Style = ShellOpenPlasmaDialogStyle();

    if (!Style)
        return FALSE;
    if (!g_pPlasmaTray)
    {
        g_pPlasmaTray = new CPlasmaTrayWnd();
        if (!g_pPlasmaTray)
        {
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
        if (!g_pPlasmaTray->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete g_pPlasmaTray;
            g_pPlasmaTray = NULL;
            ShellClosePlasmaStyle(&Style);
            return FALSE;
        }
    }
    g_pPlasmaTray->Popup(Style, hwndOwner, prcAnchor);
    return TRUE;
}

BOOL PlasmaTray_IsOpen(VOID)
{
    return g_pPlasmaTray && g_pPlasmaTray->IsWindow() && g_pPlasmaTray->IsWindowVisible();
}

VOID PlasmaTray_Destroy(VOID)
{
    if (g_pPlasmaTray)
    {
        if (g_pPlasmaTray->IsWindow())
            g_pPlasmaTray->DestroyWindow();
        delete g_pPlasmaTray;
        g_pPlasmaTray = NULL;
    }
}
