/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that SetWindowPlacement keeps a maximized top-level window where maximizing put it
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include "precomp.h"

static void Pump(void)
{
    MSG msg;

    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&msg);
}

static void TestPlacement(const char *Name, BOOL SetMaxPosition, LONG x, LONG y)
{
    WINDOWPLACEMENT wp = { sizeof(wp) };
    RECT rcBefore, rcAfter;
    HWND hwnd;

    hwnd = CreateWindowExW(0, L"SetWindowPlacementMaximized", NULL, WS_OVERLAPPEDWINDOW, 100, 100, 500, 400,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hwnd != NULL, "%s: CreateWindowExW failed, error %lu\n", Name, GetLastError());
    if (!hwnd)
        return;
    ShowWindow(hwnd, SW_MAXIMIZE);
    Pump();
    GetWindowRect(hwnd, &rcBefore);

    ok(GetWindowPlacement(hwnd, &wp), "%s: GetWindowPlacement failed\n", Name);
    ok(wp.showCmd == SW_SHOWMAXIMIZED, "%s: showCmd %u\n", Name, wp.showCmd);
    ok(wp.ptMaxPosition.x == -1 && wp.ptMaxPosition.y == -1, "%s: ptMaxPosition (%ld,%ld) before\n", Name,
       wp.ptMaxPosition.x, wp.ptMaxPosition.y);
    if (SetMaxPosition)
    {
        wp.ptMaxPosition.x = x;
        wp.ptMaxPosition.y = y;
    }
    ok(SetWindowPlacement(hwnd, &wp), "%s: SetWindowPlacement failed, error %lu\n", Name, GetLastError());
    Pump();

    GetWindowRect(hwnd, &rcAfter);
    ok(EqualRect(&rcBefore, &rcAfter), "%s: window moved from (%ld,%ld)-(%ld,%ld) to (%ld,%ld)-(%ld,%ld)\n", Name,
       rcBefore.left, rcBefore.top, rcBefore.right, rcBefore.bottom,
       rcAfter.left, rcAfter.top, rcAfter.right, rcAfter.bottom);
    ok(IsZoomed(hwnd), "%s: the window is no longer maximized\n", Name);
    ok(GetWindowPlacement(hwnd, &wp), "%s: GetWindowPlacement failed\n", Name);
    ok(wp.ptMaxPosition.x == -1 && wp.ptMaxPosition.y == -1, "%s: ptMaxPosition (%ld,%ld) after\n", Name,
       wp.ptMaxPosition.x, wp.ptMaxPosition.y);
    DestroyWindow(hwnd);
}

static HWND CreateTestWindow(DWORD Style)
{
    HWND Window = CreateWindowExW(0, L"SetWindowPlacementMaximized", NULL, WS_OVERLAPPEDWINDOW, 124, 111, 450, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Window && !(Style & WS_CAPTION))
        SetWindowLongW(Window, GWL_STYLE, GetWindowLongW(Window, GWL_STYLE) & ~WS_CAPTION);
    return Window;
}

static void TestShowMaximized(DWORD Style, BOOL Visible)
{
    WINDOWPLACEMENT wp = { sizeof(wp) };
    RECT Expected, Initial, Actual;
    HWND Window;

    Window = CreateTestWindow(Style);
    if (!Window)
        return;
    ShowWindow(Window, SW_MAXIMIZE);
    ok(GetWindowRect(Window, &Expected), "GetWindowRect failed\n");
    DestroyWindow(Window);

    Window = CreateTestWindow(Style);
    if (!Window)
        return;
    if (Visible)
        ShowWindow(Window, SW_SHOW);
    SetWindowLongW(Window, GWL_STYLE, GetWindowLongW(Window, GWL_STYLE) | WS_MAXIMIZE);
    ok(SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED), "Frame change failed\n");
    ok(IsZoomed(Window), "Maximize style missing\n");
    ok((GetWindowLongW(Window, GWL_STYLE) & WS_CAPTION) == (Style & WS_CAPTION), "Wrong caption style\n");
    ok(GetWindowRect(Window, &Initial), "GetWindowRect failed\n");
    ok(GetWindowPlacement(Window, &wp), "GetWindowPlacement failed\n");
    ok(wp.ptMaxPosition.x == Initial.left && wp.ptMaxPosition.y == Initial.top,
       "Initial maximum position (%ld,%ld)\n", wp.ptMaxPosition.x, wp.ptMaxPosition.y);
    if (Visible)
        Expected = Initial;

    ok(!!ShowWindow(Window, SW_MAXIMIZE) == Visible, "Wrong previous visibility\n");
    ok(IsWindowVisible(Window) && IsZoomed(Window), "Expected a visible maximized window\n");
    ok(GetWindowRect(Window, &Actual), "GetWindowRect failed\n");
    ok(EqualRect(&Actual, &Expected), "Style %#lx visible %d got %s, expected %s\n", Style, Visible, wine_dbgstr_rect(&Actual), wine_dbgstr_rect(&Expected));
    ok(GetWindowPlacement(Window, &wp), "GetWindowPlacement failed\n");
    if (!Visible)
        ok(wp.ptMaxPosition.x == -1 && wp.ptMaxPosition.y == -1, "Stale maximum position (%ld,%ld)\n", wp.ptMaxPosition.x, wp.ptMaxPosition.y);
    DestroyWindow(Window);
}

START_TEST(SetWindowPlacementMaximized)
{
    WNDCLASSW wc = { 0 };

    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SetWindowPlacementMaximized";
    RegisterClassW(&wc);

    TestPlacement("round trip", FALSE, 0, 0);
    TestPlacement("origin", TRUE, 0, 0);
    TestPlacement("offset", TRUE, 200, 150);
    TestShowMaximized(WS_OVERLAPPEDWINDOW & ~WS_CAPTION, FALSE);
    TestShowMaximized(WS_OVERLAPPEDWINDOW, FALSE);
    TestShowMaximized(WS_OVERLAPPEDWINDOW, TRUE);

    UnregisterClassW(wc.lpszClassName, wc.hInstance);
}
