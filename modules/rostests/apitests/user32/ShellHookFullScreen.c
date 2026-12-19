/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the shell is told of every activation of a full-screen window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASS_NAME L"ShellHookFullScreen"

static UINT ShellMessage;
static ULONG Activations;
static HWND Expected;

static LRESULT CALLBACK
HookWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == ShellMessage && Message)
    {
        trace("shell message 0x%Ix %p\n", wParam, (HWND)lParam);
        if ((wParam & ~HSHELL_HIGHBIT) == HSHELL_WINDOWACTIVATED && (HWND)lParam == Expected)
            Activations++;
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* The messages are posted before the call that caused them returns */
static void
DispatchMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void
Activate(HWND Window, const char *Name)
{
    DispatchMessages();
    Activations = 0;
    Expected = Window;
    SetForegroundWindow(Window);
    DispatchMessages();
    ok(GetForegroundWindow() == Window, "%s: foreground %p, expected %p\n", Name, GetForegroundWindow(), Window);
    ok(Activations != 0, "%s: the shell was not told\n", Name);
}

START_TEST(ShellHookFullScreen)
{
    WNDCLASSW Class = { 0 };
    HWND Hook, FullScreen, Second, Small;
    int Width = GetSystemMetrics(SM_CXSCREEN), Height = GetSystemMetrics(SM_CYSCREEN);

    if (!FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No taskbar is running\n");
        return;
    }
    Class.lpfnWndProc = HookWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASS_NAME;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Hook = CreateWindowExW(WS_EX_TOOLWINDOW, CLASS_NAME, NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    ok(Hook != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    ShellMessage = RegisterWindowMessageW(L"SHELLHOOK");
    if (!Hook || !ShellMessage || !RegisterShellHookWindow(Hook))
    {
        skip("Cannot register a shell hook window\n");
        return;
    }

    Small = CreateWindowExW(0, CLASS_NAME, L"small", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 200, 100, NULL, NULL,
                            Class.hInstance, NULL);
    FullScreen = CreateWindowExW(0, CLASS_NAME, L"full screen", WS_POPUP | WS_VISIBLE, 0, 0, Width, Height, NULL, NULL,
                                 Class.hInstance, NULL);
    Second = CreateWindowExW(0, CLASS_NAME, L"second full screen", WS_POPUP | WS_VISIBLE, 0, 0, Width, Height, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Small && FullScreen && Second, "CreateWindowExW failed with %lu\n", GetLastError());

    Activate(Small, "small window");
    Activate(FullScreen, "full-screen window");
    Activate(Small, "small window over the full-screen window");
    Activate(FullScreen, "full-screen window again");
    Activate(Second, "second full-screen window");
    Activate(Small, "small window over two full-screen windows");
    Activate(Second, "second full-screen window again");

    DestroyWindow(Second);
    DestroyWindow(FullScreen);
    DestroyWindow(Small);
    DeregisterShellHookWindow(Hook);
    DestroyWindow(Hook);
    UnregisterClassW(CLASS_NAME, Class.hInstance);
}
