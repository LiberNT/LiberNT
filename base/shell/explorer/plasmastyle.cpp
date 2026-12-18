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
            Engine.ActiveWidgetPanel =
                (PFN_LNT_ACTIVE_WIDGET_PANEL)GetProcAddress(Module, "LntThemeGetActiveWidgetPanel");
            Engine.GetOption = (PFN_LNT_GET_OPTION)GetProcAddress(Module, "LntThemeGetOption");
            Engine.StyleGlass = (PFN_LNT_STYLE_GLASS)GetProcAddress(Module, "LntThemeGetStyleGlass");
            Engine.StyleRunningDots =
                (PFN_LNT_STYLE_RUNNING_DOTS)GetProcAddress(Module, "LntThemeGetStyleRunningDots");
            Engine.BackdropLuma = (PFN_LNT_BACKDROP_LUMA)GetProcAddress(Module, "LntThemeGetBackdropLuma");
            Engine.AdaptiveGlass = (PFN_LNT_ADAPTIVE_GLASS)GetProcAddress(Module, "LntThemeGetAdaptiveGlass");
            Engine.ActiveLauncher = (PFN_LNT_ACTIVE_LAUNCHER)GetProcAddress(Module, "LntThemeGetActiveLauncher");
            Engine.ActivePanelLayout =
                (PFN_LNT_ACTIVE_PANEL_LAYOUT)GetProcAddress(Module, "LntThemeGetActivePanelLayout");
            Engine.ActiveLayout = (PFN_LNT_ACTIVE_LAYOUT)GetProcAddress(Module, "LntThemeGetActiveLayout");
            Engine.OpenLayoutStyle = (PFN_LNT_OPEN_LAYOUT_STYLE)GetProcAddress(Module, "LntThemeOpenLayoutStyle");
        }
    }
    if (!Engine.OpenActiveStyle || !Engine.CloseStyle || !Engine.HasFrame || !Engine.DrawFrame ||
        !Engine.FrameMargins || !Engine.FrameInsets || !Engine.RenderFrame || !Engine.ElementSize ||
        !Engine.DrawElement || !Engine.StyleColors || !Engine.SchemeColor || !Engine.StyleBlurBehind || !Engine.StyleGlass ||
        !Engine.StyleRunningDots ||
        !Engine.ActiveLauncher || !Engine.ActivePanelLayout || !Engine.ActiveLayout || !Engine.OpenLayoutStyle ||
        !Engine.BackdropLuma || !Engine.AdaptiveGlass ||
        !Engine.ActiveWidgetPanel || !Engine.GetOption)
        return NULL;
    return &Engine;
}

HRESULT
ShellOpenTaskbarStyle(DWORD Flags, HLNTSTYLE *Style)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    LNT_PANEL_LAYOUT Layout;

    *Style = NULL;
    if (!Engine)
        return E_FAIL;
    if (Engine->OpenActiveStyle(Flags, Style) == S_OK && *Style)
        return S_OK;
    *Style = NULL;
    if (!ShellActiveDock(&Layout))
        return S_FALSE;
    return Engine->OpenLayoutStyle(Flags, Style);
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

VOID
ShellFreePlasmaLayer(SHELL_PLASMA_LAYER *Layer)
{
    if (Layer->hbmBlack)
        DeleteObject(Layer->hbmBlack);
    if (Layer->hbmWhite)
        DeleteObject(Layer->hbmWhite);
    Layer->hbmBlack = Layer->hbmWhite = NULL;
}

BOOL
ShellRenderPlasmaLayer(INT Width, INT Height, PFN_SHELL_PLASMA_CONTENT pfnContent, PVOID Context,
                       SHELL_PLASMA_LAYER *Layer)
{
    ULONG *Black, *White;

    Layer->hbmBlack = Layer->hbmWhite = NULL;
    if (Width <= 0 || Height <= 0)
        return FALSE;
    Layer->hbmBlack = ShellCreateArgb(Width, Height, &Black);
    Layer->hbmWhite = ShellCreateArgb(Width, Height, &White);
    if (!Layer->hbmBlack || !Layer->hbmWhite ||
        !ShellRenderContent(Layer->hbmBlack, Width, Height, RGB(0, 0, 0), pfnContent, Context) ||
        !ShellRenderContent(Layer->hbmWhite, Width, Height, RGB(255, 255, 255), pfnContent, Context))
    {
        ShellFreePlasmaLayer(Layer);
        return FALSE;
    }
    return TRUE;
}

static BOOL
ShellLayerBits(HBITMAP hbm, DIBSECTION *Section)
{
    return hbm && GetObjectW(hbm, sizeof(*Section), Section) == sizeof(*Section) && Section->dsBm.bmBits &&
           Section->dsBm.bmBitsPixel == 32;
}

VOID
ShellBlendPlasmaLayer(HBITMAP hbmDst, const SHELL_PLASMA_LAYER *Layer, LONG dx, BYTE Alpha)
{
    DIBSECTION Dst, Black, White;
    LONG Width, Height, First, Last;

    if (!Alpha || !ShellLayerBits(hbmDst, &Dst) || !ShellLayerBits(Layer->hbmBlack, &Black) ||
        !ShellLayerBits(Layer->hbmWhite, &White) || Black.dsBm.bmWidth != White.dsBm.bmWidth ||
        Black.dsBm.bmHeight != White.dsBm.bmHeight)
    {
        return;
    }
    Width = Black.dsBm.bmWidth;
    Height = min(Dst.dsBm.bmHeight, Black.dsBm.bmHeight);
    First = max(0L, dx);
    Last = min(Dst.dsBm.bmWidth, Width + dx);
    for (LONG y = 0; y < Height; y++)
    {
        const ULONG *pBlack = (const ULONG *)Black.dsBm.bmBits + (SIZE_T)y * Width;
        const ULONG *pWhite = (const ULONG *)White.dsBm.bmBits + (SIZE_T)y * Width;
        ULONG *pDst = (ULONG *)Dst.dsBm.bmBits + (SIZE_T)y * Dst.dsBm.bmWidth;

        for (LONG x = First; x < Last; x++)
        {
            ULONG Pixel = 0, Coverage = 0, Under = pDst[x] >> 24;

            for (INT Shift = 0; Shift < 24; Shift += 8)
            {
                ULONG b = (pBlack[x - dx] >> Shift) & 0xFF, w = (pWhite[x - dx] >> Shift) & 0xFF;
                ULONG a = w > b ? 255 - (w - b) : 255, f = (pDst[x] >> Shift) & 0xFF;

                if (Alpha != 255)
                {
                    b = (b * Alpha + 127) / 255;
                    a = (a * Alpha + 127) / 255;
                }
                Coverage = max(Coverage, a);
                Pixel |= min(255UL, b + (f * (255 - a) + 127) / 255) << Shift;
            }
            pDst[x] = Pixel | ((Coverage + (Under * (255 - Coverage) + 127) / 255) << 24);
        }
    }
}

static LONG
ShellPlasmaRound(double Value)
{
    return Value < 0 ? -(LONG)(-Value + 0.5) : (LONG)(Value + 0.5);
}

VOID
ShellPlasmaPageFrame(ULONGLONG Elapsed, BOOL bPush, LONG Width, LONG HeadingFrom, LONG HeadingTo,
                     SHELL_PLASMA_PAGE_FRAME *Frame)
{
    double t = Elapsed >= SHELL_PLASMA_PAGE_MS ? 1.0 : (double)Elapsed / SHELL_PLASMA_PAGE_MS;
    double h = Elapsed >= SHELL_PLASMA_HEADING_MS ? 1.0 : (double)Elapsed / SHELL_PLASMA_HEADING_MS;
    double In = 1.0 - (1.0 - t) * (1.0 - t), Out = t * t;
    double Leading = Width - Width / 4.0, Trailing = -Width / 4.0;

    h = h < 0.5 ? 2.0 * h * h : 1.0 - 2.0 * (1.0 - h) * (1.0 - h);
    Frame->NewX = ShellPlasmaRound((bPush ? Trailing : Leading) * (1.0 - In));
    Frame->OldX = ShellPlasmaRound((bPush ? Leading : Trailing) * Out);
    Frame->NewAlpha = (BYTE)ShellPlasmaRound(255.0 * In);
    Frame->OldAlpha = (BYTE)ShellPlasmaRound(255.0 * (1.0 - Out));
    Frame->Heading = HeadingFrom + ShellPlasmaRound((HeadingTo - HeadingFrom) * h);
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
    RedrawWindow(Child->hwndHost, NULL, NULL, RDW_INVALIDATE | RDW_NOCHILDREN);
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
            RedrawWindow(Child->hwndHost, NULL, NULL, RDW_INVALIDATE | RDW_NOCHILDREN);
            return 0;
        case WM_TIMER:
            if (wParam != SHELL_PLASMA_CARET_TIMER)
                break;
            Child->bCaret = !Child->bCaret;
            RedrawWindow(Child->hwndHost, NULL, NULL, RDW_INVALIDATE | RDW_NOCHILDREN);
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
            RedrawWindow(Child->hwndHost, NULL, NULL, RDW_INVALIDATE | RDW_NOCHILDREN);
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
    RemovePropW(hwnd, DWM_PROP_BACKDROP_GLASS);
}

BOOL
ShellPlasmaGlass(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, INT Width, INT Height, UINT Dpi,
                 COLORREF *Tint)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    ULONG Blur, Saturation, Pixel = 0, Alpha, Luma, Opacity;
    COLORREF Colorization;
    HBITMAP hbm = NULL;
    BITMAP Bitmap;
    RECT rcWindow;

    if (!Engine || !Style || !ShellPlasmaComposited() || Engine->StyleBlurBehind(Style) != S_OK ||
        Engine->StyleGlass(Style, Image, &Blur, &Saturation) != S_OK ||
        FAILED(Engine->RenderFrame(Style, Image, Prefix, LNT_FRAME_BORDER_ALL, Width, Height, Dpi, LntColorSetWindow,
                                   LntSvgStatusNormal, &hbm)) || !hbm)
    {
        ShellClearBackdrop(hwnd);
        return FALSE;
    }
    if (GetObjectW(hbm, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap) && Bitmap.bmBits && Bitmap.bmBitsPixel == 32)
        Pixel = ((const ULONG *)Bitmap.bmBits)[(SIZE_T)(Bitmap.bmHeight / 2) * (Bitmap.bmWidthBytes / 4) + Bitmap.bmWidth / 2];
    DeleteObject(hbm);
    Alpha = Pixel >> 24;
    if (Alpha == 0 || Alpha == 255)
    {
        ShellClearBackdrop(hwnd);
        return FALSE;
    }
    *Tint = RGB(min(255u, (((Pixel >> 16) & 0xFFu) * 255u + Alpha / 2) / Alpha),
                min(255u, (((Pixel >> 8) & 0xFFu) * 255u + Alpha / 2) / Alpha),
                min(255u, ((Pixel & 0xFFu) * 255u + Alpha / 2) / Alpha));
    Colorization = *Tint;
    Opacity = Alpha;
    Luma = (ULONG)(ULONG_PTR)GetPropW(hwnd, SHELL_GLASS_LUMA_PROP);
    if (Luma > 0 && Luma <= 1001)
        Engine->AdaptiveGlass(Style, Image, Luma - 1, &Colorization, &Opacity);
    else if (GetWindowRect(hwnd, &rcWindow) && ShellAdaptiveLuma(Style, Image, &rcWindow, &Luma))
        Engine->AdaptiveGlass(Style, Image, Luma, &Colorization, &Opacity);
    RemovePropW(hwnd, DWM_PROP_CONTENT_BACKDROP);
    SetPropW(hwnd, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
    SetPropW(hwnd, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
    SetPropW(hwnd, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(*Tint + 1));
    SetPropW(hwnd, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(Colorization + 1));
    SetPropW(hwnd, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(Opacity + 1));
    SetPropW(hwnd, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(Blur, Saturation));
    return TRUE;
}

VOID
ShellPublishDesktopEffects(VOID)
{
    typedef HRESULT(WINAPI * PFN_PUBLISH)(VOID);
    HMODULE Module = ShellThemeEngine() ? GetModuleHandleW(L"lnttheme.dll") : NULL;
    PFN_PUBLISH pPublish = Module ? (PFN_PUBLISH)GetProcAddress(Module, "LntThemePublishDesktopEffects") : NULL;

    if (pPublish)
        pPublish();
}

VOID
ShellRefreshWallpaperAccent(VOID)
{
    typedef HRESULT(WINAPI * PFN_REFRESH)(VOID);
    HMODULE Module = ShellThemeEngine() ? GetModuleHandleW(L"lnttheme.dll") : NULL;
    PFN_REFRESH pRefresh = Module ? (PFN_REFRESH)GetProcAddress(Module, "LntThemeRefreshWallpaperAccent") : NULL;

    if (pRefresh)
        pRefresh();
}

BOOL
ShellAdaptiveLuma(HLNTSTYLE Style, PCWSTR Image, const RECT *Screen, ULONG *Luma)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    COLORREF Tint;
    ULONG Alpha;

    return Engine && Style && Engine->AdaptiveGlass(Style, Image, 0, &Tint, &Alpha) == S_OK &&
           Engine->BackdropLuma(Style, Screen, NULL, Luma) == S_OK;
}

BOOL
ShellAdaptiveGlass(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, ULONG Luma)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    COLORREF Tint;
    ULONG Alpha;

    SetPropW(hwnd, SHELL_GLASS_LUMA_PROP, (HANDLE)(ULONG_PTR)(Luma + 1));
    if (!Engine || !Style || !GetPropW(hwnd, DWM_PROP_BACKDROP_GLASS) ||
        Engine->AdaptiveGlass(Style, Image, Luma, &Tint, &Alpha) != S_OK)
        return FALSE;
    SetPropW(hwnd, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(Tint + 1));
    SetPropW(hwnd, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(Alpha + 1));
    return TRUE;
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

BOOL
ShellPlasmaAnimations(VOID)
{
    BOOL bAnimate = TRUE;

    return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &bAnimate, 0) || bAnimate;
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

#define SHELL_PLASMA_SHADOW_SUBCLASS 0x504C5344

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT>
    CPlasmaShadowTraits;

class CPlasmaShadow : public CWindowImpl<CPlasmaShadow, CWindow, CPlasmaShadowTraits>
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaShadow", 0, COLOR_WINDOW)

    RECT m_rcOffset;
    ULONG_PTR m_Transition;
    BYTE m_Alpha;
    HBITMAP m_hbm;
    SIZE m_Size;

    CPlasmaShadow() : m_Transition(0), m_Alpha(255), m_hbm(NULL)
    {
        SetRectEmpty(&m_rcOffset);
        ZeroMemory(&m_Size, sizeof(m_Size));
    }

    ~CPlasmaShadow()
    {
        if (m_hbm)
            DeleteObject(m_hbm);
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;

        BeginPaint(&ps);
        EndPaint(&ps);
        return 0;
    }

    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        HDC hdcMem;
        HGDIOBJ hOld;

        if (!m_hbm)
            return 0;
        hdcMem = CreateCompatibleDC((HDC)wParam);
        if (!hdcMem)
            return 0;
        hOld = SelectObject(hdcMem, m_hbm);
        BitBlt((HDC)wParam, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    VOID OnFinalMessage(HWND) override
    {
        delete this;
    }

    BEGIN_MSG_MAP(CPlasmaShadow)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
    END_MSG_MAP()
};

static VOID
ShellPlasmaUnpackPoint(ULONG_PTR Packed, LONG *x, LONG *y)
{
    *x = (LONG)(Packed & 0xFFFF) - 0x8000;
    *y = (LONG)((Packed >> 16) & 0xFFFF) - 0x8000;
}

static VOID
ShellPlasmaShadowMirrorTransition(HWND hwnd, CPlasmaShadow *pShadow)
{
    ULONG_PTR Transition = (ULONG_PTR)GetPropW(hwnd, DWM_PROP_TRANSITION);
    ULONG_PTR FromLT = (ULONG_PTR)GetPropW(hwnd, DWM_PROP_TRANSITION_FROM_LT);
    ULONG_PTR FromRB = (ULONG_PTR)GetPropW(hwnd, DWM_PROP_TRANSITION_FROM_RB);
    RECT rcFrom;

    if (Transition == pShadow->m_Transition)
        return;
    pShadow->m_Transition = Transition;
    if (FromLT && FromRB)
    {
        ShellPlasmaUnpackPoint(FromLT, &rcFrom.left, &rcFrom.top);
        ShellPlasmaUnpackPoint(FromRB, &rcFrom.right, &rcFrom.bottom);
        SetPropW(pShadow->m_hWnd, DWM_PROP_TRANSITION_FROM_LT,
                 (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(rcFrom.left + pShadow->m_rcOffset.left,
                                                         rcFrom.top + pShadow->m_rcOffset.top));
        SetPropW(pShadow->m_hWnd, DWM_PROP_TRANSITION_FROM_RB,
                 (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(rcFrom.right + pShadow->m_rcOffset.right,
                                                         rcFrom.bottom + pShadow->m_rcOffset.bottom));
    }
    else
    {
        RemovePropW(pShadow->m_hWnd, DWM_PROP_TRANSITION_FROM_LT);
        RemovePropW(pShadow->m_hWnd, DWM_PROP_TRANSITION_FROM_RB);
    }
    SetPropW(pShadow->m_hWnd, DWM_PROP_TRANSITION, (HANDLE)Transition);
}

static VOID
ShellPlasmaShadowSync(HWND hwnd, CPlasmaShadow *pShadow)
{
    RECT rc;

    if (!GetWindowRect(hwnd, &rc))
        return;
    ShellPlasmaShadowMirrorTransition(hwnd, pShadow);
    pShadow->SetWindowPos(hwnd, rc.left + pShadow->m_rcOffset.left, rc.top + pShadow->m_rcOffset.top, 0, 0,
                          SWP_NOSIZE | SWP_NOACTIVATE | (::IsWindowVisible(hwnd) ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

static LRESULT CALLBACK
ShellPlasmaShadowOwnerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR Id, DWORD_PTR RefData)
{
    CPlasmaShadow *pShadow = (CPlasmaShadow *)RefData;
    DWORD_PTR Current = 0;
    LRESULT Result;

    if (uMsg == WM_NCDESTROY)
    {
        RemoveWindowSubclass(hwnd, ShellPlasmaShadowOwnerProc, Id);
        if (pShadow != NULL && pShadow->m_hWnd != NULL)
            pShadow->DestroyWindow();
        return DefSubclassProc(hwnd, uMsg, wParam, lParam);
    }
    Result = DefSubclassProc(hwnd, uMsg, wParam, lParam);
    if (uMsg == WM_WINDOWPOSCHANGED && GetWindowSubclass(hwnd, ShellPlasmaShadowOwnerProc, Id, &Current) && Current)
    {
        CPlasmaShadow *pCur = (CPlasmaShadow *)Current;
        if (pCur->m_hWnd != NULL)
            ShellPlasmaShadowSync(hwnd, pCur);
    }
    return Result;
}

static CPlasmaShadow *
ShellPlasmaShadowOf(HWND hwnd)
{
    DWORD_PTR RefData = 0;

    if (!GetWindowSubclass(hwnd, ShellPlasmaShadowOwnerProc, SHELL_PLASMA_SHADOW_SUBCLASS, &RefData))
        return NULL;
    return (CPlasmaShadow *)RefData;
}

static VOID
ShellPlasmaShadowRemove(HWND hwnd)
{
    CPlasmaShadow *pShadow = ShellPlasmaShadowOf(hwnd);

    if (!pShadow)
        return;
    RemoveWindowSubclass(hwnd, ShellPlasmaShadowOwnerProc, SHELL_PLASMA_SHADOW_SUBCLASS);
    pShadow->DestroyWindow();
}

static VOID
ShellPlasmaSplit(LONG *pFirstEnd, LONG *pSecondStart, LONG FirstStart, LONG SecondEnd)
{
    LONG End, Start, Half;

    if (*pFirstEnd <= *pSecondStart)
        return;
    End = min(*pFirstEnd, SecondEnd);
    Start = max(FirstStart, *pSecondStart);
    Half = (End - Start) / 2;
    *pFirstEnd = End - Half;
    *pSecondStart = Start + Half;
}

static VOID
ShellPlasmaCorner(RECT *prc, SIZE Tile, LONG x, LONG y, BOOL bRight, BOOL bBottom, LONG xEmpty, LONG yEmpty)
{
    if (Tile.cx > 0 && Tile.cy > 0)
        SetRect(prc, bRight ? x - Tile.cx : x, bBottom ? y - Tile.cy : y, bRight ? x : x + Tile.cx,
                bBottom ? y : y + Tile.cy);
    else
        SetRect(prc, xEmpty, yEmpty, xEmpty, yEmpty);
}

static VOID
ShellPlasmaShadowRender(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, INT Width, INT Height, UINT Dpi, DWORD Borders,
                        INT Alpha)
{
    enum
    {
        TL,
        T,
        TR,
        R,
        BR,
        B,
        BL,
        L,
        TILES
    };
    static const PCWSTR Tiles[TILES] = { L"shadow-topleft",     L"shadow-top",    L"shadow-topright",
                                         L"shadow-right",       L"shadow-bottomright", L"shadow-bottom",
                                         L"shadow-bottomleft",  L"shadow-left" };
    static const DWORD Needs[TILES] = { LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_LEFT,     LNT_FRAME_BORDER_TOP,
                                        LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_RIGHT,    LNT_FRAME_BORDER_RIGHT,
                                        LNT_FRAME_BORDER_BOTTOM | LNT_FRAME_BORDER_RIGHT, LNT_FRAME_BORDER_BOTTOM,
                                        LNT_FRAME_BORDER_BOTTOM | LNT_FRAME_BORDER_LEFT,  LNT_FRAME_BORDER_LEFT };
    static const PCWSTR Hints[4] = { L"shadow-hint-left-margin", L"shadow-hint-top-margin",
                                     L"shadow-hint-right-margin", L"shadow-hint-bottom-margin" };
    static const DWORD HintSides[4] = { LNT_FRAME_BORDER_LEFT, LNT_FRAME_BORDER_TOP, LNT_FRAME_BORDER_RIGHT,
                                        LNT_FRAME_BORDER_BOTTOM };
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    CPlasmaShadow *pShadow = ShellPlasmaShadowOf(hwnd);
    SIZE Size[TILES] = {}, Hint;
    LONG Pad[4] = {}, Edge[4], Left, Top, Right, Bottom;
    RECT rc[TILES], rcWindow;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    PVOID Bits = NULL;
    HBITMAP hbm = NULL;
    HDC hdcMem = NULL;
    HGDIOBJ hOld = NULL;
    POINT ptDst, ptSrc = { 0, 0 };
    SIZE Extent;
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    BOOL bAny = FALSE;

    if (!Engine || !Style || !ShellPlasmaComposited() || Width < 5 || Height < 5)
    {
        ShellPlasmaShadowRemove(hwnd);
        return;
    }
    for (UINT i = 0; i < TILES; i++)
    {
        if ((Borders & Needs[i]) == Needs[i] &&
            Engine->ElementSize(Style, Image, Tiles[i], Dpi, &Size[i]) != S_OK)
            ZeroMemory(&Size[i], sizeof(Size[i]));
        if ((Borders & Needs[i]) != Needs[i] || Size[i].cx <= 0 || Size[i].cy <= 0)
            ZeroMemory(&Size[i], sizeof(Size[i]));
        bAny |= Size[i].cx > 0;
    }
    for (UINT i = 0; i < 4; i++)
    {
        if (!(Borders & HintSides[i]))
            continue;
        if (Engine->ElementSize(Style, Image, Hints[i], Dpi, &Hint) == S_OK)
            Pad[i] = i & 1 ? Hint.cy : Hint.cx;
        else
            Pad[i] = i == 0 ? Size[L].cx : i == 1 ? Size[T].cy : i == 2 ? Size[R].cx : Size[B].cy;
    }
    if (!bAny)
    {
        ShellPlasmaShadowRemove(hwnd);
        return;
    }
    Left = -Pad[0];
    Top = -Pad[1];
    Right = Width + Pad[2];
    Bottom = Height + Pad[3];
    Edge[0] = max(Size[TL].cx, max(Size[L].cx, Size[BL].cx));
    Edge[1] = max(Size[TL].cy, max(Size[T].cy, Size[TR].cy));
    Edge[2] = max(Size[TR].cx, max(Size[R].cx, Size[BR].cx));
    Edge[3] = max(Size[BR].cy, max(Size[B].cy, Size[BL].cy));
    ShellPlasmaCorner(&rc[TL], Size[TL], Left, Top, FALSE, FALSE, Left + Edge[0], Top + Edge[1]);
    ShellPlasmaCorner(&rc[TR], Size[TR], Right, Top, TRUE, FALSE, Right - Edge[2], Top + Edge[1]);
    ShellPlasmaCorner(&rc[BR], Size[BR], Right, Bottom, TRUE, TRUE, Right - Edge[2], Bottom - Edge[3]);
    ShellPlasmaCorner(&rc[BL], Size[BL], Left, Bottom, FALSE, TRUE, Left + Edge[0], Bottom - Edge[3]);
    ShellPlasmaSplit(&rc[TL].right, &rc[TR].left, rc[TL].left, rc[TR].right);
    ShellPlasmaSplit(&rc[BL].right, &rc[BR].left, rc[BL].left, rc[BR].right);
    ShellPlasmaSplit(&rc[TL].bottom, &rc[BL].top, rc[TL].top, rc[BL].bottom);
    ShellPlasmaSplit(&rc[TR].bottom, &rc[BR].top, rc[TR].top, rc[BR].bottom);
    SetRect(&rc[T], rc[TL].right, Top, rc[TR].left, Top + Size[T].cy);
    SetRect(&rc[R], Right - Size[R].cx, rc[TR].bottom, Right, rc[BR].top);
    SetRect(&rc[B], rc[BL].right, Bottom - Size[B].cy, rc[BR].left, Bottom);
    SetRect(&rc[L], Left, rc[TL].bottom, Left + Size[L].cx, rc[BL].top);
    ShellPlasmaSplit(&rc[L].right, &rc[R].left, rc[L].left, rc[R].right);
    ShellPlasmaSplit(&rc[T].bottom, &rc[B].top, rc[T].top, rc[B].bottom);

    Extent.cx = Right - Left;
    Extent.cy = Bottom - Top;
    Info.bmiHeader.biWidth = Extent.cx;
    Info.bmiHeader.biHeight = -Extent.cy;
    hbm = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    hdcMem = hbm ? CreateCompatibleDC(NULL) : NULL;
    if (!hdcMem)
    {
        if (hbm)
            DeleteObject(hbm);
        ShellPlasmaShadowRemove(hwnd);
        return;
    }
    hOld = SelectObject(hdcMem, hbm);
    for (UINT i = 0; i < TILES; i++)
    {
        RECT rcTile = rc[i];
        INT Saved;

        if (Size[i].cx <= 0 || rc[i].right <= rc[i].left || rc[i].bottom <= rc[i].top)
            continue;
        if (i == TL || i == TR || i == BR || i == BL)
        {
            rcTile.left = i == TR || i == BR ? Right - Size[i].cx : Left;
            rcTile.top = i == BL || i == BR ? Bottom - Size[i].cy : Top;
            rcTile.right = rcTile.left + Size[i].cx;
            rcTile.bottom = rcTile.top + Size[i].cy;
        }
        OffsetRect(&rcTile, -Left, -Top);
        Saved = SaveDC(hdcMem);
        IntersectClipRect(hdcMem, rc[i].left - Left, rc[i].top - Top, rc[i].right - Left, rc[i].bottom - Top);
        Engine->DrawElement(Style, hdcMem, &rcTile, Image, Tiles[i], LntColorSetWindow,
                            LntSvgStatusNormal);
        RestoreDC(hdcMem, Saved);
    }
    if (!pShadow)
    {
        pShadow = new CPlasmaShadow();
        if (pShadow && !pShadow->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete pShadow;
            pShadow = NULL;
        }
        if (pShadow)
        {
            pShadow->m_Transition = (ULONG_PTR)GetPropW(hwnd, DWM_PROP_TRANSITION);
            if (!SetWindowSubclass(hwnd, ShellPlasmaShadowOwnerProc, SHELL_PLASMA_SHADOW_SUBCLASS, (DWORD_PTR)pShadow))
            {
                pShadow->DestroyWindow();
                pShadow = NULL;
            }
        }
    }
    if (pShadow && GetWindowRect(hwnd, &rcWindow))
    {
        SetRect(&pShadow->m_rcOffset, Left, Top, Right - Width, Bottom - Height);
        ptDst.x = rcWindow.left + Left;
        ptDst.y = rcWindow.top + Top;
        if (Alpha >= 0)
            pShadow->m_Alpha = (BYTE)Alpha;
        Blend.SourceConstantAlpha = pShadow->m_Alpha;
        UpdateLayeredWindow(pShadow->m_hWnd, NULL, &ptDst, &Extent, hdcMem, &ptSrc, 0, &Blend, ULW_ALPHA);
        if (pShadow->m_hbm)
            DeleteObject(pShadow->m_hbm);
        pShadow->m_hbm = hbm;
        pShadow->m_Size = Extent;
        hbm = NULL;
        ShellPlasmaShadowSync(hwnd, pShadow);
    }
    SelectObject(hdcMem, hOld);
    DeleteDC(hdcMem);
    if (hbm)
        DeleteObject(hbm);
}

VOID
ShellPlasmaShadowImage(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, INT Width, INT Height, UINT Dpi, DWORD Borders)
{
    ShellPlasmaShadowRender(hwnd, Style, Image, Width, Height, Dpi, Borders, -1);
}

VOID
ShellPlasmaShadowImageAlpha(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, INT Width, INT Height, UINT Dpi, DWORD Borders,
                            BYTE Alpha)
{
    ShellPlasmaShadowRender(hwnd, Style, Image, Width, Height, Dpi, Borders, Alpha);
}

VOID
ShellPlasmaShadowAlpha(HWND hwnd, BYTE Alpha)
{
    CPlasmaShadow *pShadow = ShellPlasmaShadowOf(hwnd);
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, Alpha, AC_SRC_ALPHA };

    if (!pShadow || pShadow->m_Alpha == Alpha)
        return;
    pShadow->m_Alpha = Alpha;
    UpdateLayeredWindow(pShadow->m_hWnd, NULL, NULL, NULL, NULL, NULL, 0, &Blend, ULW_ALPHA);
}

VOID
ShellPlasmaShadow(HWND hwnd, HLNTSTYLE Style, INT Width, INT Height, UINT Dpi, DWORD Borders)
{
    ShellPlasmaShadowImage(hwnd, Style, L"dialogs/background", Width, Height, Dpi, Borders);
}

VOID
ShellPlasmaSlideLayered(HWND hwnd, HBITMAP hbm, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen,
                        double Value)
{
    CPlasmaShadow *pShadow = ShellPlasmaShadowOf(hwnd);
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
    if (pShadow && pShadow->m_Alpha != Blend.SourceConstantAlpha)
    {
        pShadow->m_Alpha = Blend.SourceConstantAlpha;
        UpdateLayeredWindow(pShadow->m_hWnd, NULL, NULL, NULL, NULL, NULL, 0, &Blend, ULW_ALPHA);
    }
    SetWindowPos(hwnd, hwndPanel ? hwndPanel : HWND_TOPMOST, pt.x, pt.y, 0, 0, Flags);
    if (pShadow)
        ShellPlasmaShadowSync(hwnd, pShadow);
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

        BeginPaint(&ps);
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
        ShellPlasmaSlideLayered(m_hWnd, NULL, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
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
ShellPlasmaSlideOutLayered(HBITMAP hbmComposed, HLNTSTYLE Style, UINT Dpi, DWORD Borders, HWND hwndPanel,
                           UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen)
{
    CPlasmaGhost *pGhost = ShellPlasmaAnimations() ? new CPlasmaGhost() : NULL;
    RECT rc = { ptFinal.x, ptFinal.y, ptFinal.x + Size.cx, ptFinal.y + Size.cy };

    if (!pGhost)
    {
        DeleteObject(hbmComposed);
        return;
    }
    pGhost->m_hbm = hbmComposed;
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
    ShellPlasmaShadow(pGhost->m_hWnd, Style, Size.cx, Size.cy, Dpi, Borders);
    ShellPlasmaSlideLayered(pGhost->m_hWnd, hbmComposed, hwndPanel, uEdge, ptFinal, Size, SlideLen, 1.0);
    ShellPlasmaBlurBehind(pGhost->m_hWnd, Style, Size.cx, Size.cy, Dpi, Borders);
    pGhost->ShowWindow(SW_SHOWNOACTIVATE);
    pGhost->SetTimer(1, 10, NULL);
}
