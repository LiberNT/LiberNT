/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that Win+D shows the desktop over every window and brings the windows back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

/* Only a hang uses up this limit, which turns it into a failure */
#define HANG_LIMIT_MS 10000
#define WINDOW_CLASS L"ShowDesktopHotkey"

/* The taskbar answers whether the desktop is raised */
#define TWM_ISDESKTOPRAISED (WM_USER + 454)

typedef BOOL (*CONDITION)(HWND Window);

static POINT Center;
static HWND Taskbar;

static HWND
WindowAtCenter(void)
{
    return GetAncestor(WindowFromPoint(Center), GA_ROOT);
}

static BOOL
IsDesktopWindow(HWND Window)
{
    WCHAR Class[32];

    return GetClassNameW(Window, Class, ARRAYSIZE(Class)) && (!wcscmp(Class, L"Progman") || !wcscmp(Class, L"WorkerW"));
}

static BOOL
DesktopShown(HWND Window)
{
    return IsDesktopWindow(WindowAtCenter()) && IsDesktopWindow(GetForegroundWindow());
}

static BOOL
DesktopShownAndMinimized(HWND Window)
{
    return IsIconic(Window) && DesktopShown(Window);
}

static BOOL
WindowShownAndActive(HWND Window)
{
    return !IsIconic(Window) && WindowAtCenter() == Window && GetForegroundWindow() == Window;
}

static BOOL
DesktopRaised(HWND Window)
{
    return SendMessageW(Taskbar, TWM_ISDESKTOPRAISED, 0, 0) != 0;
}

static BOOL
DesktopLowered(HWND Window)
{
    return !DesktopRaised(Window);
}

static void CALLBACK
WindowsChanged(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

static BOOL
WaitFor(CONDITION Condition, HWND Window)
{
    ULONGLONG End = GetTickCount64() + HANG_LIMIT_MS;
    MSG Message;

    for (;;)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (Condition(Window))
            return TRUE;
        if (GetTickCount64() >= End)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 1, QS_ALLINPUT);
    }
}

static void
Check(BOOL Success, HWND Window, const char *Name, const char *What)
{
    WCHAR Front[32] = L"", Foreground[32] = L"";

    GetClassNameW(WindowAtCenter(), Front, ARRAYSIZE(Front));
    GetClassNameW(GetForegroundWindow(), Foreground, ARRAYSIZE(Foreground));
    ok(Success, "%s: %s: window %p minimized %d, in front %p %ls, foreground %p %ls\n", Name, What, Window,
       IsIconic(Window), WindowAtCenter(), Front, GetForegroundWindow(), Foreground);
}

static void
PressWinD(void)
{
    INPUT Input[4] = { 0 };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Input); i++)
    {
        Input[i].type = INPUT_KEYBOARD;
        Input[i].ki.wVk = (i == 0 || i == 3) ? VK_LWIN : 'D';
        Input[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0;
    }
    ok(SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) == ARRAYSIZE(Input), "Win+D was not sent, error %lu\n",
       GetLastError());
}

static HWND
CreateFullScreen(DWORD ExStyle, DWORD Style)
{
    HWND Window = CreateWindowExW(ExStyle, WINDOW_CLASS, L"ShowDesktopHotkey", Style | WS_VISIBLE, 0, 0,
                                  GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, NULL, NULL);

    ok(Window != NULL, "The window was not created, error %lu\n", GetLastError());
    if (Window)
        SwitchToThisWindow(Window, TRUE);
    return Window;
}

static void
TestToggle(const char *Name, DWORD ExStyle, DWORD Style, CONDITION Shown)
{
    HWND Window = CreateFullScreen(ExStyle, Style);

    if (!Window)
        return;
    Check(WaitFor(WindowShownAndActive, Window), Window, Name, "the window does not cover the desktop");
    Check(WaitFor(DesktopLowered, Window), Window, Name, "the taskbar still reports the desktop");
    PressWinD();
    Check(WaitFor(Shown, Window), Window, Name, "Win+D did not show the desktop");
    Check(WaitFor(DesktopRaised, Window), Window, Name, "the taskbar does not report the desktop");
    PressWinD();
    Check(WaitFor(WindowShownAndActive, Window), Window, Name, "the second Win+D did not bring the window back");
    Check(WaitFor(DesktopLowered, Window), Window, Name, "the taskbar still reports the desktop");
    DestroyWindow(Window);
}

static void
TestActivateAgain(void)
{
    static const char Name[] = "window activated over the desktop";
    HWND Window = CreateFullScreen(0, WS_POPUP);

    if (!Window)
        return;
    Check(WaitFor(WindowShownAndActive, Window), Window, Name, "the window does not cover the desktop");
    Check(WaitFor(DesktopLowered, Window), Window, Name, "the taskbar still reports the desktop");
    PressWinD();
    Check(WaitFor(DesktopShown, Window), Window, Name, "Win+D did not show the desktop");
    Check(WaitFor(DesktopRaised, Window), Window, Name, "the taskbar does not report the desktop");
    SwitchToThisWindow(Window, TRUE);
    Check(WaitFor(WindowShownAndActive, Window), Window, Name, "the window did not come back when it was activated");
    Check(WaitFor(DesktopLowered, Window), Window, Name, "the taskbar still reports the desktop");
    PressWinD();
    Check(WaitFor(DesktopShown, Window), Window, Name, "the next Win+D did not show the desktop");
    Check(WaitFor(DesktopRaised, Window), Window, Name, "the taskbar does not report the desktop");
    PressWinD();
    Check(WaitFor(WindowShownAndActive, Window), Window, Name, "the last Win+D did not bring the window back");
    Check(WaitFor(DesktopLowered, Window), Window, Name, "the taskbar still reports the desktop");
    DestroyWindow(Window);
}

static void
TestActivate(void)
{
    static const char Name[] = "window opened over the desktop";
    HWND Window = CreateFullScreen(0, WS_POPUP), Second;

    if (!Window)
        return;
    Check(WaitFor(WindowShownAndActive, Window), Window, Name, "the window does not cover the desktop");
    Check(WaitFor(DesktopLowered, Window), Window, Name, "the taskbar still reports the desktop");
    PressWinD();
    Check(WaitFor(DesktopShown, Window), Window, Name, "Win+D did not show the desktop");
    Check(WaitFor(DesktopRaised, Window), Window, Name, "the taskbar does not report the desktop");
    Second = CreateFullScreen(0, WS_POPUP | WS_MINIMIZEBOX);
    Check(WaitFor(WindowShownAndActive, Second), Second, Name, "the new window is not shown");
    Check(WaitFor(DesktopLowered, Second), Second, Name, "the taskbar still reports the desktop");
    PressWinD();
    Check(WaitFor(DesktopShownAndMinimized, Second), Second, Name, "the next Win+D did not show the desktop");
    Check(WaitFor(DesktopRaised, Second), Second, Name, "the taskbar does not report the desktop");
    PressWinD();
    Check(WaitFor(WindowShownAndActive, Second), Second, Name, "the last Win+D did not bring the window back");
    Check(WaitFor(DesktopLowered, Second), Second, Name, "the taskbar still reports the desktop");
    DestroyWindow(Second);
    DestroyWindow(Window);
}

START_TEST(ShowDesktopHotkey)
{
    WNDCLASSW Class = { 0 };
    HWINEVENTHOOK Hook;

    Taskbar = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Taskbar)
    {
        skip("No taskbar is running\n");
        return;
    }
    Center.x = GetSystemMetrics(SM_CXSCREEN) / 2;
    Center.y = GetSystemMetrics(SM_CYSCREEN) / 2;
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = WINDOW_CLASS;
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    ok(RegisterClassW(&Class) != 0, "The window class was not registered, error %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_MIN, EVENT_MAX, NULL, WindowsChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed, error %lu\n", GetLastError());

    TestToggle("window with a minimize box", 0, WS_POPUP | WS_MINIMIZEBOX, DesktopShownAndMinimized);
    TestToggle("topmost window with a minimize box", WS_EX_TOPMOST, WS_POPUP | WS_MINIMIZEBOX, DesktopShownAndMinimized);
    TestToggle("window without a minimize box", 0, WS_POPUP, DesktopShown);
    /* Windows 11 leaves a topmost window that cannot be minimized over the desktop */
    if (is_reactos())
        TestToggle("topmost window without a minimize box", WS_EX_TOPMOST, WS_POPUP, DesktopShown);
    TestActivate();
    TestActivateAgain();

    if (Hook)
        UnhookWinEvent(Hook);
    UnregisterClassW(WINDOW_CLASS, NULL);
}
