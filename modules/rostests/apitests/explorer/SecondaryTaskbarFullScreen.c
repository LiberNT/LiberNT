/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a full-screen window covers the taskbar of its own display and no other
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>

/* Only a failure reaches this limit: it ends the test instead of blocking it */
#define WAIT_LIMIT 10000

static VOID CALLBACK
WindowChanged(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
IsAbove(HWND Upper, HWND Lower)
{
    HWND Window;

    for (Window = Upper; Window; Window = GetWindow(Window, GW_HWNDNEXT))
    {
        if (Window == Lower)
            return TRUE;
    }
    return FALSE;
}

static BOOL
IsTopmost(HWND Window)
{
    return (GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

static BOOL
IsCovered(HWND Window, HWND Tray)
{
    return IsAbove(Window, Tray);
}

static BOOL
IsRaised(HWND Window, HWND Tray)
{
    return IsTopmost(Tray);
}

static BOOL
IsForeground(HWND Window, HWND Tray)
{
    return GetForegroundWindow() == Window;
}

/* WindowChanged wakes this thread for each change of the windows */
static BOOL
WaitForState(BOOL (*IsReached)(HWND, HWND), HWND Window, HWND Tray)
{
    ULONGLONG Limit = GetTickCount64() + WAIT_LIMIT, Now;
    MSG Msg;

    for (;;)
    {
        if (IsReached(Window, Tray))
            return TRUE;
        Now = GetTickCount64();
        if (Now >= Limit)
            return FALSE;
        MsgWaitForMultipleObjectsEx(0, NULL, (DWORD)(Limit - Now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

/* Windows lets the process of the last input event take the foreground; this key has no meaning */
static VOID
AllowForeground(VOID)
{
    INPUT Input[2] = {{INPUT_KEYBOARD}, {INPUT_KEYBOARD}};

    Input[0].ki.wVk = Input[1].ki.wVk = 0xE8;
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    ok(SendInput(ARRAYSIZE(Input), Input, sizeof(Input[0])) == ARRAYSIZE(Input), "SendInput failed with %lu\n", GetLastError());
}

static VOID
TestDisplay(HWND Tray, HWND Other, HWND Desktop)
{
    MONITORINFO Info = {sizeof(Info)};
    HWND Window;

    ok(GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTONEAREST), &Info), "GetMonitorInfoW failed\n");
    ok(IsTopmost(Tray), "The taskbar is not on top before the change\n");
    Window = CreateWindowExW(0, L"Static", L"SecondaryTaskbarFullScreen", WS_POPUP, Info.rcMonitor.left, Info.rcMonitor.top,
                             Info.rcMonitor.right - Info.rcMonitor.left, Info.rcMonitor.bottom - Info.rcMonitor.top, NULL,
                             NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;
    ShowWindow(Window, SW_SHOW);
    AllowForeground();
    SetForegroundWindow(Window);
    ok(GetForegroundWindow() == Window, "The window is not in the foreground\n");
    ok(WaitForState(IsCovered, Window, Tray), "The taskbar stays above the full-screen window at %s\n",
       wine_dbgstr_rect(&Info.rcMonitor));
    ok(IsTopmost(Other), "The taskbar of the other display went down as well\n");

    if (Desktop)
    {
        SetForegroundWindow(Desktop);
        ok(WaitForState(IsForeground, Desktop, Tray), "The desktop is not in the foreground\n");
    }
    ShowWindow(Window, SW_HIDE);
    ok(WaitForState(IsRaised, Window, Tray), "The taskbar did not come back to the top at %s\n",
       wine_dbgstr_rect(&Info.rcMonitor));
    DestroyWindow(Window);
}

START_TEST(SecondaryTaskbarFullScreen)
{
    HWND Main = FindWindowW(L"Shell_TrayWnd", NULL), Side = FindWindowW(L"Shell_SecondaryTrayWnd", NULL);
    HWND Desktop;
    HWINEVENTHOOK Hook;

    if (!Main || !Side || !IsWindowVisible(Side))
    {
        skip("no taskbar on a second display\n");
        return;
    }
    Hook = SetWinEventHook(EVENT_MIN, EVENT_MAX, NULL, WindowChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    TestDisplay(Side, Main, NULL);
    TestDisplay(Main, Side, NULL);
    Desktop = FindWindowW(L"Progman", NULL);
    ok(Desktop != NULL, "No desktop window\n");
    TestDisplay(Side, Main, Desktop);
    TestDisplay(Main, Side, Desktop);
    if (Hook)
        UnhookWinEvent(Hook);
}
