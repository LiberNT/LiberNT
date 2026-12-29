/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the foreground of a window shown by the process that received the last click
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static BOOL Clicked;

static LRESULT CALLBACK
WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_LBUTTONUP)
        Clicked = TRUE;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static BOOL
Click(HWND hWnd)
{
    INPUT Input[2] = { 0 };
    UINT Sent;
    RECT Rect;
    POINT Center;
    MSG Message;

    if (!GetWindowRect(hWnd, &Rect))
    {
        ok(FALSE, "GetWindowRect failed: %lu\n", GetLastError());
        return FALSE;
    }
    Center.x = (Rect.left + Rect.right) / 2;
    Center.y = (Rect.top + Rect.bottom) / 2;
    if (!SetCursorPos(Center.x, Center.y))
    {
        ok(FALSE, "SetCursorPos failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (WindowFromPoint(Center) != hWnd)
    {
        ok(FALSE, "Window %p covers the window to click\n", WindowFromPoint(Center));
        return FALSE;
    }

    Input[0].type = INPUT_MOUSE;
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].type = INPUT_MOUSE;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Sent = SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT));
    ok(Sent == ARRAYSIZE(Input), "SendInput sent %u events: %lu\n", Sent, GetLastError());
    if (Sent != ARRAYSIZE(Input))
    {
        if (Sent == 1)
            SendInput(1, &Input[1], sizeof(INPUT));
        return FALSE;
    }

    while (!Clicked && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok(Clicked, "The window did not receive the click\n");
    return Clicked;
}

static VOID
ShowTestWindow(HWND Shell, BOOL TakesForeground)
{
    HWND hWnd, Foreground;

    hWnd = CreateWindowExW(0, L"ForegroundAfterClick", L"main", WS_POPUP, 60, 60, 300, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;
    ShowWindow(hWnd, SW_SHOW);
    Foreground = GetForegroundWindow();
    if (TakesForeground)
    {
        ok(Foreground == hWnd, "The foreground window is %p, expected the shown window %p\n", Foreground, hWnd);
        ok(SetForegroundWindow(Shell), "SetForegroundWindow failed: %lu\n", GetLastError());
    }
    else
    {
        ok(Foreground == Shell, "The foreground window is %p, expected the shell window %p\n", Foreground, Shell);
        ok(GetActiveWindow() == hWnd, "The active window is %p, expected the shown window %p\n", GetActiveWindow(), hWnd);
    }
    DestroyWindow(hWnd);
}

static DWORD WINAPI
ShowThread(LPVOID Parameter)
{
    ShowTestWindow(Parameter, TRUE);
    ShowTestWindow(Parameter, FALSE);
    return 0;
}

START_TEST(ForegroundAfterClick)
{
    HWND hWnd, Shell = GetShellWindow();
    WNDCLASSW Class = { 0 };
    HANDLE Thread;
    POINT Cursor;

    if (!Shell)
    {
        skip("No shell window to take the foreground\n");
        return;
    }

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ForegroundAfterClick";
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed: %lu\n", GetLastError());
        return;
    }
    hWnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"launcher", WS_POPUP | WS_VISIBLE, 100, 100, 200, 150,
                           NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
    {
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
        return;
    }

    if (!GetCursorPos(&Cursor))
    {
        ok(FALSE, "GetCursorPos failed: %lu\n", GetLastError());
        DestroyWindow(hWnd);
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
        return;
    }
    if (!Click(hWnd))
    {
        DestroyWindow(hWnd);
        SetCursorPos(Cursor.x, Cursor.y);
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
        return;
    }
    ok(GetForegroundWindow() == hWnd, "The clicked window is not the foreground window\n");
    ok(SetForegroundWindow(Shell), "SetForegroundWindow failed: %lu\n", GetLastError());
    DestroyWindow(hWnd);
    ok(GetForegroundWindow() == Shell, "The foreground window is %p, expected the shell window %p\n",
       GetForegroundWindow(), Shell);

    Thread = CreateThread(NULL, 0, ShowThread, Shell, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    ShowTestWindow(Shell, FALSE);
    SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
