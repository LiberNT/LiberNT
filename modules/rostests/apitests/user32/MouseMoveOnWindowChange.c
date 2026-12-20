/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the mouse message a window gets when a window change puts it under a still cursor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define CHANGE_FLAGS (SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER)

static HWND Focus, Back, Over;
static ULONG BackMoves, OverMoves, HookMoves, Clicks, Markers;

static LRESULT CALLBACK
MouseLLProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode == HC_ACTION && wParam == WM_MOUSEMOVE)
        HookMoves++;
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
    if (Message == WM_MOUSEACTIVATE && hWnd != Focus)
        return MA_NOACTIVATE;
    if (Message == WM_XBUTTONUP)
    {
        Markers++;
        return TRUE;
    }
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
CheckMoves(const char *Change, HWND Expected)
{
    INPUT Marker[2] = { 0 };
    UINT Sent;
    MSG Message;

    /* Windows 11 delivers the move of a window change later, but before the next button event.
       Window changes of other programs, also on another desktop, can add moves. */
    Marker[0].type = INPUT_MOUSE;
    Marker[0].mi.dwFlags = MOUSEEVENTF_XDOWN;
    Marker[0].mi.mouseData = XBUTTON2;
    Marker[1] = Marker[0];
    Marker[1].mi.dwFlags = MOUSEEVENTF_XUP;
    Markers = 0;
    Sent = SendInput(ARRAYSIZE(Marker), Marker, sizeof(INPUT));
    ok(Sent == ARRAYSIZE(Marker), "%s: SendInput sent %u events: %lu\n", Change, Sent, GetLastError());
    if (Sent != ARRAYSIZE(Marker))
    {
        if (Sent == 1)
            SendInput(1, &Marker[1], sizeof(INPUT));
        return;
    }
    while (!Markers && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok((BackMoves != 0) == (Expected == Back), "%s: %lu moves for the window behind\n", Change, BackMoves);
    ok((OverMoves != 0) == (Expected == Over), "%s: %lu moves for the window above\n", Change, OverMoves);
    ok(HookMoves == 0, "%s: the low-level hook saw %lu moves\n", Change, HookMoves);
    BackMoves = OverMoves = HookMoves = 0;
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
    HHOOK Hook = NULL;
    BOOL Ready = FALSE, HaveCursor;
    POINT Cursor;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MouseMoveOnWindowChange";
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed: %lu\n", GetLastError());
        return;
    }
    HaveCursor = GetCursorPos(&Cursor);
    ok(HaveCursor, "GetCursorPos failed: %lu\n", GetLastError());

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
        BackMoves = OverMoves = HookMoves = 0;

        ShowWindow(Back, SW_SHOWNA);
        CheckMoves("show the window behind", Back);
        ShowWindow(Back, SW_SHOWNA);
        ShowWindow(Over, SW_SHOWNA);
        CheckMoves("show the window above", Over);
        SetWindowPos(Back, HWND_TOPMOST, 0, 0, 0, 0, CHANGE_FLAGS & ~SWP_NOZORDER);
        CheckMoves("raise the window behind", Back);
        SetWindowPos(Over, HWND_TOPMOST, 0, 0, 0, 0, CHANGE_FLAGS & ~SWP_NOZORDER);
        CheckMoves("raise the window above", Over);
        SetWindowPos(Over, NULL, 0, 0, 190, 190, CHANGE_FLAGS & ~SWP_NOSIZE);
        CheckMoves("size the window above", Over);
        SetWindowPos(Over, NULL, 310, 310, 0, 0, CHANGE_FLAGS & ~SWP_NOMOVE);
        CheckMoves("move the window above", Over);
        ShowWindow(Over, SW_HIDE);
        CheckMoves("hide the window above", Back);
        SetWindowPos(Over, NULL, 600, 300, 0, 0, CHANGE_FLAGS & ~SWP_NOMOVE);
        CheckMoves("move the hidden window away", Back);
        ShowWindow(Over, SW_SHOWNA);
        CheckMoves("show a window beside the cursor", Back);
        DestroyWindow(Over);
        CheckMoves("destroy a window beside the cursor", Back);
    }
    if (Hook)
        UnhookWindowsHookEx(Hook);
    DestroyWindow(Over);
    DestroyWindow(Back);
    DestroyWindow(Focus);
    if (HaveCursor)
        SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
