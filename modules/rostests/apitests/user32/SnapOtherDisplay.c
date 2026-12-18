/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window snapped on any display comes back to that display after it was minimized
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static UINT s_Moves;
static BOOL s_Dragged;
static POINT s_Drop;

static void
SetMouse(INPUT *Input, DWORD Flags, LONG x, LONG y)
{
    LONG Left = GetSystemMetrics(SM_XVIRTUALSCREEN), Top = GetSystemMetrics(SM_YVIRTUALSCREEN);

    ZeroMemory(Input, sizeof(*Input));
    Input->type = INPUT_MOUSE;
    Input->mi.dwFlags = Flags | MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    Input->mi.dx = MulDiv(x - Left, 65535, GetSystemMetrics(SM_CXVIRTUALSCREEN) - 1);
    Input->mi.dy = MulDiv(y - Top, 65535, GetSystemMetrics(SM_CYVIRTUALSCREEN) - 1);
}

/* A drag takes the mouse only once it runs, so the next input is sent when the window has followed the last one */
static LRESULT CALLBACK
SnapProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    INPUT Input;

    if (Message == WM_MOVING && s_Moves < 2)
    {
        SetMouse(&Input, s_Moves == 0 ? 0 : MOUSEEVENTF_LEFTUP, s_Drop.x, s_Drop.y);
        s_Moves++;
        ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed with %lu\n", GetLastError());
    }
    else if (Message == WM_EXITSIZEMOVE)
    {
        s_Dragged = TRUE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
TestRestore(PCSTR Name, const RECT *Work, LONG x, LONG y)
{
    RECT Window, Snapped, Restored;
    LONG GrabX, GrabY;
    INPUT Input[3];
    MSG Message;
    HWND Wnd;

    Wnd = CreateWindowExW(WS_EX_TOPMOST, L"SnapOtherDisplay", L"Snap", WS_OVERLAPPEDWINDOW | WS_VISIBLE, Work->left + 300,
                          Work->top + 200, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Wnd != NULL, "%s: CreateWindowEx failed with %lu\n", Name, GetLastError());
    if (Wnd == NULL)
        return;
    SetForegroundWindow(Wnd);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    GetWindowRect(Wnd, &Window);
    GrabX = (Window.left + Window.right) / 2;
    GrabY = Window.top + GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CYCAPTION) / 2;
    SetMouse(&Input[0], 0, GrabX, GrabY);
    SetMouse(&Input[1], MOUSEEVENTF_LEFTDOWN, GrabX, GrabY);
    SetMouse(&Input[2], 0, GrabX + 20, GrabY);
    s_Drop.x = x;
    s_Drop.y = y;
    s_Moves = 0;
    s_Dragged = FALSE;
    ok(SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) == ARRAYSIZE(Input), "%s: SendInput failed with %lu\n", Name,
       GetLastError());
    while (!s_Dragged && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);

    GetWindowRect(Wnd, &Snapped);
    ok(s_Moves == 2, "%s: the window followed the mouse %u times\n", Name, s_Moves);
    ok(Snapped.left >= Work->left - 16 && Snapped.right <= Work->right + 16 && Snapped.top >= Work->top - 16 &&
       Snapped.bottom - Snapped.top > (Work->bottom - Work->top) * 3 / 4,
       "%s: the window dropped at (%ld,%ld) snapped to %s\n", Name, x, y, wine_dbgstr_rect(&Snapped));
    ShowWindow(Wnd, SW_MINIMIZE);
    ok(IsIconic(Wnd), "%s: the window is not minimized\n", Name);
    ShowWindow(Wnd, SW_RESTORE);
    GetWindowRect(Wnd, &Restored);
    ok(EqualRect(&Restored, &Snapped), "%s: the window came back to %s from %s\n", Name, wine_dbgstr_rect(&Restored),
       wine_dbgstr_rect(&Snapped));
    DestroyWindow(Wnd);
}

static BOOL CALLBACK
TestMonitor(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
    LONG Left = GetSystemMetrics(SM_XVIRTUALSCREEN), Right = Left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    MONITORINFO Info = { sizeof(Info) };
    BOOL Outer = FALSE;
    LONG x = 0;

    GetMonitorInfoW(Monitor, &Info);
    if (Info.rcMonitor.left == Left)
    {
        Outer = TRUE;
        x = Left;
    }
    else if (Info.rcMonitor.right == Right)
    {
        Outer = TRUE;
        x = Right - 1;
    }
    if (!Outer)
        return TRUE;
    trace("monitor %s\n", wine_dbgstr_rect(&Info.rcMonitor));
    TestRestore("half", &Info.rcWork, x, (Info.rcWork.top + Info.rcWork.bottom) / 2);
    return TRUE;
}

START_TEST(SnapOtherDisplay)
{
    WNDCLASSW Class = { 0, SnapProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"SnapOtherDisplay" };
    BOOL Extended = FALSE;
    POINT Saved;
    LONG Result;

    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetCursorPos(&Saved);
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed with %lu\n", GetLastError());
    EnumDisplayMonitors(NULL, NULL, TestMonitor, 0);
    if (GetSystemMetrics(SM_CMONITORS) == 1)
    {
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTEND);
        trace("extending the desktop returned %ld\n", Result);
        Extended = GetSystemMetrics(SM_CMONITORS) > 1;
        if (Extended)
            EnumDisplayMonitors(NULL, NULL, TestMonitor, 0);
        else
            skip("no second display to snap on\n");
    }
    if (Extended)
    {
        Result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL);
        ok(Result == ERROR_SUCCESS, "going back to one display returned %ld\n", Result);
    }
    UnregisterClassW(L"SnapOtherDisplay", GetModuleHandleW(NULL));
    SetCursorPos(Saved.x, Saved.y);
}
