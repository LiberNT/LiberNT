/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the DPI of each monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static BOOL (WINAPI *pGetDpiForMonitorInternal)(HMONITOR, UINT, UINT *, UINT *);
static BOOL (WINAPI *pLiberSetDpiForMonitor)(HMONITOR, UINT);
static DPI_AWARENESS_CONTEXT (WINAPI *pSetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
static UINT (WINAPI *pGetDpiForSystem)(VOID);
static UINT (WINAPI *pGetDpiForWindow)(HWND);

static UINT DpiChangedCount;
static WPARAM DpiChangedWParam;
static RECT DpiChangedRect;
static UINT DpiInHandler;

static UINT
MonitorDpiAs(HMONITOR Monitor, DPI_AWARENESS_CONTEXT Context)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(Context);
    UINT DpiX = 0, DpiY = 0;

    ok(Old != NULL, "setting the thread awareness failed\n");
    ok(pGetDpiForMonitorInternal(Monitor, 0, &DpiX, &DpiY), "the monitor DPI query failed: %lu\n", GetLastError());
    ok(DpiX == DpiY, "the monitor DPI is %ux%u\n", DpiX, DpiY);
    pSetThreadDpiAwarenessContext(Old);
    return DpiX;
}

static UINT
CurrentMonitorDpi(HMONITOR Monitor)
{
    return MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

static LRESULT CALLBACK
DpiWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_DPICHANGED)
    {
        DpiChangedCount++;
        DpiChangedWParam = wParam;
        DpiChangedRect = *(const RECT *)lParam;
        DpiInHandler = pGetDpiForWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static HWND
CreateDpiWindow(DPI_AWARENESS_CONTEXT Context, HWND Parent)
{
    DPI_AWARENESS_CONTEXT Old = pSetThreadDpiAwarenessContext(Context);
    HWND hWnd = CreateWindowExW(0, L"MonitorDpiTest", NULL,
                                Parent ? WS_CHILD | WS_VISIBLE : WS_POPUP | WS_VISIBLE,
                                0, 0, Parent ? 40 : 200, Parent ? 20 : 100, Parent, NULL,
                                GetModuleHandleW(NULL), NULL);

    ok(hWnd != NULL, "creating a window failed: %lu\n", GetLastError());
    pSetThreadDpiAwarenessContext(Old);
    return hWnd;
}

static VOID
TestWindowDpi(HMONITOR Monitor, UINT Saved, UINT Chosen, UINT SystemDpi)
{
    WNDCLASSW Class = { 0 };
    HWND Aware, Child, SystemAware;

    Class.lpfnWndProc = DpiWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorDpiTest";
    RegisterClassW(&Class);
    Aware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, NULL);
    Child = CreateDpiWindow(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2, Aware);
    SystemAware = CreateDpiWindow(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE, NULL);
    if (!Aware || !Child || !SystemAware)
        goto Done;
    ok(MonitorFromWindow(Aware, MONITOR_DEFAULTTONULL) == Monitor, "the window is not on the monitor whose scale changes\n");
    ok(pGetDpiForWindow(Aware) == Saved, "a per-monitor-aware window has %u DPI on a %u DPI monitor\n", pGetDpiForWindow(Aware), Saved);

    DpiChangedCount = 0;
    ok(pLiberSetDpiForMonitor(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(DpiChangedCount == 1, "the window was told %u times about the monitor's new scale\n", DpiChangedCount);
    ok(LOWORD(DpiChangedWParam) == Chosen && HIWORD(DpiChangedWParam) == Chosen,
       "WM_DPICHANGED gave %ux%u DPI, chose %u\n", LOWORD(DpiChangedWParam), HIWORD(DpiChangedWParam), Chosen);
    ok(DpiChangedRect.right - DpiChangedRect.left == MulDiv(200, Chosen, Saved) &&
       DpiChangedRect.bottom - DpiChangedRect.top == MulDiv(100, Chosen, Saved),
       "the suggested size is %ldx%ld\n", DpiChangedRect.right - DpiChangedRect.left, DpiChangedRect.bottom - DpiChangedRect.top);
    ok(DpiInHandler == Chosen, "during WM_DPICHANGED the window has %u DPI\n", DpiInHandler);
    ok(pGetDpiForWindow(Aware) == Chosen, "the window has %u DPI after the change to %u\n", pGetDpiForWindow(Aware), Chosen);
    ok(pGetDpiForWindow(Child) == Chosen, "a child window has %u DPI after the change to %u\n", pGetDpiForWindow(Child), Chosen);
    ok(pGetDpiForWindow(SystemAware) == SystemDpi, "a system-aware window has %u DPI\n", pGetDpiForWindow(SystemAware));

    DpiChangedCount = 0;
    ok(pLiberSetDpiForMonitor(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    ok(DpiChangedCount == 1 && LOWORD(DpiChangedWParam) == Saved,
       "restoring told the window %u times, last %u DPI\n", DpiChangedCount, LOWORD(DpiChangedWParam));
    ok(pGetDpiForWindow(Aware) == Saved, "the window has %u DPI after restoring %u\n", pGetDpiForWindow(Aware), Saved);

    DpiChangedCount = 0;
    ok(pLiberSetDpiForMonitor(Monitor, Saved), "choosing the same %u DPI failed: %lu\n", Saved, GetLastError());
    ok(DpiChangedCount == 0, "the same scale told the window %u times\n", DpiChangedCount);

Done:
    if (SystemAware)
        DestroyWindow(SystemAware);
    if (Aware)
        DestroyWindow(Aware);
    UnregisterClassW(L"MonitorDpiTest", GetModuleHandleW(NULL));
}

START_TEST(MonitorDpi)
{
    HMODULE User32 = GetModuleHandleW(L"user32.dll");
    POINT Origin = { 0, 0 };
    HMONITOR Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    UINT SystemDpi, Saved, Chosen;

    pGetDpiForMonitorInternal = (void *)GetProcAddress(User32, "GetDpiForMonitorInternal");
    pLiberSetDpiForMonitor = (void *)GetProcAddress(User32, "LiberSetDpiForMonitor");
    pSetThreadDpiAwarenessContext = (void *)GetProcAddress(User32, "SetThreadDpiAwarenessContext");
    pGetDpiForSystem = (void *)GetProcAddress(User32, "GetDpiForSystem");
    pGetDpiForWindow = (void *)GetProcAddress(User32, "GetDpiForWindow");
    if (!pGetDpiForMonitorInternal || !pSetThreadDpiAwarenessContext || !pGetDpiForSystem || !pGetDpiForWindow)
    {
        skip("no monitor DPI query\n");
        return;
    }
    SystemDpi = pGetDpiForSystem();
    ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) == SystemDpi, "a system-aware caller does not get the system DPI\n");
    if (SystemDpi == USER_DEFAULT_SCREEN_DPI)
        ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI, "an unaware caller does not get 96\n");
    if (!pLiberSetDpiForMonitor)
    {
        skip("no way to choose a monitor's scale\n");
        return;
    }

    Saved = CurrentMonitorDpi(Monitor);
    Chosen = Saved == 144 ? 120 : 144;
    SetLastError(0xdeadbeef);
    ok(!pLiberSetDpiForMonitor(NULL, Chosen), "a scale was set on no monitor\n");
    SetLastError(0xdeadbeef);
    ok(!pLiberSetDpiForMonitor(Monitor, 10), "a DPI of 10 was accepted\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "a DPI of 10 failed with %lu\n", GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Saved, "a refused scale changed the monitor's DPI\n");

    ok(pLiberSetDpiForMonitor(Monitor, Chosen), "choosing %u DPI failed: %lu\n", Chosen, GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Chosen, "a per-monitor-aware caller gets %u DPI, chose %u\n", CurrentMonitorDpi(Monitor), Chosen);
    ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_SYSTEM_AWARE) == SystemDpi, "a system-aware caller sees the monitor's own DPI\n");
    if (SystemDpi == USER_DEFAULT_SCREEN_DPI)
        ok(MonitorDpiAs(Monitor, DPI_AWARENESS_CONTEXT_UNAWARE) == USER_DEFAULT_SCREEN_DPI, "an unaware caller sees the monitor's own DPI\n");
    ok(pGetDpiForSystem() == SystemDpi, "the system DPI followed one monitor's scale\n");

    ok(pLiberSetDpiForMonitor(Monitor, Saved), "restoring %u DPI failed: %lu\n", Saved, GetLastError());
    ok(CurrentMonitorDpi(Monitor) == Saved, "the monitor kept %u DPI after restoring %u\n", CurrentMonitorDpi(Monitor), Saved);

    TestWindowDpi(Monitor, Saved, Chosen, SystemDpi);
}
