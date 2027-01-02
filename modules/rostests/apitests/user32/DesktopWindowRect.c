/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the rectangles and coordinates of the desktop window over several monitors
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

static VOID
TestDesktop(PCSTR When)
{
    HWND Desktop = GetDesktopWindow();
    MONITORINFO Main = { sizeof(Main) };
    WINDOWINFO Info = { sizeof(Info) };
    POINT Point = { 10, 20 };
    HMONITOR Monitor = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
    RECT Virtual, Rect = { 0 };

    ok(GetMonitorInfoW(Monitor, &Main), "%s: GetMonitorInfoW failed: %lu\n", When, GetLastError());
    SetRect(&Virtual, 0, 0, GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
    OffsetRect(&Virtual, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));

    ok(GetWindowInfo(Desktop, &Info), "%s: GetWindowInfo failed: %lu\n", When, GetLastError());
    ok(EqualRect(&Info.rcWindow, &Virtual), "%s: the window of the desktop is %s\n", When, wine_dbgstr_rect(&Info.rcWindow));
    ok(EqualRect(&Info.rcClient, &Virtual), "%s: the client area of the desktop is %s\n", When, wine_dbgstr_rect(&Info.rcClient));
    ok(GetWindowRect(Desktop, &Rect), "%s: GetWindowRect failed: %lu\n", When, GetLastError());
    ok(EqualRect(&Rect, &Main.rcMonitor), "%s: GetWindowRect gives %s\n", When, wine_dbgstr_rect(&Rect));
    ok(GetClientRect(Desktop, &Rect), "%s: GetClientRect failed: %lu\n", When, GetLastError());
    ok(EqualRect(&Rect, &Main.rcMonitor), "%s: GetClientRect gives %s\n", When, wine_dbgstr_rect(&Rect));
    ok(MonitorFromWindow(Desktop, MONITOR_DEFAULTTONEAREST) == Monitor, "%s: the desktop is not on the main monitor\n", When);

    ok(ClientToScreen(Desktop, &Point), "%s: ClientToScreen failed: %lu\n", When, GetLastError());
    ok(Point.x == 10 && Point.y == 20, "%s: ClientToScreen gives (%ld,%ld)\n", When, Point.x, Point.y);
    MapWindowPoints(Desktop, NULL, &Point, 1);
    ok(Point.x == 10 && Point.y == 20, "%s: MapWindowPoints gives (%ld,%ld)\n", When, Point.x, Point.y);
}

static VOID
MoveSecondMonitor(PCWSTR Name, LONG x, LONG y, PCSTR When)
{
    DEVMODEW Mode = { 0 };
    LONG Result;

    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_POSITION;
    Mode.dmPosition.x = x;
    Mode.dmPosition.y = y;
    Result = ChangeDisplaySettingsExW(Name, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%s: moving the second monitor returned %ld\n", When, Result);
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsW(Name, ENUM_CURRENT_SETTINGS, &Mode), "%s: the second monitor has no mode\n", When);
    ok(Mode.dmPosition.x == x && Mode.dmPosition.y == y, "%s: the second monitor is at (%ld,%ld)\n", When, Mode.dmPosition.x,
       Mode.dmPosition.y);
    ok(GetSystemMetrics(SM_XVIRTUALSCREEN) == min(x, 0), "%s: the desktop starts at %d\n", When, GetSystemMetrics(SM_XVIRTUALSCREEN));
    TestDesktop(When);
}

START_TEST(DesktopWindowRect)
{
    DISPLAY_DEVICEW Device = { sizeof(Device) };
    DEVMODEW Start = { 0 };
    BOOL Found = FALSE;
    DWORD i;

    ok(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) != NULL, "The DPI awareness could not be set: %lu\n",
       GetLastError());
    TestDesktop("as it is");

    Start.dmSize = sizeof(Start);
    for (i = 0; !Found && EnumDisplayDevicesW(NULL, i, &Device, 0); i++)
        Found = (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
    if (!Found || GetSystemMetrics(SM_CMONITORS) != 2 || !EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Start))
    {
        skip("the desktop does not have two monitors\n");
        return;
    }
    trace("the second monitor starts at (%ld,%ld)\n", Start.dmPosition.x, Start.dmPosition.y);
    MoveSecondMonitor(Device.DeviceName, GetSystemMetrics(SM_CXSCREEN), 0, "second monitor on the right");
    MoveSecondMonitor(Device.DeviceName, -(LONG)Start.dmPelsWidth, 0, "second monitor on the left");
    MoveSecondMonitor(Device.DeviceName, Start.dmPosition.x, Start.dmPosition.y, "moved back");
}
