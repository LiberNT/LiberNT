/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the composition of an opaque window moving over another window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>

#define LOWER_X      80
#define LOWER_Y      80
#define LOWER_WIDTH  360
#define LOWER_HEIGHT 260
#define UPPER_X      120
#define UPPER_Y      120
#define UPPER_WIDTH  200
#define UPPER_HEIGHT 150
#define UPPER_SHIFT  60

static const WCHAR LayersClass[] = L"DwmStackOpaqueLayers";

static LRESULT CALLBACK
LayersWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
LayersPump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static HWND
LayersWindow(DWORD Style, int X, int Y, int Width, int Height, COLORREF Color)
{
    HWND Window = CreateWindowExW(0, LayersClass, L"opaque layers", Style, X, Y, Width, Height,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window == NULL)
        return NULL;
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    return Window;
}

static COLORREF
LayersPixel(int X, int Y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Pixel = GetPixel(Screen, X, Y);

    ReleaseDC(NULL, Screen);
    return Pixel;
}

/* The lower window's red, darkened at most by a shadow above it. */
static BOOL
LayersReddish(COLORREF Pixel)
{
    return GetRValue(Pixel) >= 96 && GetRValue(Pixel) > 2 * GetGValue(Pixel) &&
           GetRValue(Pixel) > 2 * GetBValue(Pixel);
}

START_TEST(opaque_layers)
{
    HANDLE SavedOpen = GetPropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION);
    WNDCLASSW Class = {0};
    HWND Lower, Upper;
    RECT Client, Bounds;
    POINT Center;
    COLORREF Pixel;
    HRESULT Hr;

    Class.lpfnWndProc = LayersWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = LayersClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());

    RemovePropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION);
    Lower = LayersWindow(WS_POPUP | WS_VISIBLE, LOWER_X, LOWER_Y, LOWER_WIDTH, LOWER_HEIGHT, RGB(255, 0, 0));
    Upper = LayersWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE, UPPER_X, UPPER_Y, UPPER_WIDTH, UPPER_HEIGHT,
                         RGB(0, 0, 255));
    if (Lower == NULL || Upper == NULL)
    {
        if (Upper)
            DestroyWindow(Upper);
        if (Lower)
            DestroyWindow(Lower);
        UnregisterClassW(LayersClass, Class.hInstance);
        if (SavedOpen)
            SetPropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION, SavedOpen);
        return;
    }
    LayersPump();
    Hr = DwmFlush();
    if (Hr == DWM_E_COMPOSITIONDISABLED)
    {
        skip("Composition is disabled\n");
        DestroyWindow(Upper);
        DestroyWindow(Lower);
        UnregisterClassW(LayersClass, Class.hInstance);
        if (SavedOpen)
            SetPropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION, SavedOpen);
        return;
    }
    ok(SUCCEEDED(Hr), "DwmFlush failed, hr %#lx\n", Hr);

    /* The pixel left of the client's centre is uncovered by the move. */
    GetClientRect(Upper, &Client);
    Center.x = (Client.left + Client.right) / 2;
    Center.y = (Client.top + Client.bottom) / 2;
    ClientToScreen(Upper, &Center);
    Pixel = LayersPixel(Center.x, Center.y);
    ok(Pixel == RGB(0, 0, 255), "client before the move is %#lx\n", Pixel);

    SetWindowPos(Upper, NULL, UPPER_X + UPPER_SHIFT, UPPER_Y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    UpdateWindow(Upper);
    LayersPump();
    ok(SUCCEEDED(DwmFlush()), "DwmFlush failed after the move\n");

    Pixel = LayersPixel(Center.x - UPPER_SHIFT / 2 - 20, Center.y);
    ok(LayersReddish(Pixel), "the area the window left shows %#lx, not the window below\n", Pixel);
    Pixel = LayersPixel(Center.x + UPPER_SHIFT, Center.y);
    ok(Pixel == RGB(0, 0, 255), "client after the move is %#lx\n", Pixel);

    /* The outermost corner pixel lies outside the window's rounded frame. */
    GetWindowRect(Upper, &Bounds);
    Pixel = LayersPixel(Bounds.left, Bounds.top);
    ok(LayersReddish(Pixel), "the corner of the window shows %#lx\n", Pixel);
    Pixel = LayersPixel(Bounds.left - 1, Bounds.bottom + 2);
    ok(LayersReddish(Pixel), "below the window's corner shows %#lx\n", Pixel);

    DestroyWindow(Upper);
    DestroyWindow(Lower);
    UnregisterClassW(LayersClass, Class.hInstance);
    if (SavedOpen)
        SetPropW(GetDesktopWindow(), DWM_PROP_OPEN_TRANSITION, SavedOpen);
}
