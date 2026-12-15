/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the mouse message a window gets when a window change puts it under a still cursor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define CHANGE_FLAGS (SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER)

static HWND Back, Over;
static ULONG BackMoves, OverMoves, HookCalls, Clicks;

static LRESULT CALLBACK
MouseLLProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION)
        HookCalls++;
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static LRESULT CALLBACK
WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_MOUSEMOVE && hWnd == Back)
        BackMoves++;
    else if (Message == WM_MOUSEMOVE && hWnd == Over)
        OverMoves++;
    else if (Message == WM_LBUTTONUP)
        Clicks++;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static BOOL
ClickWindow(HWND hWnd)
{
    INPUT Input[2] = { 0 };
    UINT Sent;
    MSG Message;
    POINT Point;
    RECT Rect;

    if (!GetWindowRect(hWnd, &Rect))
    {
        ok(FALSE, "GetWindowRect failed: %lu\n", GetLastError());
        return FALSE;
    }
    Point.x = Rect.left + 20;
    Point.y = Rect.top + 20;
    if (!SetCursorPos(Point.x, Point.y))
    {
        ok(FALSE, "SetCursorPos failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (WindowFromPoint(Point) != hWnd)
    {
        ok(FALSE, "Window %p covers the test window\n", WindowFromPoint(Point));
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

    while (!Clicks && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok(Clicks != 0, "The window did not receive the click\n");
    return Clicks != 0;
}

static VOID
WaitForMove(const char *Change, HWND hWnd)
{
    ULONG *Moves = hWnd == Back ? &BackMoves : &OverMoves;
    ULONG *OtherMoves = hWnd == Back ? &OverMoves : &BackMoves;
    MSG Message;

    trace("%s: waiting for the mouse message\n", Change);
    while (!*Moves && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok(*Moves == 1, "%s: %lu moves for the window under the cursor\n", Change, *Moves);
    ok(*OtherMoves == 0, "%s: %lu moves for the other window\n", Change, *OtherMoves);
    ok(HookCalls == 0, "%s: the low-level hook was called %lu times\n", Change, HookCalls);
    BackMoves = OverMoves = HookCalls = 0;
}

static HWND
CreateTestWindow(HINSTANCE Instance)
{
    HWND hWnd = CreateWindowExW(WS_EX_TOPMOST, L"MouseMoveOnWindowChange", L"", WS_POPUP, 300, 300, 200, 200,
                                NULL, NULL, Instance, NULL);

    ok(hWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    return hWnd;
}

START_TEST(MouseMoveOnWindowChange)
{
    WNDCLASSW Class = { 0 };
    HWND Focus;
    HHOOK Hook = NULL;
    BOOL Ready = FALSE;
    POINT Cursor;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MouseMoveOnWindowChange";
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed: %lu\n", GetLastError());
        return;
    }
    GetCursorPos(&Cursor);

    Focus = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 10, 10, 50, 50, NULL, NULL,
                            Class.hInstance, NULL);
    Back = CreateTestWindow(Class.hInstance);
    Over = CreateTestWindow(Class.hInstance);
    if (Focus && Back && Over && ClickWindow(Focus))
    {
        Ready = SetCursorPos(400, 400);
        ok(Ready, "SetCursorPos failed: %lu\n", GetLastError());
        if (GetForegroundWindow() != Focus)
        {
            ok(FALSE, "The test window is not the foreground window\n");
            Ready = FALSE;
        }
        Hook = SetWindowsHookExW(WH_MOUSE_LL, MouseLLProc, Class.hInstance, 0);
        ok(Hook != NULL, "SetWindowsHookExW failed: %lu\n", GetLastError());
    }
    if (Ready && Hook)
    {
        BackMoves = OverMoves = HookCalls = 0;

        ShowWindow(Back, SW_SHOWNA);
        WaitForMove("show the window behind", Back);
        ShowWindow(Back, SW_SHOWNA);
        ShowWindow(Over, SW_SHOWNA);
        WaitForMove("show the window above", Over);
        SetWindowPos(Back, HWND_TOPMOST, 0, 0, 0, 0, CHANGE_FLAGS & ~SWP_NOZORDER);
        WaitForMove("raise the window behind", Back);
        SetWindowPos(Over, HWND_TOPMOST, 0, 0, 0, 0, CHANGE_FLAGS & ~SWP_NOZORDER);
        WaitForMove("raise the window above", Over);
        SetWindowPos(Over, NULL, 0, 0, 190, 190, CHANGE_FLAGS & ~SWP_NOSIZE);
        WaitForMove("size the window above", Over);
        SetWindowPos(Over, NULL, 310, 310, 0, 0, CHANGE_FLAGS & ~SWP_NOMOVE);
        WaitForMove("move the window above", Over);
        ShowWindow(Over, SW_HIDE);
        WaitForMove("hide the window above", Back);
        SetWindowPos(Over, NULL, 600, 300, 0, 0, CHANGE_FLAGS & ~SWP_NOMOVE);
        WaitForMove("move the hidden window away", Back);
        ShowWindow(Over, SW_SHOWNA);
        WaitForMove("show a window beside the cursor", Back);
        DestroyWindow(Over);
        WaitForMove("destroy a window beside the cursor", Back);
    }
    if (Hook)
        UnhookWindowsHookEx(Hook);
    DestroyWindow(Over);
    DestroyWindow(Back);
    DestroyWindow(Focus);
    SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
