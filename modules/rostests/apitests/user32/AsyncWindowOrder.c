/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window carries out the requests of another thread in the order they were made
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define MOVE_COUNT 3
#define GUARD_TIMEOUT 60000

static HANDLE s_Ready, s_Requested;
static HWND s_Window;
static LONG s_Moves[MOVE_COUNT];
static LONG s_MoveCount;

static LRESULT CALLBACK
OrderProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const WINDOWPOS *Pos = (const WINDOWPOS *)lParam;

    if (Message == WM_WINDOWPOSCHANGING && !(Pos->flags & SWP_NOMOVE))
    {
        if (s_MoveCount < MOVE_COUNT)
            s_Moves[s_MoveCount] = Pos->x;
        s_MoveCount++;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
OwnerThread(PVOID Parameter)
{
    MSG Message;
    RECT Rect;

    s_Window = CreateWindowExW(0, L"AsyncWindowOrder", L"", WS_POPUP | WS_VISIBLE, 10, 10, 100, 100, NULL, NULL,
                               GetModuleHandleW(NULL), NULL);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    s_MoveCount = 0;
    SetEvent(s_Ready);
    ok(WaitForSingleObject(s_Requested, GUARD_TIMEOUT) == WAIT_OBJECT_0, "The requests did not arrive\n");
    if (!s_Window)
        return 0;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);

    ok(s_MoveCount == MOVE_COUNT, "The window moved %ld times\n", s_MoveCount);
    ok(s_Moves[0] == 100 && s_Moves[1] == 200 && s_Moves[2] == 300, "The window moved to %ld, %ld and %ld\n", s_Moves[0],
       s_Moves[1], s_Moves[2]);
    if (GetWindowRect(s_Window, &Rect))
        ok(Rect.left == 300, "The window stays at %ld\n", Rect.left);
    else
        ok(FALSE, "GetWindowRect failed, error %lu\n", GetLastError());
    ok(IsWindowVisible(s_Window), "The window stays hidden\n");
    DestroyWindow(s_Window);
    return 0;
}

static void
RequestChanges(VOID)
{
    LONG Move;

    for (Move = 1; Move <= MOVE_COUNT; Move++)
    {
        ok(SetWindowPos(s_Window, NULL, 100 * Move, 10, 0, 0,
                        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS),
           "Request %ld failed with %lu\n", Move, GetLastError());
    }
    ok(ShowWindowAsync(s_Window, SW_HIDE), "Hiding the window failed\n");
    ok(ShowWindowAsync(s_Window, SW_SHOWNA), "Showing the window failed\n");
}

START_TEST(AsyncWindowOrder)
{
    WNDCLASSW Class = { 0, OrderProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"AsyncWindowOrder" };
    BOOL Ready, Ended = TRUE;
    HANDLE Thread;

    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "RegisterClassW failed, error %lu\n", GetLastError());
        return;
    }
    s_Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Requested = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(s_Ready != NULL && s_Requested != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    if (s_Ready && s_Requested)
    {
        Thread = CreateThread(NULL, 0, OwnerThread, NULL, 0, NULL);
        ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
        if (Thread)
        {
            Ready = WaitForSingleObject(s_Ready, GUARD_TIMEOUT) == WAIT_OBJECT_0;
            ok(Ready && s_Window != NULL, "The window thread is %sready, window %p\n", Ready ? "" : "not ", s_Window);
            if (Ready && s_Window)
                RequestChanges();
            SetEvent(s_Requested);
            Ended = WaitForSingleObject(Thread, GUARD_TIMEOUT) == WAIT_OBJECT_0;
            ok(Ended, "The window thread did not end\n");
            CloseHandle(Thread);
        }
    }
    if (!Ended)
        return;
    if (s_Ready)
        CloseHandle(s_Ready);
    if (s_Requested)
        CloseHandle(s_Requested);
    UnregisterClassW(L"AsyncWindowOrder", GetModuleHandleW(NULL));
}
