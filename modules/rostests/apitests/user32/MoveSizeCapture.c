/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check how the default move and size commands respect mouse capture
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"

static UINT Commands, Enters, Exits, Clicks;

static LRESULT CALLBACK
WindowProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_MOVE || (wParam & 0xfff0) == SC_SIZE)
                Commands++;
            break;
        case WM_ENTERSIZEMOVE:
            Enters++;
            break;
        case WM_EXITSIZEMOVE:
            Exits++;
            break;
        case WM_COMMAND:
            if (LOWORD(wParam) == 1 && HIWORD(wParam) == BN_CLICKED)
                Clicks++;
            break;
        default:
            break;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
CheckCommand(HWND Window, HWND Owner, WPARAM Command)
{
    MSG Message;
    BOOL Pending;

    if (Owner)
        SetCapture(Owner);
    ok(GetCapture() == Owner, "Expected capture by %p, got %p\n", Owner, GetCapture());
    Commands = Enters = Exits = 0;

    /* A move or size loop consumes this release. Without a loop it stays queued. */
    if (!PostMessageW(Window, WM_LBUTTONUP, 0, 0))
    {
        ok(FALSE, "Could not post button release: %lu\n", GetLastError());
        goto done;
    }
    SendMessageW(Window, WM_SYSCOMMAND, Command, MAKELPARAM(50, 50));
    Pending = PeekMessageW(&Message, NULL, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE);
    ok(Commands == 1, "Command %#x: received %u times\n", (UINT)Command, Commands);
    ok(Enters == !Owner && Exits == !Owner, "Command %#x, capture %p: entered %u, exited %u times\n", (UINT)Command, Owner, Enters, Exits);
    ok(GetCapture() == Owner, "Command %#x: capture changed from %p to %p\n", (UINT)Command, Owner, GetCapture());
    ok(Pending == !!Owner, "Command %#x, capture %p: release pending %d\n", (UINT)Command, Owner, Pending);

done:
    if (GetCapture())
        ReleaseCapture();
}

static void
CheckButton(HWND Window, HWND Button)
{
    MSG Message;
    BOOL Pending;
    LPARAM Point = MAKELPARAM(10, 10);

    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, Point);
    ok(GetCapture() == Button, "Button did not capture the mouse\n");
    ok(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED, "Button was not pushed\n");
    Commands = Enters = Exits = Clicks = 0;
    if (!PostMessageW(Button, WM_LBUTTONUP, 0, Point))
    {
        ok(FALSE, "Could not post button release: %lu\n", GetLastError());
        SendMessageW(Button, WM_LBUTTONUP, 0, Point);
        return;
    }
    SendMessageW(Window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(50, 50));
    ok(Commands == 1, "Expected one move command, got %u\n", Commands);
    ok(!Enters && !Exits, "Entered %u, exited %u times\n", Enters, Exits);
    ok(GetCapture() == Button, "Caption press took capture from the button\n");
    ok(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED, "Button lost the pressed state\n");
    Pending = PeekMessageW(&Message, Button, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE);
    ok(Pending, "Move loop consumed the button release\n");
    if (Pending)
        DispatchMessageW(&Message);
    ok(Clicks == 1, "Got %u BN_CLICKED notifications\n", Clicks);
    ok(!GetCapture(), "Button still has capture\n");
    ok(!(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED), "Button is still pushed\n");
}

START_TEST(MoveSizeCapture)
{
    WNDCLASSW Class = { 0 };
    HWND Window, Button;
    POINT Cursor;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MoveSizeCapture";
    if (!GetCursorPos(&Cursor) || !RegisterClassW(&Class))
    {
        ok(FALSE, "Setup failed: %lu\n", GetLastError());
        return;
    }

    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"", WS_POPUP | WS_BORDER | WS_VISIBLE, 20, 20, 200, 150, NULL, NULL, Class.hInstance, NULL);
    Button = CreateWindowW(L"BUTTON", L"", WS_VISIBLE | WS_CHILD | BS_OWNERDRAW, 10, 10, 80, 40, Window, (HMENU)UlongToHandle(1), Class.hInstance, NULL);
    ok(Window && Button, "Window creation failed: %lu\n", GetLastError());
    if (Window && Button)
    {
        SetForegroundWindow(Window);
        CheckButton(Window, Button);
        CheckCommand(Window, Button, SC_MOVE);
        CheckCommand(Window, Window, SC_MOVE);
        CheckCommand(Window, Button, SC_SIZE + WMSZ_RIGHT);
        CheckCommand(Window, Window, SC_SIZE + WMSZ_RIGHT);
        CheckCommand(Window, NULL, SC_MOVE);
        CheckCommand(Window, NULL, SC_SIZE + WMSZ_RIGHT);
    }
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    SetCursorPos(Cursor.x, Cursor.y);
}
