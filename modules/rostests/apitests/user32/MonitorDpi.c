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
    if (!pGetDpiForMonitorInternal || !pSetThreadDpiAwarenessContext || !pGetDpiForSystem)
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
}
