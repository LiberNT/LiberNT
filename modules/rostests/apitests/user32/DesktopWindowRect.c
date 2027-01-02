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
    RECT Virtual, Rect;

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

START_TEST(DesktopWindowRect)
{
    DISPLAY_DEVICEW Device = { sizeof(Device) };
    DEVMODEW Mode = { 0 }, Left;
    LONG Result;
    DWORD i;

    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    TestDesktop("as it is");

    Mode.dmSize = sizeof(Mode);
    for (i = 0; EnumDisplayDevicesW(NULL, i, &Device, 0); i++)
    {
        if ((Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            break;
        Device.cb = sizeof(Device);
    }
    if (GetSystemMetrics(SM_CMONITORS) != 2 || !EnumDisplaySettingsW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode))
    {
        skip("the desktop does not have two monitors\n");
        return;
    }
    Left = Mode;
    Left.dmFields = Mode.dmFields = DM_POSITION;
    Left.dmPosition.x = -(LONG)Mode.dmPelsWidth;
    Left.dmPosition.y = 0;
    Result = ChangeDisplaySettingsExW(Device.DeviceName, &Left, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "moving the second monitor to the left returned %ld\n", Result);
    ok(GetSystemMetrics(SM_XVIRTUALSCREEN) == Left.dmPosition.x, "the desktop starts at %d\n", GetSystemMetrics(SM_XVIRTUALSCREEN));
    TestDesktop("second monitor on the left");
    Result = ChangeDisplaySettingsExW(Device.DeviceName, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "moving the second monitor back returned %ld\n", Result);
    TestDesktop("moved back");
}
