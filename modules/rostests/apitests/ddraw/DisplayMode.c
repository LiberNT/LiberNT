/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IDirectDraw7::SetDisplayMode changes the screen, and an exclusive window covers it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

static LONG OriginalWidth, OriginalHeight;

#define CheckScreen(Width, Height) CheckScreen_(__LINE__, Width, Height)
static void CheckScreen_(int Line, LONG Width, LONG Height)
{
    DEVMODEW Mode = { .dmSize = sizeof(Mode) };
    MONITORINFO Info = { sizeof(Info) };
    POINT Origin = { 0, 0 };

    ok_(__FILE__, Line)(GetSystemMetrics(SM_CXSCREEN) == Width && GetSystemMetrics(SM_CYSCREEN) == Height,
        "The metrics are %dx%d, expected %ldx%ld\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), Width, Height);
    ok_(__FILE__, Line)(EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode), "No current mode\n");
    ok_(__FILE__, Line)((LONG)Mode.dmPelsWidth == Width && (LONG)Mode.dmPelsHeight == Height,
        "The mode is %lux%lu, expected %ldx%ld\n", Mode.dmPelsWidth, Mode.dmPelsHeight, Width, Height);
    ok_(__FILE__, Line)(GetMonitorInfoW(MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY), &Info), "No monitor\n");
    ok_(__FILE__, Line)(Info.rcMonitor.right == Width && Info.rcMonitor.bottom == Height, "The monitor is %s\n",
        wine_dbgstr_rect(&Info.rcMonitor));
}

#define CheckWindow(Window, Width, Height) CheckWindow_(__LINE__, Window, Width, Height)
static void CheckWindow_(int Line, HWND Window, LONG Width, LONG Height)
{
    RECT Rect, Expected = { 0, 0, Width, Height };

    GetWindowRect(Window, &Rect);
    ok_(__FILE__, Line)(EqualRect(&Rect, &Expected), "The window is at %s, expected %s\n", wine_dbgstr_rect(&Rect),
        wine_dbgstr_rect(&Expected));
}

static BOOL FindSmallerMode(DEVMODEW *Found)
{
    DEVMODEW Mode = { .dmSize = sizeof(Mode) };
    DWORD Index;

    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); ++Index)
    {
        if (Mode.dmBitsPerPel == 32 && Mode.dmPelsWidth >= 640 && Mode.dmPelsHeight >= 480 &&
            (LONG)Mode.dmPelsWidth < OriginalWidth && (LONG)Mode.dmPelsHeight < OriginalHeight)
        {
            *Found = Mode;
            return TRUE;
        }
    }
    return FALSE;
}

static HRESULT WINAPI CountUnusable(DDSURFACEDESC2 *Description, void *Context)
{
    DEVMODEW Mode = { .dmSize = sizeof(Mode) };
    LONG Widest = 0;
    DWORD Index;

    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); ++Index)
        Widest = max(Widest, (LONG)Mode.dmPelsWidth);
    if ((LONG)Description->dwWidth > Widest)
        ++*(ULONG *)Context;
    return DDENUMRET_OK;
}

static void PumpMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static IDirectDraw7 *Create(void)
{
    IDirectDraw7 *DirectDraw = NULL;
    HRESULT Result = DirectDrawCreateEx(NULL, (void **)&DirectDraw, &IID_IDirectDraw7, NULL);

    ok(Result == DD_OK, "DirectDrawCreateEx: %#lx\n", Result);
    return DirectDraw;
}

static UINT Order, MovingAt, DisplayChangeAt, PaintAt;

static LRESULT CALLBACK OrderProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_WINDOWPOSCHANGING && !MovingAt)
        MovingAt = ++Order;
    if (Message == WM_DISPLAYCHANGE && !DisplayChangeAt)
        DisplayChangeAt = ++Order;
    if (Message == WM_PAINT && !PaintAt)
        PaintAt = ++Order;
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void ForgetMessages(void)
{
    PumpMessages();
    Order = MovingAt = DisplayChangeAt = PaintAt = 0;
}

static void ExpectMoveThenChange(UINT Step)
{
    ok(MovingAt == 1, "Step %u: the window moved as message %u\n", Step, MovingAt);
    ok(DisplayChangeAt > MovingAt, "Step %u: WM_DISPLAYCHANGE came as message %u\n", Step, DisplayChangeAt);
}

static void TestWindowMessages(void)
{
    WNDCLASSW Class = { .lpfnWndProc = OrderProc, .lpszClassName = L"ddraw_mode_order" };
    DDSURFACEDESC2 Description;
    IDirectDrawSurface7 *Primary;
    IDirectDraw7 *DirectDraw;
    RECT Rect, Normal = { 20, 30, 220, 220 };
    DEVMODEW Smaller;
    HRESULT Result;
    HWND Window;

    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    Window = CreateWindowW(L"ddraw_mode_order", L"order", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_MAXIMIZE, 20, 30, 200, 190,
                           NULL, NULL, NULL, NULL);
    ok(Window != NULL, "No window\n");
    DirectDraw = Create();
    if (DirectDraw == NULL)
        return;
    ShowWindow(Window, SW_MAXIMIZE);
    ok(IsZoomed(Window), "The window is not maximized\n");

    Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(Result == DD_OK, "SetCooperativeLevel: %#lx\n", Result);
    ok(!IsZoomed(Window), "The window is still maximized\n");
    GetWindowRect(Window, &Rect);
    ok(EqualRect(&Rect, &Normal), "The window is at %s, expected %s\n", wine_dbgstr_rect(&Rect), wine_dbgstr_rect(&Normal));

    memset(&Description, 0, sizeof(Description));
    Description.dwSize = sizeof(Description);
    Description.dwFlags = DDSD_CAPS;
    Description.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    Result = IDirectDraw7_CreateSurface(DirectDraw, &Description, &Primary, NULL);
    ok(Result == DD_OK, "CreateSurface: %#lx\n", Result);

    if (!FindSmallerMode(&Smaller))
    {
        skip("The display has one mode\n");
        IDirectDrawSurface7_Release(Primary);
        IDirectDraw7_Release(DirectDraw);
        DestroyWindow(Window);
        UnregisterClassW(L"ddraw_mode_order", NULL);
        return;
    }
    ForgetMessages();
    Result = IDirectDraw7_SetDisplayMode(DirectDraw, Smaller.dmPelsWidth, Smaller.dmPelsHeight, 32, 0, 0);
    ok(Result == DD_OK, "SetDisplayMode: %#lx\n", Result);
    ExpectMoveThenChange(1);

    ForgetMessages();
    ok(IDirectDrawSurface7_Release(Primary) == 0, "The primary has references left\n");
    PumpMessages();
    ok(PaintAt != 0, "The window is not painted after the primary is gone\n");

    ForgetMessages();
    Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, DDSCL_NORMAL);
    ok(Result == DD_OK, "SetCooperativeLevel(NORMAL): %#lx\n", Result);
    ExpectMoveThenChange(2);
    ok(!(GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_TOPMOST), "The window is still topmost\n");
    CheckWindow(Window, OriginalWidth, OriginalHeight);
    CheckScreen(OriginalWidth, OriginalHeight);

    IDirectDraw7_Release(DirectDraw);
    DestroyWindow(Window);
    UnregisterClassW(L"ddraw_mode_order", NULL);
}

START_TEST(DisplayMode)
{
    IDirectDraw7 *DirectDraw;
    DDSURFACEDESC2 Description;
    DEVMODEW Smaller;
    ULONG Unusable = 0;
    HRESULT Result;
    HWND Window;

    OriginalWidth = GetSystemMetrics(SM_CXSCREEN);
    OriginalHeight = GetSystemMetrics(SM_CYSCREEN);
    TestWindowMessages();
    Window = CreateWindowW(L"static", L"mode", WS_POPUP | WS_VISIBLE, 20, 30, 100, 90, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "No window\n");
    DirectDraw = Create();
    if (DirectDraw == NULL)
        return;

    Result = IDirectDraw7_EnumDisplayModes(DirectDraw, 0, NULL, &Unusable, CountUnusable);
    ok(Result == DD_OK, "EnumDisplayModes: %#lx\n", Result);
    ok(Unusable == 0, "%lu modes are wider than the display can show\n", Unusable);

    Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(Result == DD_OK, "SetCooperativeLevel: %#lx\n", Result);
    CheckWindow(Window, OriginalWidth, OriginalHeight);
    CheckScreen(OriginalWidth, OriginalHeight);

    Result = IDirectDraw7_SetDisplayMode(DirectDraw, 12345, 6789, 32, 0, 0);
    ok(Result == DDERR_UNSUPPORTED, "An impossible mode: %#lx\n", Result);
    Result = IDirectDraw7_SetDisplayMode(DirectDraw, 0, 0, 32, 0, 0);
    ok(Result == DDERR_UNSUPPORTED, "A mode without a size: %#lx\n", Result);
    Result = IDirectDraw7_SetDisplayMode(DirectDraw, OriginalWidth, OriginalHeight, 7, 0, 0);
    ok(Result == DDERR_UNSUPPORTED, "A mode with 7 bits per pixel: %#lx\n", Result);
    CheckScreen(OriginalWidth, OriginalHeight);

    if (!FindSmallerMode(&Smaller))
    {
        skip("The display has no smaller mode\n");
        IDirectDraw7_Release(DirectDraw);
        DestroyWindow(Window);
        return;
    }

    Result = IDirectDraw7_SetDisplayMode(DirectDraw, Smaller.dmPelsWidth, Smaller.dmPelsHeight, 32, 0, 0);
    ok(Result == DD_OK, "SetDisplayMode: %#lx\n", Result);
    CheckScreen(Smaller.dmPelsWidth, Smaller.dmPelsHeight);
    CheckWindow(Window, Smaller.dmPelsWidth, Smaller.dmPelsHeight);
    memset(&Description, 0, sizeof(Description));
    Description.dwSize = sizeof(Description);
    Result = IDirectDraw7_GetDisplayMode(DirectDraw, &Description);
    ok(Result == DD_OK, "GetDisplayMode: %#lx\n", Result);
    ok(Description.dwWidth == Smaller.dmPelsWidth && Description.dwHeight == Smaller.dmPelsHeight,
       "DirectDraw has %lux%lu\n", Description.dwWidth, Description.dwHeight);

    if (SetForegroundWindow(Window) && GetForegroundWindow() == Window)
    {
        SetForegroundWindow(GetDesktopWindow());
        PumpMessages();
        CheckScreen(OriginalWidth, OriginalHeight);
        ok(IsIconic(Window), "The window is not minimized\n");
        Result = IDirectDraw7_TestCooperativeLevel(DirectDraw);
        ok(Result == DDERR_NOEXCLUSIVEMODE, "TestCooperativeLevel without the focus: %#lx\n", Result);

        ShowWindow(Window, SW_RESTORE);
        SetForegroundWindow(Window);
        PumpMessages();
        CheckScreen(Smaller.dmPelsWidth, Smaller.dmPelsHeight);
        CheckWindow(Window, Smaller.dmPelsWidth, Smaller.dmPelsHeight);
        Result = IDirectDraw7_TestCooperativeLevel(DirectDraw);
        ok(Result == DD_OK, "TestCooperativeLevel with the focus: %#lx\n", Result);
    }
    else
    {
        skip("The window cannot have the focus\n");
    }

    Result = IDirectDraw7_RestoreDisplayMode(DirectDraw);
    ok(Result == DD_OK, "RestoreDisplayMode: %#lx\n", Result);
    CheckScreen(OriginalWidth, OriginalHeight);
    CheckWindow(Window, OriginalWidth, OriginalHeight);

    Result = IDirectDraw7_SetDisplayMode(DirectDraw, Smaller.dmPelsWidth, Smaller.dmPelsHeight, 32, 0, 0);
    ok(Result == DD_OK, "SetDisplayMode: %#lx\n", Result);
    Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, DDSCL_NORMAL);
    ok(Result == DD_OK, "SetCooperativeLevel(NORMAL): %#lx\n", Result);
    CheckScreen(OriginalWidth, OriginalHeight);

    Result = IDirectDraw7_SetCooperativeLevel(DirectDraw, Window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(Result == DD_OK, "SetCooperativeLevel: %#lx\n", Result);
    Result = IDirectDraw7_SetDisplayMode(DirectDraw, Smaller.dmPelsWidth, Smaller.dmPelsHeight, 16, 0, 0);
    ok(Result == DD_OK, "A 16 bit mode: %#lx\n", Result);
    CheckScreen(Smaller.dmPelsWidth, Smaller.dmPelsHeight);
    IDirectDraw7_Release(DirectDraw);
    CheckScreen(OriginalWidth, OriginalHeight);
    DestroyWindow(Window);
}
