/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the console session has a primary monitor and a display mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(SessionDisplay)
{
    static const POINT Origin = { 0, 0 };
    MONITORINFO Info = { sizeof(Info) };
    DEVMODEW Mode;
    HMONITOR Primary, Nearest;
    BOOL Result;

    ok(GetSystemMetrics(SM_CMONITORS) >= 1, "Got %d monitors\n", GetSystemMetrics(SM_CMONITORS));

    Primary = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    ok(Primary != NULL, "There is no primary monitor\n");
    Nearest = MonitorFromWindow(GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    ok(Nearest != NULL, "No monitor is nearest to the desktop window\n");

    Result = GetMonitorInfoW(Primary, &Info);
    ok(Result, "GetMonitorInfoW failed with %lu\n", GetLastError());
    ok((Info.dwFlags & MONITORINFOF_PRIMARY) != 0, "Got flags 0x%lx\n", Info.dwFlags);
    ok(!IsRectEmpty(&Info.rcMonitor), "The primary monitor is %s\n", wine_dbgstr_rect(&Info.rcMonitor));
    ok_int(GetSystemMetrics(SM_CXSCREEN), Info.rcMonitor.right - Info.rcMonitor.left);
    ok_int(GetSystemMetrics(SM_CYSCREEN), Info.rcMonitor.bottom - Info.rcMonitor.top);

    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    Result = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode);
    ok(Result, "EnumDisplaySettingsW failed\n");
    ok(Mode.dmPelsWidth != 0 && Mode.dmPelsHeight != 0, "Got mode %lux%lu\n", Mode.dmPelsWidth, Mode.dmPelsHeight);
}
