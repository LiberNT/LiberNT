/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that windows take the corner radius a theme publishes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <libernt/dwmframe.h>
#include <libernt/lntspi.h>

#define CORNER_LEFT   100
#define CORNER_TOP    60
#define CORNER_WIDTH  400
#define CORNER_HEIGHT 240
#define CORNER_BACK   RGB(255, 0, 255)

static LRESULT CALLBACK
CornerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
    {
        HBRUSH Brush = CreateSolidBrush(GetWindowLongPtrW(Window, GWLP_USERDATA) ? CORNER_BACK : RGB(255, 255, 255));
        RECT Rect;

        GetClientRect(Window, &Rect);
        FillRect((HDC)wParam, &Rect, Brush);
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* How far down the left edge, in the bottom left corner, the backdrop shows: the radius the window is drawn with */
static LONG
CornerRows(VOID)
{
    HRESULT Result = DwmFlush();
    LONG Rows = 0;
    HDC Screen;

    ok(Result == S_OK, "DwmFlush failed: %08lx\n", Result);
    Screen = GetDC(NULL);
    while (Rows < CORNER_HEIGHT / 2 &&
           GetPixel(Screen, CORNER_LEFT + Rows, CORNER_TOP + CORNER_HEIGHT - 1 - Rows) == CORNER_BACK)
        Rows++;
    ReleaseDC(NULL, Screen);
    return Rows;
}

/* The diagonal of a corner of radius r leaves r * (1 - 1 / sqrt(2)) pixels outside the arc */
static VOID
CheckCorner(ULONG Radius, PCSTR Name)
{
    LONG Expected = (LONG)(Radius * GetDpiForSystem() / 96 * 293 / 1000), Rows = CornerRows();

    ok(labs(Rows - Expected) <= 1, "%s: %ld px of the corner's diagonal show the backdrop instead of %ld\n", Name, Rows,
       Expected);
}

START_TEST(theme_corners)
{
    WNDCLASSW Class = { 0, CornerProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"DwmThemeCorners" };
    LNTWINDOWSHADOW Saved = { sizeof(Saved) }, Shadow = { sizeof(Shadow) };
    DWM_WINDOW_CORNER_PREFERENCE Preference = DWMWCP_DONOTROUND;
    HWND Desktop = GetDesktopWindow(), Back, Window = NULL;
    HANDLE SavedRadius = GetPropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS);
    HANDLE SavedOpen = GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    BOOL HaveSaved, Composed = FALSE;
    HRESULT Result;

    if (DwmIsCompositionEnabled(&Composed) != S_OK || !Composed || !IsThemeActive())
    {
        skip("Window corners are round only on a composed and themed desktop\n");
        return;
    }
    HaveSaved = SystemParametersInfoW(SPI_GETLNTWINDOWSHADOW, 0, &Saved, 0);
    ok(HaveSaved, "SPI_GETLNTWINDOWSHADOW failed, error %lu\n", GetLastError());
    Shadow.bNone = TRUE;
    ok(SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Shadow, 0), "The shadow could not be turned off, error %lu\n",
       GetLastError());
    RemovePropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS);
    RemovePropW(Desktop, DWM_PROP_OPEN_TRANSITION);
    RegisterClassW(&Class);
    Back = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"", WS_POPUP, 0, 0, GetSystemMetrics(SM_CXSCREEN),
                           GetSystemMetrics(SM_CYSCREEN), NULL, NULL, Class.hInstance, NULL);
    if (Back)
    {
        SetWindowLongPtrW(Back, GWLP_USERDATA, 1);
        ShowWindow(Back, SW_SHOW);
        UpdateWindow(Back);
        Window = CreateWindowExW(0, Class.lpszClassName, L"Corners", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CORNER_LEFT,
                                 CORNER_TOP, CORNER_WIDTH, CORNER_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    }
    ok(Back && Window, "The test windows could not be created\n");
    if (!Back || !Window)
        goto Done;
    SetForegroundWindow(Window);
    UpdateWindow(Window);
    CheckCorner(DWM_CORNER_RADIUS_96, "No theme radius");
    ok(SetPropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS, (HANDLE)16), "The radius could not be published\n");
    CheckCorner(16, "A 16 px theme radius");
    SetPropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS, (HANDLE)32);
    CheckCorner(32, "A 32 px theme radius");
    Result = DwmSetWindowAttribute(Window, DWMWA_WINDOW_CORNER_PREFERENCE, &Preference, sizeof(Preference));
    ok(Result == S_OK, "DWMWA_WINDOW_CORNER_PREFERENCE failed: %08lx\n", Result);
    CheckCorner(0, "A window that asks for square corners");
    Preference = DWMWCP_ROUND;
    DwmSetWindowAttribute(Window, DWMWA_WINDOW_CORNER_PREFERENCE, &Preference, sizeof(Preference));
    CheckCorner(32, "A window that asks for round corners");
    Preference = DWMWCP_ROUNDSMALL;
    DwmSetWindowAttribute(Window, DWMWA_WINDOW_CORNER_PREFERENCE, &Preference, sizeof(Preference));
    CheckCorner(DWM_CORNER_RADIUS_SMALL_96, "A window that asks for small corners");
    Preference = DWMWCP_DEFAULT;
    DwmSetWindowAttribute(Window, DWMWA_WINDOW_CORNER_PREFERENCE, &Preference, sizeof(Preference));
    SetPropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS, (HANDLE)(ULONG_PTR)(DWM_CORNER_RADIUS_MAX + 1));
    CheckCorner(DWM_CORNER_RADIUS_96, "A radius over the limit");
    RemovePropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS);
    CheckCorner(DWM_CORNER_RADIUS_96, "A removed theme radius");

Done:
    if (Window)
        DestroyWindow(Window);
    if (Back)
        DestroyWindow(Back);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (SavedRadius)
        SetPropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS, SavedRadius);
    else
        RemovePropW(Desktop, DWM_PROP_THEME_CORNER_RADIUS);
    if (SavedOpen)
        SetPropW(Desktop, DWM_PROP_OPEN_TRANSITION, SavedOpen);
    if (HaveSaved)
        SystemParametersInfoW(SPI_SETLNTWINDOWSHADOW, 0, &Saved, 0);
}
