/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the theme engine that draws the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <libernt/dwmframe.h>

const SHELL_THEME_ENGINE *
ShellThemeEngine(VOID)
{
    static SHELL_THEME_ENGINE Engine;
    static BOOL Loaded;

    if (!Loaded)
    {
        HMODULE Module = LoadLibraryW(L"lnttheme.dll");

        Loaded = TRUE;
        if (Module)
        {
            Engine.OpenActiveStyle = (PFN_LNT_OPEN_ACTIVE_STYLE)GetProcAddress(Module, "LntThemeOpenActiveStyle");
            Engine.CloseStyle = (PFN_LNT_CLOSE_STYLE)GetProcAddress(Module, "LntThemeCloseStyle");
            Engine.HasFrame = (PFN_LNT_HAS_FRAME)GetProcAddress(Module, "LntThemeHasFrame");
            Engine.DrawFrame = (PFN_LNT_DRAW_FRAME)GetProcAddress(Module, "LntThemeDrawFrame");
            Engine.FrameMargins = (PFN_LNT_FRAME_MARGINS)GetProcAddress(Module, "LntThemeGetFrameMargins");
            Engine.FrameInsets = (PFN_LNT_FRAME_INSETS)GetProcAddress(Module, "LntThemeGetFrameInsets");
            Engine.RenderFrame = (PFN_LNT_RENDER_FRAME)GetProcAddress(Module, "LntThemeRenderFrame");
            Engine.ElementSize = (PFN_LNT_ELEMENT_SIZE)GetProcAddress(Module, "LntThemeGetElementSize");
            Engine.DrawElement = (PFN_LNT_DRAW_ELEMENT)GetProcAddress(Module, "LntThemeDrawElement");
            Engine.StyleColors = (PFN_LNT_STYLE_COLORS)GetProcAddress(Module, "LntThemeGetStyleColors");
            Engine.SchemeColor = (PFN_LNT_SCHEME_COLOR)GetProcAddress(Module, "LntThemeGetSchemeColor");
        }
    }
    if (!Engine.OpenActiveStyle || !Engine.CloseStyle || !Engine.HasFrame || !Engine.DrawFrame ||
        !Engine.FrameMargins || !Engine.FrameInsets || !Engine.RenderFrame || !Engine.ElementSize ||
        !Engine.DrawElement || !Engine.StyleColors || !Engine.SchemeColor)
        return NULL;
    return &Engine;
}

HLNTSTYLE
ShellOpenPlasmaDialogStyle(VOID)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    HLNTSTYLE Style = NULL;

    if (!Engine || !IsAppThemed() || Engine->OpenActiveStyle(0, &Style) != S_OK || !Style)
        return NULL;
    if (Engine->HasFrame(Style, L"dialogs/background", NULL) != S_OK)
    {
        Engine->CloseStyle(Style);
        return NULL;
    }
    return Style;
}

BOOL
ShellPlasmaDialogColors(HLNTSTYLE Style, COLORREF *Background, COLORREF *Text)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();

    return Engine && Style &&
           SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(Style), LntColorSetWindow, LntColorStateActive,
                                         LntBackgroundNormal, Background)) &&
           SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(Style), LntColorSetWindow, LntColorStateActive,
                                         LntForegroundNormal, Text));
}

DWORD
ShellPlasmaDialogBorders(HWND hwnd, const RECT *prcWindow)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    DWORD Borders = LNT_FRAME_BORDER_ALL;
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    RECT Rect, Panel;

    if (prcWindow)
        Rect = *prcWindow;
    else if (!hwnd || !GetWindowRect(hwnd, &Rect))
        return Borders;
    if (!GetMonitorInfoW(MonitorFromRect(&Rect, MONITOR_DEFAULTTONEAREST), &Monitor))
        return Borders;
    if (Rect.left <= Monitor.rcMonitor.left)
        Borders &= ~LNT_FRAME_BORDER_LEFT;
    if (Rect.top <= Monitor.rcMonitor.top)
        Borders &= ~LNT_FRAME_BORDER_TOP;
    if (Rect.right >= Monitor.rcMonitor.right)
        Borders &= ~LNT_FRAME_BORDER_RIGHT;
    if (Rect.bottom >= Monitor.rcMonitor.bottom)
        Borders &= ~LNT_FRAME_BORDER_BOTTOM;
    if (Tray && IsWindowVisible(Tray) && GetWindowRect(Tray, &Panel) && Rect.left < Panel.right &&
        Rect.right > Panel.left && Rect.top < Panel.bottom + 1 && Rect.bottom > Panel.top - 1)
    {
        if (Rect.bottom == Panel.top)
            Borders &= ~LNT_FRAME_BORDER_BOTTOM;
        if (Rect.top == Panel.bottom)
            Borders &= ~LNT_FRAME_BORDER_TOP;
        if (Rect.right == Panel.left)
            Borders &= ~LNT_FRAME_BORDER_RIGHT;
        if (Rect.left == Panel.right)
            Borders &= ~LNT_FRAME_BORDER_LEFT;
    }
    return Borders;
}

VOID
ShellDrawPlasmaDialog(HLNTSTYLE Style, HWND hwnd, HDC hdc, const RECT *prc)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();

    if (Engine && Style)
        Engine->DrawFrame(Style, hdc, prc, L"dialogs/background", NULL, ShellPlasmaDialogBorders(hwnd, NULL),
                          GetDeviceCaps(hdc, LOGPIXELSY), LntColorSetWindow, LntSvgStatusNormal);
}

VOID
ShellClosePlasmaStyle(HLNTSTYLE *Style)
{
    if (*Style && ShellThemeEngine())
        ShellThemeEngine()->CloseStyle(*Style);
    *Style = NULL;
}

VOID
ShellClearBackdrop(HWND hwnd)
{
    RemovePropW(hwnd, DWM_PROP_CONTENT_BACKDROP);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_REGION);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_COLORIZATION);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_COLOR);
    RemovePropW(hwnd, DWM_PROP_BACKDROP_OPACITY);
    RemovePropW(hwnd, DWM_PROP_SYSTEM_BACKDROP_TYPE);
}

PCWSTR
ShellPlasmaEdgePrefix(HWND hwnd)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    HWND Tray = GetAncestor(hwnd, GA_ROOT);
    RECT Rect;

    if (!GetWindowRect(Tray, &Rect) || !GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTONEAREST), &Monitor))
        return L"south";
    if (Rect.right - Rect.left >= Rect.bottom - Rect.top)
        return (Rect.top + Rect.bottom) / 2 > (Monitor.rcMonitor.top + Monitor.rcMonitor.bottom) / 2 ? L"south" : L"north";
    return (Rect.left + Rect.right) / 2 > (Monitor.rcMonitor.left + Monitor.rcMonitor.right) / 2 ? L"east" : L"west";
}

UINT
ShellPlasmaPanelEdge(HWND hwndPanel)
{
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Rect;

    if (!hwndPanel || !GetWindowRect(hwndPanel, &Rect) ||
        !GetMonitorInfoW(MonitorFromWindow(hwndPanel, MONITOR_DEFAULTTONEAREST), &Monitor))
        return ABE_BOTTOM;
    if (Rect.right - Rect.left >= Rect.bottom - Rect.top)
        return (Rect.top + Rect.bottom) / 2 > (Monitor.rcMonitor.top + Monitor.rcMonitor.bottom) / 2 ? ABE_BOTTOM : ABE_TOP;
    return (Rect.left + Rect.right) / 2 > (Monitor.rcMonitor.left + Monitor.rcMonitor.right) / 2 ? ABE_RIGHT : ABE_LEFT;
}

double
ShellPlasmaSlideValue(ULONGLONG Elapsed, BOOL bOut)
{
    double t = Elapsed >= SHELL_PLASMA_SLIDE_MS ? 1.0 : (double)Elapsed / SHELL_PLASMA_SLIDE_MS;

    if (bOut)
        t = 1.0 - t;
    return 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);
}

VOID
ShellPlasmaSlideFrame(HWND hwnd, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen, double Value)
{
    BOOL bVertical = uEdge == ABE_TOP || uEdge == ABE_BOTTOM;
    INT Extent = bVertical ? Size.cy : Size.cx;
    INT Offset = (INT)(min(Extent, SlideLen) * (1.0 - Value) + 0.5);
    POINT pt = ptFinal;

    switch (uEdge)
    {
        case ABE_TOP:
            pt.y -= Offset;
            break;
        case ABE_LEFT:
            pt.x -= Offset;
            break;
        case ABE_RIGHT:
            pt.x += Offset;
            break;
        default:
            pt.y += Offset;
            break;
    }
    SetLayeredWindowAttributes(hwnd, 0, SlideLen < Extent ? (BYTE)(Value * 255.0 + 0.5) : 255, LWA_ALPHA);
    SetWindowPos(hwnd, hwndPanel ? hwndPanel : HWND_TOPMOST, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT>
    CPlasmaGhostTraits;

class CPlasmaGhost : public CWindowImpl<CPlasmaGhost, CWindow, CPlasmaGhostTraits>
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaSlideOut", 0, COLOR_WINDOW)

    HBITMAP m_hbm;
    HWND m_hwndPanel;
    SIZE m_Size;
    POINT m_ptFinal;
    UINT m_uEdge;
    INT m_SlideLen;
    ULONGLONG m_T0;

    CPlasmaGhost() : m_hbm(NULL), m_hwndPanel(NULL), m_uEdge(ABE_BOTTOM), m_SlideLen(0), m_T0(0)
    {
        ZeroMemory(&m_Size, sizeof(m_Size));
        ZeroMemory(&m_ptFinal, sizeof(m_ptFinal));
    }

    ~CPlasmaGhost()
    {
        if (m_hbm)
            DeleteObject(m_hbm);
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(&ps), hdcMem = CreateCompatibleDC(hdc);
        HGDIOBJ hOld = SelectObject(hdcMem, m_hbm);

        BitBlt(hdc, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
        EndPaint(&ps);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        ULONGLONG Elapsed = GetTickCount64() - m_T0;

        if (Elapsed >= SHELL_PLASMA_SLIDE_MS)
        {
            DestroyWindow();
            return 0;
        }
        ShellPlasmaSlideFrame(m_hWnd, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
                              ShellPlasmaSlideValue(Elapsed, TRUE));
        return 0;
    }

    VOID OnFinalMessage(HWND) override
    {
        delete this;
    }

    BEGIN_MSG_MAP(CPlasmaGhost)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
    END_MSG_MAP()
};

VOID
ShellPlasmaSlideOut(HBITMAP hbmFrame, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen)
{
    CPlasmaGhost *pGhost = new CPlasmaGhost();
    RECT rc = { ptFinal.x, ptFinal.y, ptFinal.x + Size.cx, ptFinal.y + Size.cy };

    if (!pGhost)
    {
        DeleteObject(hbmFrame);
        return;
    }
    pGhost->m_hbm = hbmFrame;
    pGhost->m_hwndPanel = hwndPanel;
    pGhost->m_Size = Size;
    pGhost->m_ptFinal = ptFinal;
    pGhost->m_uEdge = uEdge;
    pGhost->m_SlideLen = SlideLen;
    pGhost->m_T0 = GetTickCount64();
    if (!pGhost->Create(NULL, rc, NULL))
    {
        delete pGhost;
        return;
    }
    ShellPlasmaSlideFrame(pGhost->m_hWnd, hwndPanel, uEdge, ptFinal, Size, SlideLen, 1.0);
    pGhost->ShowWindow(SW_SHOWNOACTIVATE);
    pGhost->UpdateWindow();
    pGhost->SetTimer(1, 10, NULL);
}
