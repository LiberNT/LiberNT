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

static VOID
Click(HWND hWnd)
{
    INPUT Input[2] = { 0 };
    RECT Rect;
    MSG Message;

    GetWindowRect(hWnd, &Rect);
    SetCursorPos((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
    Input[0].type = INPUT_MOUSE;
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].type = INPUT_MOUSE;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    ok(SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT)) == ARRAYSIZE(Input), "SendInput failed: %lu\n", GetLastError());
    while (!Clicked && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

static DWORD WINAPI
ShowThread(LPVOID Parameter)
{
    HWND hWnd, Foreground;

    hWnd = CreateWindowExW(0, L"ForegroundAfterClick", L"main", WS_POPUP, 60, 60, 300, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    ShowWindow(hWnd, SW_SHOW);
    Foreground = GetForegroundWindow();
    ok(Foreground == hWnd, "The foreground window is %p, expected the shown window %p\n", Foreground, hWnd);
    DestroyWindow(hWnd);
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
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    hWnd = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"launcher", WS_POPUP | WS_VISIBLE, 100, 100, 200, 150,
                           NULL, NULL, Class.hInstance, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!hWnd)
        return;

    GetCursorPos(&Cursor);
    Click(hWnd);
    ok(Clicked, "The window did not receive the click\n");
    ok(GetForegroundWindow() == hWnd, "The clicked window is not the foreground window\n");
    ok(SetForegroundWindow(Shell), "SetForegroundWindow failed: %lu\n", GetLastError());
    DestroyWindow(hWnd);
    ok(GetForegroundWindow() == Shell, "The foreground window is %p, expected the shell window %p\n",
       GetForegroundWindow(), Shell);

    Thread = CreateThread(NULL, 0, ShowThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
