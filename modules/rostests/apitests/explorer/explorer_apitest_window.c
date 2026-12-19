/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Program with one default window for the LaunchMonitor test
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    WNDCLASSW Class = { 0 };
    MSG Msg;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = Instance;
    Class.lpszClassName = L"LaunchMonitorWindow";
    if (!RegisterClassW(&Class) ||
        !CreateWindowExW(0, Class.lpszClassName, L"LaunchMonitor", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                         CW_USEDEFAULT, 300, 200,
                         NULL, NULL, Instance, NULL))
    {
        return 1;
    }
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}
