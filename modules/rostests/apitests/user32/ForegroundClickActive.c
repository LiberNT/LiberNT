/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test a click on a window that is active in its own queue while another process has the foreground
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define CLICK_CLASS L"ForegroundClickActive"

static HWND TestWindow, ChildWindow;
static BOOL Clicked, DestroyOnActivate;
static CHAR Sequence[512];

static VOID
Record(HWND hWnd, PCSTR Name)
{
    if (hWnd == ChildWindow)
        StringCchCatA(Sequence, ARRAYSIZE(Sequence), "child:");
    StringCchCatA(Sequence, ARRAYSIZE(Sequence), Name);
    StringCchCatA(Sequence, ARRAYSIZE(Sequence), " ");
}

static LRESULT CALLBACK
WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    switch (Message)
    {
        case WM_MOUSEACTIVATE:
            Record(hWnd, "mouseactivate");
            break;
        case WM_ACTIVATEAPP:
            Record(hWnd, wParam ? "activateapp1" : "activateapp0");
            break;
        case WM_NCACTIVATE:
            Record(hWnd, wParam ? "ncactivate1" : "ncactivate0");
            if (wParam && DestroyOnActivate)
            {
                DestroyWindow(hWnd);
                return TRUE;
            }
            break;
        case WM_ACTIVATE:
            Record(hWnd, LOWORD(wParam) == WA_CLICKACTIVE ? "activate2" : LOWORD(wParam) ? "activate1" : "activate0");
            break;
        case WM_SETFOCUS:
            Record(hWnd, "setfocus");
            break;
        case WM_KILLFOCUS:
            Record(hWnd, "killfocus");
            break;
        case WM_PARENTNOTIFY:
            Record(hWnd, "parentnotify");
            break;
        case WM_NCDESTROY:
            Clicked = TRUE;
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
            break;
        case WM_LBUTTONDOWN:
            Record(hWnd, "down");
            break;
        case WM_LBUTTONUP:
            Clicked = TRUE;
            break;
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static VOID CALLBACK
ForegroundProc(HWINEVENTHOOK Hook, DWORD Event, HWND hWnd, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
Click(HWND hWnd)
{
    INPUT Input[2] = { 0 };
    RECT Rect;
    POINT Center;
    MSG Message;
    UINT Sent;

    ok_int(GetWindowRect(hWnd, &Rect), TRUE);
    Center.x = (Rect.left + Rect.right) / 2;
    Center.y = (Rect.top + Rect.bottom) / 2;
    ok_int(SetCursorPos(Center.x, Center.y), TRUE);
    if (WindowFromPoint(Center) != hWnd)
    {
        ok(FALSE, "Window %p covers the window to click\n", WindowFromPoint(Center));
        return FALSE;
    }

    Clicked = FALSE;
    Sequence[0] = 0;
    Input[0].type = INPUT_MOUSE;
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].type = INPUT_MOUSE;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    Sent = SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT));
    ok_int(Sent, ARRAYSIZE(Input));
    if (Sent != ARRAYSIZE(Input))
        return FALSE;
    while (!Clicked && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return Clicked;
}

static BOOL
GiveForeground(HWND Shell)
{
    MSG Message;
    BOOL Set;

    Set = SetForegroundWindow(Shell);
    ok(Set, "SetForegroundWindow failed: %lu\n", GetLastError());
    while (Set && GetForegroundWindow() != Shell && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok(GetForegroundWindow() == Shell, "The foreground window is %p, expected %p\n", GetForegroundWindow(), Shell);
    ok(GetActiveWindow() == NULL, "The active window is %p, expected none\n", GetActiveWindow());
    return GetForegroundWindow() == Shell;
}

static BOOL
ActivateInBackground(HWND Shell)
{
    ok_int(LockSetForegroundWindow(LSFW_LOCK), TRUE);
    SetActiveWindow(TestWindow);
    LockSetForegroundWindow(LSFW_UNLOCK);
    ok(GetActiveWindow() == TestWindow, "The active window is %p, expected %p\n", GetActiveWindow(), TestWindow);
    ok(GetForegroundWindow() == Shell, "The foreground window is %p, expected %p\n", GetForegroundWindow(), Shell);
    return GetActiveWindow() == TestWindow && GetForegroundWindow() == Shell;
}

static VOID
TestClick(HWND Shell, HWND Target, BOOL Active, PCSTR Expected)
{
    if (!GiveForeground(Shell) || (Active && !ActivateInBackground(Shell)) || !Click(Target))
        return;
    ok(GetForegroundWindow() == TestWindow, "%s: the foreground window is %p, expected the clicked window %p\n",
       Expected, GetForegroundWindow(), TestWindow);
    ok(GetActiveWindow() == TestWindow, "%s: the active window is %p, expected the clicked window %p\n",
       Expected, GetActiveWindow(), TestWindow);
    ok_str(Sequence, Expected);
}

static VOID
TestDestroy(HWND Shell)
{
    if (!GiveForeground(Shell) || !ActivateInBackground(Shell))
        return;
    DestroyOnActivate = TRUE;
    if (!Click(ChildWindow))
        return;
    ok_int(IsWindow(TestWindow), FALSE);
    ok(GetActiveWindow() == NULL, "The active window is %p, expected none\n", GetActiveWindow());
    ok_str(Sequence, "ncactivate1 ncactivate0 activate0 activateapp0 killfocus ");
}

START_TEST(ForegroundClickActive)
{
    HWND Shell = GetShellWindow();
    HWINEVENTHOOK Hook;
    WNDCLASSW Class = { 0 };
    POINT Cursor;

    if (!Shell)
    {
        skip("No shell window to take the foreground\n");
        return;
    }

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = CLICK_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed: %lu\n", GetLastError());
    TestWindow = CreateWindowExW(WS_EX_TOPMOST, CLICK_CLASS, NULL, WS_POPUP | WS_VISIBLE, 100, 100, 200, 150, NULL,
                                 NULL, Class.hInstance, NULL);
    ok(TestWindow != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    ChildWindow = CreateWindowExW(0, CLICK_CLASS, NULL, WS_CHILD, 0, 0, 200, 150, TestWindow, NULL, Class.hInstance,
                                  NULL);
    ok(ChildWindow != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, ForegroundProc, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    if (TestWindow && ChildWindow && Hook)
    {
        ok_int(GetCursorPos(&Cursor), TRUE);
        if (Click(TestWindow))
        {
            TestClick(Shell, TestWindow, FALSE, "mouseactivate activateapp1 ncactivate1 activate2 setfocus down ");
            TestClick(Shell, TestWindow, TRUE, "ncactivate1 down ");
            ShowWindow(ChildWindow, SW_SHOWNA);
            TestClick(Shell, ChildWindow, FALSE, "parentnotify child:mouseactivate mouseactivate activateapp1 ncactivate1 "
                      "activate2 setfocus child:down ");
            TestClick(Shell, ChildWindow, TRUE, "ncactivate1 parentnotify child:mouseactivate mouseactivate child:down ");
            TestDestroy(Shell);
        }
        SetCursorPos(Cursor.x, Cursor.y);
    }
    if (Hook)
        UnhookWinEvent(Hook);
    if (IsWindow(TestWindow))
        DestroyWindow(TestWindow);
    UnregisterClassW(CLICK_CLASS, Class.hInstance);
}
