/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a click on a child window of another thread activates the top-level window it is in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND Frame, Other, Child;
static HANDLE ChildThreadHandle;
static HANDLE ChildReady, ChildClicked, ChildDone, OtherClicked;

static LRESULT CALLBACK
ClickWindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_LBUTTONUP && hWnd == Child)
        SetEvent(ChildClicked);
    else if (Message == WM_LBUTTONUP && hWnd == Other)
        SetEvent(OtherClicked);
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static void
PumpMessages(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void
WaitPumping(HANDLE Event)
{
    while (MsgWaitForMultipleObjects(1, &Event, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
        PumpMessages();
}

static BOOL
SendClick(HWND hWnd)
{
    INPUT Input[2] = { 0 };
    POINT Center;
    RECT Rect;
    UINT Sent;

    GetWindowRect(hWnd, &Rect);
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
    if (Sent == 1)
        SendInput(1, &Input[1], sizeof(INPUT));
    return Sent == ARRAYSIZE(Input);
}

static DWORD WINAPI
ChildThread(LPVOID Parameter)
{
    MSG Message;
    RECT Rect;

    UNREFERENCED_PARAMETER(Parameter);
    GetClientRect(Frame, &Rect);
    Child = CreateWindowExW(0, L"ChildThreadClick", L"child", WS_CHILD | WS_VISIBLE, 0, 0, Rect.right, Rect.bottom,
                            Frame, NULL, GetModuleHandleW(NULL), NULL);
    ok(Child != NULL, "CreateWindowExW of the child failed: %lu\n", GetLastError());
    SetEvent(ChildReady);
    if (Child == NULL)
        return 0;
    while (MsgWaitForMultipleObjects(1, &ChildDone, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    DestroyWindow(Child);
    return 0;
}

static void
TestChildClick(void)
{
    HWND Foreground;

    PumpMessages();
    if (!SendClick(Other))
        return;
    WaitPumping(OtherClicked);
    PumpMessages();
    Foreground = GetForegroundWindow();
    ok(Foreground == Other, "After a click on the other window the foreground window is %p, not %p\n", Foreground,
       Other);

    ChildThreadHandle = CreateThread(NULL, 0, ChildThread, NULL, 0, NULL);
    ok(ChildThreadHandle != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (ChildThreadHandle == NULL)
        return;
    WaitPumping(ChildReady);
    if (Child == NULL)
        return;
    PumpMessages();

    if (!SendClick(Child))
        return;
    WaitPumping(ChildClicked);
    PumpMessages();
    Foreground = GetForegroundWindow();
    ok(Foreground == Frame, "After a click on the child of another thread the foreground window is %p, not %p\n",
       Foreground, Frame);
    ok(GetActiveWindow() == Frame, "The active window of the frame's thread is %p, not %p\n", GetActiveWindow(), Frame);
}

START_TEST(ChildThreadClickActivate)
{
    WNDCLASSW Class = { 0 };
    POINT Cursor;

    Class.lpfnWndProc = ClickWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ChildThreadClick";
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed: %lu\n", GetLastError());
        return;
    }
    GetCursorPos(&Cursor);
    ChildReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    ChildClicked = CreateEventW(NULL, FALSE, FALSE, NULL);
    OtherClicked = CreateEventW(NULL, FALSE, FALSE, NULL);
    ChildDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    Frame = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"frame", WS_POPUP | WS_VISIBLE, 100, 100, 300, 200,
                            NULL, NULL, Class.hInstance, NULL);
    Other = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"other", WS_POPUP | WS_VISIBLE, 450, 100, 200, 150,
                            NULL, NULL, Class.hInstance, NULL);
    ok(Frame != NULL && Other != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    ok(ChildReady != NULL && ChildClicked != NULL && OtherClicked != NULL && ChildDone != NULL,
       "CreateEventW failed: %lu\n", GetLastError());
    if (Frame != NULL && Other != NULL && ChildReady != NULL && ChildClicked != NULL && OtherClicked != NULL &&
        ChildDone != NULL)
        TestChildClick();

    if (ChildThreadHandle != NULL)
    {
        SetEvent(ChildDone);
        WaitPumping(ChildThreadHandle);
        CloseHandle(ChildThreadHandle);
    }
    if (Other != NULL)
        DestroyWindow(Other);
    if (Frame != NULL)
        DestroyWindow(Frame);
    if (ChildDone != NULL)
        CloseHandle(ChildDone);
    if (OtherClicked != NULL)
        CloseHandle(OtherClicked);
    if (ChildClicked != NULL)
        CloseHandle(ChildClicked);
    if (ChildReady != NULL)
        CloseHandle(ChildReady);
    SetCursorPos(Cursor.x, Cursor.y);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
