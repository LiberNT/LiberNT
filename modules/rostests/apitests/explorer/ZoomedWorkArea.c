/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The taskbar places maximized windows by the work area, wherever they were before
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winuser.h>

static LONG s_Limit;

static LRESULT CALLBACK
ZoomedProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_GETMINMAXINFO && s_Limit)
        ((MINMAXINFO *)lParam)->ptMaxSize.x = s_Limit;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
DrainMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void
CheckPlaced(PCSTR Step, HWND Tray, UINT Message, WPARAM wParam, LPARAM lParam, HWND Window, const RECT *Placed,
            const RECT *WorkBefore, const RECT *Reserved, const RECT *Expected)
{
    RECT Rect, Work;

    SetWindowPos(Window, NULL, Placed->left, Placed->top, Placed->right - Placed->left, Placed->bottom - Placed->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, (PVOID)WorkBefore, 0), "%s: SPI_SETWORKAREA failed with %lu\n", Step,
       GetLastError());
    SendMessageW(Tray, Message, wParam, lParam);
    DrainMessages();
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    GetWindowRect(Window, &Rect);
    ok(EqualRect(&Work, Reserved), "%s: the work area is %s instead of %s\n", Step, wine_dbgstr_rect(&Work),
       wine_dbgstr_rect(Reserved));
    ok(IsZoomed(Window), "%s: the window is no longer maximized\n", Step);
    ok(EqualRect(&Rect, Expected), "%s: the maximized window is at %s instead of %s\n", Step, wine_dbgstr_rect(&Rect),
       wine_dbgstr_rect(Expected));
}

START_TEST(ZoomedWorkArea)
{
    WNDCLASSW Class = { 0, ZoomedProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"ZoomedWorkArea" };
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Window;
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Reserved, Zoomed, Full, Limited;
    LPARAM Screen;

    if (!Tray)
    {
        skip("no taskbar\n");
        return;
    }
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    Reserved = Monitor.rcWork;
    if (EqualRect(&Reserved, &Monitor.rcMonitor))
    {
        skip("the taskbar reserves no work area\n");
        return;
    }
    Screen = MAKELPARAM(GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, L"ZoomedWorkArea", L"Work area", WS_OVERLAPPEDWINDOW, 100, 100, 300, 200, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (!Window)
        return;
    ShowWindow(Window, SW_SHOWMAXIMIZED);
    DrainMessages();
    GetWindowRect(Window, &Zoomed);
    Full.left = Zoomed.left + Monitor.rcMonitor.left - Reserved.left;
    Full.top = Zoomed.top + Monitor.rcMonitor.top - Reserved.top;
    Full.right = Zoomed.right + Monitor.rcMonitor.right - Reserved.right;
    Full.bottom = Zoomed.bottom + Monitor.rcMonitor.bottom - Reserved.bottom;

    CheckPlaced("resize, window in place", Tray, WM_SIZE, SIZE_RESTORED, 0, Window, &Zoomed, &Monitor.rcMonitor,
                &Reserved, &Zoomed);
    CheckPlaced("resize, window on the full screen", Tray, WM_SIZE, SIZE_RESTORED, 0, Window, &Full, &Monitor.rcMonitor,
                &Reserved, &Zoomed);
    CheckPlaced("display change, window in place", Tray, WM_DISPLAYCHANGE, 32, Screen, Window, &Zoomed,
                &Monitor.rcMonitor, &Reserved, &Zoomed);
    CheckPlaced("display change, window on the full screen", Tray, WM_DISPLAYCHANGE, 32, Screen, Window, &Full,
                &Monitor.rcMonitor, &Reserved, &Zoomed);
    CheckPlaced("display change, work area in place", Tray, WM_DISPLAYCHANGE, 32, Screen, Window, &Full, &Reserved,
                &Reserved, &Zoomed);

    /* Maximizing a window that limits its width gives the place the taskbar has to keep */
    ShowWindow(Window, SW_RESTORE);
    s_Limit = 400;
    ShowWindow(Window, SW_SHOWMAXIMIZED);
    DrainMessages();
    GetWindowRect(Window, &Limited);
    ok(Limited.right - Limited.left == s_Limit, "The window limited to %ld is %ld wide\n", s_Limit,
       Limited.right - Limited.left);
    CheckPlaced("resize, window with its own width", Tray, WM_SIZE, SIZE_RESTORED, 0, Window, &Limited,
                &Monitor.rcMonitor, &Reserved, &Limited);
    CheckPlaced("display change, window with its own width", Tray, WM_DISPLAYCHANGE, 32, Screen, Window, &Limited,
                &Monitor.rcMonitor, &Reserved, &Limited);

    DestroyWindow(Window);
    UnregisterClassW(L"ZoomedWorkArea", GetModuleHandleW(NULL));
}
