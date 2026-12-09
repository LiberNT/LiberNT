/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Access to the theme engine that draws the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <dwmapi.h>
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
            Engine.StyleBlurBehind = (PFN_LNT_STYLE_BLUR_BEHIND)GetProcAddress(Module, "LntThemeGetStyleBlurBehind");
        }
    }
    if (!Engine.OpenActiveStyle || !Engine.CloseStyle || !Engine.HasFrame || !Engine.DrawFrame ||
        !Engine.FrameMargins || !Engine.FrameInsets || !Engine.RenderFrame || !Engine.ElementSize ||
        !Engine.DrawElement || !Engine.StyleColors || !Engine.SchemeColor || !Engine.StyleBlurBehind)
        return NULL;
    return &Engine;
}

HLNTSTYLE
ShellOpenPlasmaDialogStyle(DWORD Flags)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    HLNTSTYLE Style = NULL;

    if (!Engine || !IsAppThemed() ||
        Engine->OpenActiveStyle(ShellPlasmaComposited() ? Flags & LNT_STYLE_TRANSLUCENT : 0, &Style) != S_OK || !Style)
        return NULL;
    if (Engine->HasFrame(Style, L"dialogs/background", NULL) != S_OK)
    {
        Engine->CloseStyle(Style);
        return NULL;
    }
    return Style;
}

BOOL
ShellPlasmaComposited(VOID)
{
    BOOL bEnabled = FALSE;

    return SUCCEEDED(DwmIsCompositionEnabled(&bEnabled)) && bEnabled;
}

static HRGN
ShellRegionFromAlpha(HBITMAP hbm, INT Width, INT Height)
{
    DIBSECTION Section;
    const ULONG *Bits;
    HRGN hrgn = CreateRectRgn(0, 0, 0, 0), hrgnRow;

    if (!hrgn || GetObjectW(hbm, sizeof(Section), &Section) != sizeof(Section) || !Section.dsBm.bmBits ||
        Section.dsBm.bmBitsPixel != 32 || Section.dsBm.bmWidth < Width || Section.dsBm.bmHeight < Height)
    {
        return hrgn;
    }
    Bits = (const ULONG *)Section.dsBm.bmBits;
    for (INT y = 0; y < Height; y++)
    {
        const ULONG *Row = Bits + (SIZE_T)y * Section.dsBm.bmWidth;

        for (INT x = 0; x < Width;)
        {
            INT Start;

            while (x < Width && (Row[x] >> 24) < 128)
                x++;
            Start = x;
            while (x < Width && (Row[x] >> 24) >= 128)
                x++;
            if (x > Start && (hrgnRow = CreateRectRgn(Start, y, x, y + 1)) != NULL)
            {
                CombineRgn(hrgn, hrgn, hrgnRow, RGN_OR);
                DeleteObject(hrgnRow);
            }
        }
    }
    return hrgn;
}

VOID
ShellPlasmaBlurBehind(HWND hwnd, HLNTSTYLE Style, INT Width, INT Height, UINT Dpi, DWORD Borders)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    DWM_BLURBEHIND Blur = { DWM_BB_ENABLE, FALSE, NULL, FALSE };
    HBITMAP hbmMask = NULL;

    if (Engine && Style && ShellPlasmaComposited() && Engine->StyleBlurBehind(Style) == S_OK &&
        (SUCCEEDED(Engine->RenderFrame(Style, L"dialogs/background", L"mask", Borders, Width, Height, Dpi,
                                       LntColorSetWindow, LntSvgStatusNormal, &hbmMask)) ||
         SUCCEEDED(Engine->RenderFrame(Style, L"dialogs/background", NULL, Borders, Width, Height, Dpi,
                                       LntColorSetWindow, LntSvgStatusNormal, &hbmMask))))
    {
        Blur.dwFlags |= DWM_BB_BLURREGION;
        Blur.fEnable = TRUE;
        Blur.hRgnBlur = ShellRegionFromAlpha(hbmMask, Width, Height);
        DeleteObject(hbmMask);
        SetPropW(hwnd, DWM_PROP_BACKGROUND_EFFECT, (HANDLE)(ULONG_PTR)DWM_BACKGROUND_EFFECT_BLUR);
    }
    else
    {
        RemovePropW(hwnd, DWM_PROP_BACKGROUND_EFFECT);
    }
    DwmEnableBlurBehindWindow(hwnd, &Blur);
    if (Blur.hRgnBlur)
        DeleteObject(Blur.hRgnBlur);
}

static HBITMAP
ShellCreateArgb(INT Width, INT Height, ULONG **ppBits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };

    *ppBits = NULL;
    return CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (PVOID *)ppBits, NULL, 0);
}

static BOOL
ShellRenderContent(HBITMAP hbm, INT Width, INT Height, COLORREF Back, PFN_SHELL_PLASMA_CONTENT pfnContent,
                   PVOID Context)
{
    HDC hdc = CreateCompatibleDC(NULL);
    HGDIOBJ hOld;
    RECT rc = { 0, 0, Width, Height };
    HBRUSH hbr = CreateSolidBrush(Back);

    if (!hdc || !hbr)
    {
        if (hdc)
            DeleteDC(hdc);
        if (hbr)
            DeleteObject(hbr);
        return FALSE;
    }
    hOld = SelectObject(hdc, hbm);
    FillRect(hdc, &rc, hbr);
    DeleteObject(hbr);
    SetBkMode(hdc, TRANSPARENT);
    pfnContent(Context, hdc);
    GdiFlush();
    SelectObject(hdc, hOld);
    DeleteDC(hdc);
    return TRUE;
}

HBITMAP
ShellComposePlasmaDialog(HLNTSTYLE Style, INT Width, INT Height, UINT Dpi, DWORD Borders,
                         PFN_SHELL_PLASMA_CONTENT pfnContent, PVOID Context)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    HBITMAP hbmFrame = NULL, hbmBlack, hbmWhite, hbmResult;
    ULONG *Black, *White, *Result;
    const ULONG *Frame = NULL;
    DIBSECTION Section;
    SIZE_T Count = (SIZE_T)Width * Height;

    if (!Engine || !Style || Width <= 0 || Height <= 0)
        return NULL;
    hbmBlack = ShellCreateArgb(Width, Height, &Black);
    hbmWhite = ShellCreateArgb(Width, Height, &White);
    hbmResult = ShellCreateArgb(Width, Height, &Result);
    if (SUCCEEDED(Engine->RenderFrame(Style, L"dialogs/background", NULL, Borders, Width, Height, Dpi,
                                      LntColorSetWindow, LntSvgStatusNormal, &hbmFrame)) &&
        GetObjectW(hbmFrame, sizeof(Section), &Section) == sizeof(Section) && Section.dsBm.bmBits &&
        Section.dsBm.bmBitsPixel == 32 && Section.dsBm.bmWidth == Width && Section.dsBm.bmHeight == Height)
    {
        Frame = (const ULONG *)Section.dsBm.bmBits;
    }
    if (!hbmBlack || !hbmWhite || !hbmResult || !Frame ||
        !ShellRenderContent(hbmBlack, Width, Height, RGB(0, 0, 0), pfnContent, Context) ||
        !ShellRenderContent(hbmWhite, Width, Height, RGB(255, 255, 255), pfnContent, Context))
    {
        if (hbmResult)
            DeleteObject(hbmResult);
        hbmResult = NULL;
    }
    else
    {
        for (SIZE_T i = 0; i < Count; i++)
        {
            ULONG Pixel = 0, Coverage = 0, Under = Frame[i] >> 24;

            for (INT Shift = 0; Shift < 24; Shift += 8)
            {
                ULONG b = (Black[i] >> Shift) & 0xFF, w = (White[i] >> Shift) & 0xFF;
                ULONG a = w > b ? 255 - (w - b) : 255, f = (Frame[i] >> Shift) & 0xFF;

                Coverage = max(Coverage, a);
                Pixel |= min(255UL, b + (f * (255 - a) + 127) / 255) << Shift;
            }
            Result[i] = Pixel | ((Coverage + (Under * (255 - Coverage) + 127) / 255) << 24);
        }
    }
    if (hbmFrame)
        DeleteObject(hbmFrame);
    if (hbmBlack)
        DeleteObject(hbmBlack);
    if (hbmWhite)
        DeleteObject(hbmWhite);
    return hbmResult;
}

BOOL
ShellPresentLayered(HWND hwnd, HBITMAP hbm, INT Width, INT Height)
{
    HDC hdcMem = CreateCompatibleDC(NULL);
    HGDIOBJ hOld;
    POINT ptSrc = { 0, 0 };
    SIZE Size = { Width, Height };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    BOOL bResult;

    if (!hdcMem)
        return FALSE;
    hOld = SelectObject(hdcMem, hbm);
    bResult = UpdateLayeredWindow(hwnd, NULL, NULL, &Size, hdcMem, &ptSrc, 0, &Blend, ULW_ALPHA);
    SelectObject(hdcMem, hOld);
    DeleteDC(hdcMem);
    return bResult;
}

#define SHELL_PLASMA_CHILD_SUBCLASS 0x504C4348
#define SHELL_PLASMA_CARET_TIMER 0x504C

struct SHELL_PLASMA_CHILD
{
    HWND hwndHost;
    BOOL bCaret;
};

static VOID
ShellPlasmaChildChanged(HWND hwnd, SHELL_PLASMA_CHILD *Child, BOOL bCaretMoved)
{
    if (bCaretMoved && GetFocus() == hwnd)
    {
        Child->bCaret = TRUE;
        SetTimer(hwnd, SHELL_PLASMA_CARET_TIMER, GetCaretBlinkTime(), NULL);
    }
    InvalidateRect(Child->hwndHost, NULL, FALSE);
}

static LRESULT CALLBACK
ShellPlasmaChildProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR RefData)
{
    SHELL_PLASMA_CHILD *Child = (SHELL_PLASMA_CHILD *)RefData;
    PAINTSTRUCT ps;
    LRESULT Result;

    switch (uMsg)
    {
        case WM_PAINT:
            BeginPaint(hwnd, &ps);
            EndPaint(hwnd, &ps);
            InvalidateRect(Child->hwndHost, NULL, FALSE);
            return 0;
        case WM_TIMER:
            if (wParam != SHELL_PLASMA_CARET_TIMER)
                break;
            Child->bCaret = !Child->bCaret;
            InvalidateRect(Child->hwndHost, NULL, FALSE);
            return 0;
        case WM_NCDESTROY:
            KillTimer(hwnd, SHELL_PLASMA_CARET_TIMER);
            RemoveWindowSubclass(hwnd, ShellPlasmaChildProc, Id);
            delete Child;
            return DefSubclassProc(hwnd, uMsg, wParam, lParam);
    }
    Result = DefSubclassProc(hwnd, uMsg, wParam, lParam);
    switch (uMsg)
    {
        case WM_SETFOCUS:
            HideCaret(hwnd);
            ShellPlasmaChildChanged(hwnd, Child, TRUE);
            break;
        case WM_KILLFOCUS:
            KillTimer(hwnd, SHELL_PLASMA_CARET_TIMER);
            Child->bCaret = FALSE;
            InvalidateRect(Child->hwndHost, NULL, FALSE);
            break;
        case WM_MOUSEMOVE:
            if (wParam & MK_LBUTTON)
                ShellPlasmaChildChanged(hwnd, Child, TRUE);
            break;
        case WM_KEYDOWN:
        case WM_CHAR:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_CUT:
        case WM_PASTE:
        case WM_CLEAR:
        case WM_UNDO:
        case WM_SETTEXT:
        case WM_IME_COMPOSITION:
        case EM_SETSEL:
        case EM_REPLACESEL:
            ShellPlasmaChildChanged(hwnd, Child, TRUE);
            break;
        case WM_SETFONT:
        case WM_ENABLE:
        case EM_SETPASSWORDCHAR:
        case EM_SETCUEBANNER:
            ShellPlasmaChildChanged(hwnd, Child, FALSE);
            break;
    }
    return Result;
}

BOOL
ShellPlasmaAttachChild(HWND hwndChild, HWND hwndHost)
{
    SHELL_PLASMA_CHILD *Child = new SHELL_PLASMA_CHILD;

    if (!Child)
        return FALSE;
    Child->hwndHost = hwndHost;
    Child->bCaret = FALSE;
    if (!SetWindowSubclass(hwndChild, ShellPlasmaChildProc, SHELL_PLASMA_CHILD_SUBCLASS, (DWORD_PTR)Child))
    {
        delete Child;
        return FALSE;
    }
    return TRUE;
}

VOID
ShellPlasmaPrintChildren(HWND hwndHost, HDC hdc, COLORREF Caret)
{
    GUITHREADINFO Gui = { sizeof(Gui) };
    BOOL bGui = GetGUIThreadInfo(GetCurrentThreadId(), &Gui);
    HWND hwnd = GetWindow(hwndHost, GW_CHILD);

    for (hwnd = hwnd ? GetWindow(hwnd, GW_HWNDLAST) : NULL; hwnd; hwnd = GetWindow(hwnd, GW_HWNDPREV))
    {
        POINT ptOrigin = { 0, 0 };
        RECT rcClient;
        DWORD_PTR RefData = 0;
        INT Saved;

        if (!(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE) || !GetClientRect(hwnd, &rcClient))
            continue;
        MapWindowPoints(hwnd, hwndHost, &ptOrigin, 1);
        Saved = SaveDC(hdc);
        OffsetViewportOrgEx(hdc, ptOrigin.x, ptOrigin.y, NULL);
        IntersectClipRect(hdc, 0, 0, rcClient.right, rcClient.bottom);
        SendMessageW(hwnd, WM_PRINTCLIENT, (WPARAM)hdc, PRF_CLIENT);
        if (bGui && Gui.hwndCaret == hwnd &&
            GetWindowSubclass(hwnd, ShellPlasmaChildProc, SHELL_PLASMA_CHILD_SUBCLASS, &RefData) && RefData &&
            ((SHELL_PLASMA_CHILD *)RefData)->bCaret)
        {
            HBRUSH hbr = CreateSolidBrush(Caret);

            if (hbr)
            {
                FillRect(hdc, &Gui.rcCaret, hbr);
                DeleteObject(hbr);
            }
        }
        RestoreDC(hdc, Saved);
    }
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

static BYTE
ShellPlasmaSlidePoint(UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen, double Value, POINT *ppt)
{
    BOOL bVertical = uEdge == ABE_TOP || uEdge == ABE_BOTTOM;
    INT Extent = bVertical ? Size.cy : Size.cx;
    INT Offset = (INT)(min(Extent, SlideLen) * (1.0 - Value) + 0.5);

    *ppt = ptFinal;
    switch (uEdge)
    {
        case ABE_TOP:
            ppt->y -= Offset;
            break;
        case ABE_LEFT:
            ppt->x -= Offset;
            break;
        case ABE_RIGHT:
            ppt->x += Offset;
            break;
        default:
            ppt->y += Offset;
            break;
    }
    return SlideLen < Extent ? (BYTE)(Value * 255.0 + 0.5) : 255;
}

VOID
ShellPlasmaSlideFrame(HWND hwnd, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen, double Value)
{
    POINT pt;
    BYTE Alpha = ShellPlasmaSlidePoint(uEdge, ptFinal, Size, SlideLen, Value, &pt);

    SetLayeredWindowAttributes(hwnd, 0, Alpha, LWA_ALPHA);
    SetWindowPos(hwnd, hwndPanel ? hwndPanel : HWND_TOPMOST, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

VOID
ShellPlasmaSlideLayered(HWND hwnd, HBITMAP hbm, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen,
                        double Value)
{
    POINT pt, ptSrc = { 0, 0 };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, ShellPlasmaSlidePoint(uEdge, ptFinal, Size, SlideLen, Value, &pt),
                            AC_SRC_ALPHA };
    HDC hdcMem = hbm ? CreateCompatibleDC(NULL) : NULL;
    HGDIOBJ hOld = hdcMem ? SelectObject(hdcMem, hbm) : NULL;
    UINT Flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;

    if (!UpdateLayeredWindow(hwnd, NULL, &pt, hdcMem ? &Size : NULL, hdcMem, hdcMem ? &ptSrc : NULL, 0, &Blend,
                             ULW_ALPHA))
        Flags &= ~SWP_NOMOVE;
    if (hdcMem)
    {
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
    }
    SetWindowPos(hwnd, hwndPanel ? hwndPanel : HWND_TOPMOST, pt.x, pt.y, 0, 0, Flags);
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
    BOOL m_bLayered;

    CPlasmaGhost() : m_hbm(NULL), m_hwndPanel(NULL), m_uEdge(ABE_BOTTOM), m_SlideLen(0), m_T0(0), m_bLayered(FALSE)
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
        HDC hdc = BeginPaint(&ps), hdcMem;
        HGDIOBJ hOld;

        if (!m_bLayered)
        {
            hdcMem = CreateCompatibleDC(hdc);
            hOld = SelectObject(hdcMem, m_hbm);
            BitBlt(hdc, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
            SelectObject(hdcMem, hOld);
            DeleteDC(hdcMem);
        }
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
        if (m_bLayered)
            ShellPlasmaSlideLayered(m_hWnd, NULL, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
                                    ShellPlasmaSlideValue(Elapsed, TRUE));
        else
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

static CPlasmaGhost *
ShellCreatePlasmaGhost(HBITMAP hbmFrame, BOOL bLayered, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size,
                       INT SlideLen)
{
    CPlasmaGhost *pGhost = new CPlasmaGhost();
    RECT rc = { ptFinal.x, ptFinal.y, ptFinal.x + Size.cx, ptFinal.y + Size.cy };

    if (!pGhost)
    {
        DeleteObject(hbmFrame);
        return NULL;
    }
    pGhost->m_hbm = hbmFrame;
    pGhost->m_hwndPanel = hwndPanel;
    pGhost->m_Size = Size;
    pGhost->m_ptFinal = ptFinal;
    pGhost->m_uEdge = uEdge;
    pGhost->m_SlideLen = SlideLen;
    pGhost->m_T0 = GetTickCount64();
    pGhost->m_bLayered = bLayered;
    if (!pGhost->Create(NULL, rc, NULL))
    {
        delete pGhost;
        return NULL;
    }
    return pGhost;
}

VOID
ShellPlasmaSlideOut(HBITMAP hbmFrame, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen)
{
    CPlasmaGhost *pGhost = ShellCreatePlasmaGhost(hbmFrame, FALSE, hwndPanel, uEdge, ptFinal, Size, SlideLen);

    if (!pGhost)
        return;
    ShellPlasmaSlideFrame(pGhost->m_hWnd, hwndPanel, uEdge, ptFinal, Size, SlideLen, 1.0);
    pGhost->ShowWindow(SW_SHOWNOACTIVATE);
    pGhost->UpdateWindow();
    pGhost->SetTimer(1, 10, NULL);
}

VOID
ShellPlasmaSlideOutLayered(HBITMAP hbmComposed, HLNTSTYLE Style, UINT Dpi, DWORD Borders, HWND hwndPanel,
                           UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen)
{
    CPlasmaGhost *pGhost = ShellCreatePlasmaGhost(hbmComposed, TRUE, hwndPanel, uEdge, ptFinal, Size, SlideLen);

    if (!pGhost)
        return;
    ShellPlasmaSlideLayered(pGhost->m_hWnd, hbmComposed, hwndPanel, uEdge, ptFinal, Size, SlideLen, 1.0);
    ShellPlasmaBlurBehind(pGhost->m_hWnd, Style, Size.cx, Size.cy, Dpi, Borders);
    pGhost->ShowWindow(SW_SHOWNOACTIVATE);
    pGhost->SetTimer(1, 10, NULL);
}
