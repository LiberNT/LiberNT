/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A mouse move that another thread of the same input queue took is no longer pending for a thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND hParent, hChild;
static HANDLE ChildReady, MoveSent, ChildLooked, MoveTaken;
static BOOL Moved;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_MOUSEMOVE)
        Moved = TRUE;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static DWORD WINAPI
ChildThread(LPVOID Parameter)
{
    MSG Message;
    DWORD Result, Status;
    BOOL Found;

    hChild = CreateWindowExW(WS_EX_NOPARENTNOTIFY, L"AttachedQueueChild", NULL, WS_CHILD | WS_VISIBLE | WS_DISABLED,
                             0, 0, 300, 300, hParent, NULL, NULL, NULL);
    ok(hChild != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SetEvent(ChildReady);

    /* Look at the queue before the parent's thread, whose window the move is for */
    WaitForSingleObject(MoveSent, INFINITE);
    Found = PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(ChildLooked);

    /* Windows wakes this thread first, and the parent's thread gets the move after this thread looked */
    while (MsgWaitForMultipleObjectsEx(1, &MoveTaken, INFINITE, QS_ALLINPUT, 0) != WAIT_OBJECT_0)
        Found |= PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    ok(!Found, "the child's thread found a message\n");

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        ok(Message.message != WM_MOUSEMOVE, "the child's thread got the move too\n");
        DispatchMessageW(&Message);
    }
    Status = GetQueueStatus(QS_ALLINPUT);
    ok(!(HIWORD(Status) & QS_MOUSEMOVE), "a mouse move is still pending: 0x%08lx\n", Status);
    Result = MsgWaitForMultipleObjectsEx(0, NULL, 0, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    ok(Result == WAIT_TIMEOUT, "the wait found input: 0x%lx\n", Result);

    DestroyWindow(hChild);
    return 0;
}

static VOID
PumpUntil(HANDLE Event, const BOOL *Flag)
{
    MSG Message;

    for (;;)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        if (Flag && *Flag)
            return;
        if (MsgWaitForMultipleObjectsEx(Event ? 1 : 0, &Event, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 && Event)
            return;
    }
}

/* Answers sent messages only, so a mouse move stays in the queue */
static VOID
WaitAndAnswer(HANDLE Event)
{
    MSG Message;

    while (MsgWaitForMultipleObjectsEx(1, &Event, INFINITE, QS_SENDMESSAGE, 0) != WAIT_OBJECT_0)
        PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
}

static VOID
MoveTo(INT x, INT y)
{
    INPUT Input;

    ZeroMemory(&Input, sizeof(Input));
    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input.mi.dx = MulDiv(x, 65536, GetSystemMetrics(SM_CXSCREEN)) + 32;
    Input.mi.dy = MulDiv(y, 65536, GetSystemMetrics(SM_CYSCREEN)) + 32;
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed with %lu\n", GetLastError());
}

START_TEST(AttachedQueueMouseMove)
{
    WNDCLASSW Class = { 0 };
    HANDLE Thread;
    POINT Old;

    GetCursorPos(&Old);
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpfnWndProc = ParentProc;
    Class.lpszClassName = L"AttachedQueueParent";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    Class.lpfnWndProc = DefWindowProcW;
    Class.lpszClassName = L"AttachedQueueChild";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());

    ChildReady = CreateEventW(NULL, FALSE, FALSE, NULL);
    MoveTaken = CreateEventW(NULL, FALSE, FALSE, NULL);
    MoveSent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ChildLooked = CreateEventW(NULL, FALSE, FALSE, NULL);
    SetCursorPos(5, 5);
    hParent = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"AttachedQueueParent", NULL, WS_POPUP | WS_VISIBLE,
                              100, 100, 300, 300, NULL, NULL, NULL, NULL);
    ok(hParent != NULL, "CreateWindowExW failed with %lu\n", GetLastError());

    Thread = CreateThread(NULL, 0, ChildThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (hParent && Thread)
    {
        PumpUntil(ChildReady, NULL);
        Moved = FALSE;
        MoveTo(200, 200);
        SetEvent(MoveSent);
        WaitAndAnswer(ChildLooked);
        PumpUntil(NULL, &Moved);
        SetEvent(MoveTaken);
        PumpUntil(Thread, NULL);
    }
    CloseHandle(Thread);
    DestroyWindow(hParent);
    SetCursorPos(Old.x, Old.y);
    CloseHandle(ChildReady);
    CloseHandle(MoveTaken);
    CloseHandle(MoveSent);
    CloseHandle(ChildLooked);
    UnregisterClassW(L"AttachedQueueChild", NULL);
    UnregisterClassW(L"AttachedQueueParent", NULL);
}
