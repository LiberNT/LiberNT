/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the compositor draws a theme glass as its tint over the blurred, saturated backdrop, with
 *              translucent paint laid over the glass and a constant window opacity applied as CSS applies them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/settings.h"

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define GLASS_BACK  RGB(46, 110, 170)
#define GLASS_TINT  RGB(238, 245, 254)
#define GLASS_ALPHA 166
#define GLASS_PLATE 92
#define GLASS_INK   RGB(20, 20, 20)
#define GLASS_EDGE  RGB(250, 210, 40)
#define GLASS_FADE  128

static HWND g_InkGlass, g_LayeredGlass, g_EdgeBack;

static VOID
GlassBlendConstant(HDC Dc, const RECT *Rect, ULONG Premultiplied)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB } };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    PVOID Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HDC Memory = CreateCompatibleDC(Dc);
    HGDIOBJ Old;

    if (Bitmap == NULL || Bits == NULL || Memory == NULL)
    {
        if (Memory)
            DeleteDC(Memory);
        if (Bitmap)
            DeleteObject(Bitmap);
        return;
    }
    *(ULONG *)Bits = Premultiplied;
    Old = SelectObject(Memory, Bitmap);
    GdiAlphaBlend(Dc, Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top, Memory, 0, 0, 1, 1,
                  Blend);
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    DeleteObject(Bitmap);
}

static VOID
GlassPaintInk(HDC Dc)
{
    RECT Ink = { 70, 10, 110, 50 };
    HBRUSH Brush = CreateSolidBrush(GLASS_INK);

    FillRect(Dc, &Ink, Brush);
    DeleteObject(Brush);
}

static VOID
GlassPaintLayers(HWND Window, HDC Dc)
{
    RECT Client, Plate = { 10, 10, 50, 50 };

    GetClientRect(Window, &Client);
    GlassBlendConstant(Dc, &Client, ((ULONG)GLASS_ALPHA << 24) |
                                    ((ULONG)(GetRValue(GLASS_TINT) * GLASS_ALPHA / 255) << 16) |
                                    ((ULONG)(GetGValue(GLASS_TINT) * GLASS_ALPHA / 255) << 8) |
                                    (ULONG)(GetBValue(GLASS_TINT) * GLASS_ALPHA / 255));
    GlassBlendConstant(Dc, &Plate, ((ULONG)GLASS_PLATE << 24) | ((ULONG)GLASS_PLATE << 16) |
                                   ((ULONG)GLASS_PLATE << 8) | GLASS_PLATE);
}

static LRESULT CALLBACK
GlassWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        if (Window == g_EdgeBack)
        {
            RECT Client;
            HBRUSH Edge = CreateSolidBrush(GLASS_EDGE);

            GetClientRect(Window, &Client);
            Client.left = Client.right / 2;
            FillRect(Dc, &Client, Edge);
            DeleteObject(Edge);
        }
        if (Window == g_LayeredGlass)
            GlassPaintLayers(Window, Dc);
        if (Window == g_InkGlass)
            GlassPaintInk(Dc);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
GlassCreateWindow(INT X, INT Y, INT Size, COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmThemeGlass", L"", WS_POPUP, X, Y, Size, Size,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window != NULL)
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    return Window;
}

static BYTE
GlassChannel(double Value)
{
    return Value <= 0.0 ? 0 : Value >= 255.0 ? 255 : (BYTE)(Value + 0.5);
}

static COLORREF
GlassExpected(VOID)
{
    double Red = GetRValue(GLASS_BACK), Green = GetGValue(GLASS_BACK), Blue = GetBValue(GLASS_BACK);
    double Luma = 0.213 * Red + 0.715 * Green + 0.072 * Blue, Alpha = GLASS_ALPHA / 255.0;
    BYTE SatRed = GlassChannel(Luma + (Red - Luma) * 1.7);
    BYTE SatGreen = GlassChannel(Luma + (Green - Luma) * 1.7);
    BYTE SatBlue = GlassChannel(Luma + (Blue - Luma) * 1.7);

    return RGB(GlassChannel(GetRValue(GLASS_TINT) * Alpha + SatRed * (1.0 - Alpha)),
               GlassChannel(GetGValue(GLASS_TINT) * Alpha + SatGreen * (1.0 - Alpha)),
               GlassChannel(GetBValue(GLASS_TINT) * Alpha + SatBlue * (1.0 - Alpha)));
}

static COLORREF
GlassPlateExpected(COLORREF Glass)
{
    double Alpha = GLASS_PLATE / 255.0;

    return RGB(GlassChannel(255.0 * Alpha + GetRValue(Glass) * (1.0 - Alpha)),
               GlassChannel(255.0 * Alpha + GetGValue(Glass) * (1.0 - Alpha)),
               GlassChannel(255.0 * Alpha + GetBValue(Glass) * (1.0 - Alpha)));
}

static BOOL
GlassNear(COLORREF Got, COLORREF Want, INT Tolerance)
{
    return abs((INT)GetRValue(Got) - GetRValue(Want)) <= Tolerance &&
           abs((INT)GetGValue(Got) - GetGValue(Want)) <= Tolerance &&
           abs((INT)GetBValue(Got) - GetBValue(Want)) <= Tolerance;
}

static BOOL
GlassClose(COLORREF Got, COLORREF Want)
{
    return GlassNear(Got, Want, 1);
}

START_TEST(theme_glass)
{
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    PFN_DWM_FLUSH Flush;
    WNDCLASSW Class = { 0 };
    HMODULE DwmApi;
    HWND Back, Glass;
    BOOL Enabled = FALSE;
    COLORREF Pixel, Ink, Expected = GlassExpected();
    HDC Screen;
    HRESULT Hr;

    DwmApi = LoadLibraryW(L"dwmapi.dll");
    IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    Flush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !Flush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    if (FindWindowW(DWM_SETTINGS_CLASS, NULL) == NULL)
    {
        skip("the LiberNT compositor is not running\n");
        return;
    }

    Class.lpfnWndProc = GlassWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmThemeGlass";
    RegisterClassW(&Class);

    Back = GlassCreateWindow(40, 40, 440, GLASS_BACK);
    Glass = GlassCreateWindow(200, 200, 120, GLASS_TINT);
    ok(Back != NULL && Glass != NULL, "Creating the windows failed\n");
    if (Back == NULL || Glass == NULL)
        goto Cleanup;
    SetPropW(Glass, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
    SetPropW(Glass, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
    SetPropW(Glass, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(GLASS_TINT + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(GLASS_TINT + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(GLASS_ALPHA + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(40, 170));
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    ShowWindow(Glass, SW_SHOWNOACTIVATE);
    UpdateWindow(Glass);
    InvalidateRect(Glass, NULL, FALSE);
    UpdateWindow(Glass);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);

    Screen = GetDC(NULL);
    Pixel = GetPixel(Screen, 260, 260);
    ReleaseDC(NULL, Screen);
    ok(GlassClose(Pixel, Expected), "The theme glass centre is 0x%06lx instead of 0x%06lx\n", Pixel, Expected);

    g_InkGlass = Glass;
    InvalidateRect(Glass, NULL, FALSE);
    UpdateWindow(Glass);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
    Screen = GetDC(NULL);
    Ink = GetPixel(Screen, 290, 230);
    ReleaseDC(NULL, Screen);

    g_LayeredGlass = Glass;
    InvalidateRect(Glass, NULL, FALSE);
    UpdateWindow(Glass);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
    Screen = GetDC(NULL);
    Pixel = GetPixel(Screen, 260, 300);
    ok(GlassClose(Pixel, Expected), "Under its own translucent panel layer the theme glass is 0x%06lx instead of "
       "0x%06lx\n", Pixel, Expected);
    Pixel = GetPixel(Screen, 230, 230);
    ok(GlassNear(Pixel, GlassPlateExpected(Expected), 2), "A 36%% white plate on the theme glass is 0x%06lx instead "
       "of 0x%06lx\n", Pixel, GlassPlateExpected(Expected));
    Pixel = GetPixel(Screen, 290, 230);
    ok(Pixel == Ink, "GDI ink over the panel layer is 0x%06lx instead of 0x%06lx as on the bare glass\n", Pixel, Ink);
    ReleaseDC(NULL, Screen);

    g_LayeredGlass = NULL;
    g_InkGlass = NULL;
    InvalidateRect(Glass, NULL, FALSE);
    UpdateWindow(Glass);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
    {
        RECT Sliver = { 60, 52, 62, 68 };
        LONG Offset, Changed = 0;

        InvalidateRect(Glass, &Sliver, FALSE);
        UpdateWindow(Glass);
        Hr = Flush();
        ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
        Screen = GetDC(NULL);
        for (Offset = -50; Offset <= 50; Offset += 5)
            Changed += !GlassClose(GetPixel(Screen, 261 + Offset, 260), Expected);
        ReleaseDC(NULL, Screen);
        ok(Changed == 0, "Repainting a 2 pixel sliver of the glass changed %ld of 21 glass pixels around it\n", Changed);
    }
    {
        COLORREF Opaque, OpaqueInk, Faded, FadedInk, Want;
        double Alpha = GLASS_FADE / 255.0;

        g_EdgeBack = Back;
        g_InkGlass = Glass;
        InvalidateRect(Back, NULL, FALSE);
        UpdateWindow(Back);
        SetWindowLongW(Glass, GWL_EXSTYLE, GetWindowLongW(Glass, GWL_EXSTYLE) | WS_EX_LAYERED);
        ok(SetLayeredWindowAttributes(Glass, 0, 255, LWA_ALPHA), "Making the glass layered failed\n");
        InvalidateRect(Glass, NULL, FALSE);
        UpdateWindow(Glass);
        Hr = Flush();
        ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
        Screen = GetDC(NULL);
        Opaque = GetPixel(Screen, 252, 260);
        OpaqueInk = GetPixel(Screen, 274, 230);
        ReleaseDC(NULL, Screen);
        ok(!GlassNear(Opaque, Expected, 8), "The glass 8 pixels from a backdrop edge is 0x%06lx, as over a plain "
           "backdrop, so its blur does not reach the edge\n", Opaque);

        ok(SetLayeredWindowAttributes(Glass, 0, GLASS_FADE, LWA_ALPHA), "Fading the glass failed\n");
        InvalidateRect(Glass, NULL, FALSE);
        UpdateWindow(Glass);
        Hr = Flush();
        ok(Hr == S_OK, "DwmFlush returned 0x%08lx\n", Hr);
        Screen = GetDC(NULL);
        Faded = GetPixel(Screen, 252, 260);
        FadedInk = GetPixel(Screen, 274, 230);
        ReleaseDC(NULL, Screen);
        Want = RGB(GlassChannel(GetRValue(Opaque) * Alpha + GetRValue(GLASS_BACK) * (1.0 - Alpha)),
                   GlassChannel(GetGValue(Opaque) * Alpha + GetGValue(GLASS_BACK) * (1.0 - Alpha)),
                   GlassChannel(GetBValue(Opaque) * Alpha + GetBValue(GLASS_BACK) * (1.0 - Alpha)));
        ok(GlassClose(Faded, Want), "The glass at window opacity %u is 0x%06lx instead of 0x%06lx, its opaque "
           "0x%06lx over the sharp backdrop 0x%06lx\n", GLASS_FADE, Faded, Want, Opaque, GLASS_BACK);
        Want = RGB(GlassChannel(GetRValue(OpaqueInk) * Alpha + GetRValue(GLASS_EDGE) * (1.0 - Alpha)),
                   GlassChannel(GetGValue(OpaqueInk) * Alpha + GetGValue(GLASS_EDGE) * (1.0 - Alpha)),
                   GlassChannel(GetBValue(OpaqueInk) * Alpha + GetBValue(GLASS_EDGE) * (1.0 - Alpha)));
        ok(GlassClose(FadedInk, Want), "The ink at window opacity %u is 0x%06lx instead of 0x%06lx, its opaque "
           "0x%06lx over the sharp backdrop 0x%06lx\n", GLASS_FADE, FadedInk, Want, OpaqueInk, GLASS_EDGE);
        g_EdgeBack = NULL;
        g_InkGlass = NULL;
    }

Cleanup:
    g_LayeredGlass = NULL;
    g_InkGlass = NULL;
    g_EdgeBack = NULL;
    if (Glass)
        DestroyWindow(Glass);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmThemeGlass", GetModuleHandleW(NULL));
}
