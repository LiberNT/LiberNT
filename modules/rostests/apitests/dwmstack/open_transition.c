/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the window-open transition a theme publishes: scale and fade along its curve
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <math.h>
#include <libernt/dwmframe.h>

typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);

#define OPEN_BACK   RGB(200, 40, 40)
#define OPEN_FACE   RGB(30, 60, 160)
#define OPEN_SCALE  940
#define OPEN_MS     280

static PFN_DWM_FLUSH g_OpenFlush;

static LRESULT CALLBACK
OpenWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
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

static double
OpenAxis(double t, double p1, double p2)
{
    return 3.0 * (1.0 - t) * (1.0 - t) * t * p1 + 3.0 * (1.0 - t) * t * t * p2 + t * t * t;
}

static double
OpenCurve(double x)
{
    double Low = 0.0, High = 1.0;

    for (int i = 0; i < 60; i++)
    {
        double Mid = (Low + High) / 2.0;

        if (OpenAxis(Mid, 26.0 / 255.0, 51.0 / 255.0) < x)
            Low = Mid;
        else
            High = Mid;
    }
    return OpenAxis(Low, 230.0 / 255.0, 1.0);
}

static COLORREF
OpenRead(LONG x, LONG y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = GetPixel(Screen, x, y);

    ReleaseDC(NULL, Screen);
    return Color;
}

static BOOL
OpenNear(COLORREF Seen, COLORREF Want, INT Tolerance)
{
    return abs(GetRValue(Seen) - GetRValue(Want)) <= Tolerance && abs(GetGValue(Seen) - GetGValue(Want)) <= Tolerance &&
           abs(GetBValue(Seen) - GetBValue(Want)) <= Tolerance;
}

static VOID
OpenCheck(HWND Window, UINT Progress)
{
    double Level = OpenCurve(Progress / 1000.0), Scale = OPEN_SCALE / 1000.0 + (1.0 - OPEN_SCALE / 1000.0) * Level;
    BYTE Alpha = (BYTE)(255.0 * Level);
    RECT Frame, Client;
    POINT Centre, Edge;
    COLORREF Seen, Want;
    LONG ScaledRight;

    SetPropW(Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)(Progress + 1));
    ok(g_OpenFlush() == S_OK, "DwmFlush failed\n");
    GetWindowRect(Window, &Frame);
    GetClientRect(Window, &Client);
    Centre.x = Client.right / 2;
    Centre.y = Client.bottom / 2;
    ClientToScreen(Window, &Centre);
    Edge.x = Client.right - 2;
    Edge.y = Client.bottom / 2;
    ClientToScreen(Window, &Edge);
    Want = RGB((GetRValue(OPEN_FACE) * Alpha + GetRValue(OPEN_BACK) * (255 - Alpha)) / 255,
               (GetGValue(OPEN_FACE) * Alpha + GetGValue(OPEN_BACK) * (255 - Alpha)) / 255,
               (GetBValue(OPEN_FACE) * Alpha + GetBValue(OPEN_BACK) * (255 - Alpha)) / 255);
    Seen = OpenRead(Centre.x, Centre.y);
    ok(OpenNear(Seen, Want, 4), "At %u.%u%% of the open transition the window centre shows 0x%06lx instead of 0x%06lx "
       "(alpha %u)\n", Progress / 10, Progress % 10, Seen, Want, Alpha);
    ScaledRight = (Frame.left + Frame.right) / 2 + (LONG)floor((Frame.right - Frame.left) / 2.0 * Scale);
    if (Edge.x >= ScaledRight + 1)
    {
        Seen = OpenRead(Edge.x, Edge.y);
        ok(Seen == OPEN_BACK, "At %u.%u%% of the open transition the window, scaled to %.3f, still covers x %ld (0x%06lx)\n",
           Progress / 10, Progress % 10, Scale, Edge.x, Seen);
    }
}

START_TEST(open_transition)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled =
        DwmApi ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    ANIMATIONINFO Saved = { sizeof(Saved) }, Animate = { sizeof(Animate), 1 };
    HWND Desktop = GetDesktopWindow(), Back = NULL, Window = NULL, Popup = NULL;
    WNDCLASSW Class = { 0 };
    BOOL Enabled = FALSE;
    POINT Centre;
    RECT Client;
    COLORREF Seen;

    g_OpenFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    if (!IsCompositionEnabled || !g_OpenFlush || FAILED(IsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animate), &Animate, 0);
    Class.lpfnWndProc = OpenWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"DwmOpenTransition";
    RegisterClassW(&Class);
    ok(SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, (HANDLE)(ULONG_PTR)DWM_OPEN_TRANSITION_PACK(OPEN_SCALE, OPEN_MS)) &&
           SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(26, 230, 51, 255)),
       "The open transition could not be published\n");
    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DwmOpenTransition", L"", WS_POPUP, 150, 150, 600, 400,
                           NULL, NULL, Class.hInstance, NULL);
    Window = CreateWindowExW(WS_EX_TOPMOST, L"DwmOpenTransition", L"Open transition", WS_OVERLAPPEDWINDOW, 250, 230, 400,
                             250, NULL, NULL, Class.hInstance, NULL);
    Popup = CreateWindowExW(WS_EX_TOPMOST, L"DwmOpenTransition", L"", WS_POPUP, 660, 160, 60, 60, NULL, NULL,
                            Class.hInstance, NULL);
    ok(Back && Window && Popup, "Creating the windows failed\n");
    if (!Back || !Window || !Popup)
        goto Cleanup;
    SetWindowLongPtrW(Back, GWLP_USERDATA, (LONG_PTR)OPEN_BACK);
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)OPEN_FACE);
    SetWindowLongPtrW(Popup, GWLP_USERDATA, (LONG_PTR)OPEN_FACE);
    ShowWindow(Back, SW_SHOWNOACTIVATE);
    UpdateWindow(Back);
    ok(g_OpenFlush() == S_OK, "DwmFlush failed\n");

    SetPropW(Window, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)1);
    SetPropW(Popup, DWM_PROP_TRANSITION_PROGRESS, (HANDLE)(ULONG_PTR)1);
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    ShowWindow(Popup, SW_SHOWNOACTIVATE);
    UpdateWindow(Popup);
    OpenCheck(Window, 0);
    OpenCheck(Window, 50);
    OpenCheck(Window, 100);
    OpenCheck(Window, 500);
    OpenCheck(Window, 1000);
    GetClientRect(Popup, &Client);
    Centre.x = Client.right / 2;
    Centre.y = Client.bottom / 2;
    ClientToScreen(Popup, &Centre);
    Seen = OpenRead(Centre.x, Centre.y);
    ok(Seen == OPEN_FACE, "A popup without a caption opened through the transition: its centre shows 0x%06lx\n", Seen);

Cleanup:
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE);
    if (Popup)
        DestroyWindow(Popup);
    if (Window)
        DestroyWindow(Window);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(L"DwmOpenTransition", GetModuleHandleW(NULL));
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
}
