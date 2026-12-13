/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a theme glass blurs only the backdrop under its own window, as CSS backdrop-filter does
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>

typedef HRESULT(WINAPI *PFN_DWM_FLUSH)(VOID);

#define EDGE_BACK   RGB(46, 110, 170)
#define EDGE_AROUND RGB(0, 0, 0)
#define EDGE_TINT   RGB(238, 245, 254)
#define EDGE_ALPHA  166
#define EDGE_LEFT   200
#define EDGE_TOP    200
#define EDGE_SIZE   120

static BYTE
Channel(double Value)
{
    return Value <= 0.0 ? 0 : Value >= 255.0 ? 255 : (BYTE)(Value + 0.5);
}

/* The glass over a flat backdrop: the backdrop saturated by 1.7, under the tint at the glass opacity */
static COLORREF
GlassExpected(VOID)
{
    double Red = GetRValue(EDGE_BACK), Green = GetGValue(EDGE_BACK), Blue = GetBValue(EDGE_BACK);
    double Luma = 0.213 * Red + 0.715 * Green + 0.072 * Blue, Alpha = EDGE_ALPHA / 255.0;

    return RGB(Channel(GetRValue(EDGE_TINT) * Alpha + Channel(Luma + (Red - Luma) * 1.7) * (1.0 - Alpha)),
               Channel(GetGValue(EDGE_TINT) * Alpha + Channel(Luma + (Green - Luma) * 1.7) * (1.0 - Alpha)),
               Channel(GetBValue(EDGE_TINT) * Alpha + Channel(Luma + (Blue - Luma) * 1.7) * (1.0 - Alpha)));
}

static BOOL
Near(COLORREF Got, COLORREF Want, INT Tolerance)
{
    return abs((INT)GetRValue(Got) - GetRValue(Want)) <= Tolerance &&
           abs((INT)GetGValue(Got) - GetGValue(Want)) <= Tolerance &&
           abs((INT)GetBValue(Got) - GetBValue(Want)) <= Tolerance;
}

/* The backdrop is flat under the glass and black all around it */
static LRESULT CALLBACK
EdgeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        COLORREF Color = (COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA);
        HBRUSH Brush = CreateSolidBrush(Color == EDGE_BACK ? EDGE_AROUND : Color);
        RECT Under = { EDGE_LEFT - 40, EDGE_TOP - 40, EDGE_LEFT - 40 + EDGE_SIZE, EDGE_TOP - 40 + EDGE_SIZE };

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        if (Color == EDGE_BACK)
        {
            Brush = CreateSolidBrush(EDGE_BACK);
            FillRect(Dc, &Under, Brush);
            DeleteObject(Brush);
        }
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateSquare(INT X, INT Y, INT Size, COLORREF Color)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmGlassEdge", L"", WS_POPUP, X, Y, Size, Size,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    if (Window)
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    return Window;
}

START_TEST(glass_edge)
{
    static const POINT Points[] = { { 60, 60 }, { 3, 60 }, { 116, 60 }, { 60, 3 }, { 60, 116 }, { 10, 10 } };
    PFN_DWM_FLUSH pFlush = (PFN_DWM_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WNDCLASSW Class = { 0, EdgeProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"DwmGlassEdge" };
    COLORREF Expected = GlassExpected(), Pixel;
    HWND Desktop = GetDesktopWindow(), Back, Glass;
    HANDLE SavedClip = GetPropW(Desktop, DWM_PROP_GLASS_CLIP);
    UINT Index;
    HDC Screen;

    ok(pFlush != NULL, "dwmapi misses DwmFlush\n");
    if (!pFlush)
        return;
    RegisterClassW(&Class);
    Back = CreateSquare(40, 40, 440, EDGE_BACK);
    Glass = CreateSquare(EDGE_LEFT, EDGE_TOP, EDGE_SIZE, EDGE_TINT);
    ok(Back && Glass, "The windows could not be created\n");
    if (!Back || !Glass)
        goto Done;
    SetPropW(Glass, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
    SetPropW(Glass, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
    SetPropW(Glass, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(EDGE_TINT + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(EDGE_TINT + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(EDGE_ALPHA + 1));
    SetPropW(Glass, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(40, 170));
    ok(SetPropW(Desktop, DWM_PROP_GLASS_CLIP, (HANDLE)1), "The CSS glass blur could not be requested\n");
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    ShowWindow(Glass, SW_SHOWNOACTIVATE);
    UpdateWindow(Glass);
    pFlush();

    Screen = GetDC(NULL);
    for (Index = 0; Index < _countof(Points); Index++)
    {
        Pixel = GetPixel(Screen, EDGE_LEFT + Points[Index].x, EDGE_TOP + Points[Index].y);
        ok(Near(Pixel, Expected, 2), "At %ld,%ld the glass is 0x%06lx instead of 0x%06lx: it blurs in what lies outside "
           "its window\n", Points[Index].x, Points[Index].y, Pixel, Expected);
    }
    ReleaseDC(NULL, Screen);

    /* Other themes keep the system blur, which reads the backdrop around the window too */
    RemovePropW(Desktop, DWM_PROP_GLASS_CLIP);
    pFlush();
    Screen = GetDC(NULL);
    Pixel = GetPixel(Screen, EDGE_LEFT + 3, EDGE_TOP + 60);
    ReleaseDC(NULL, Screen);
    ok(!Near(Pixel, Expected, 8), "Without the CSS blur the glass edge is 0x%06lx, as if the backdrop around it were "
       "flat\n", Pixel);

Done:
    if (SavedClip)
        SetPropW(Desktop, DWM_PROP_GLASS_CLIP, SavedClip);
    else
        RemovePropW(Desktop, DWM_PROP_GLASS_CLIP);
    if (Glass)
        DestroyWindow(Glass);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
