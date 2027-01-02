/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a message sent while PeekMessage runs the window's callbacks still wakes the thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"SentWhilePeeking"
#define WM_SENT (WM_USER + 1)

static HWND s_Window;
static HANDLE s_Queued;
static HANDLE s_Send;
static HANDLE s_Sent;
static BOOL s_Waiting;
static UINT s_Callbacks;
static UINT s_Received;

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_SENT)
    {
        s_Received++;
        return 0;
    }
    if (s_Waiting && Message == WM_WINDOWPOSCHANGED)
    {
        s_Waiting = FALSE;
        s_Callbacks++;
        SetEvent(s_Send);
        WaitForSingleObject(s_Sent, INFINITE);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI SenderThread(LPVOID Parameter)
{
    SetWindowPos(s_Window, NULL, 20, 20, 0, 0, SWP_ASYNCWINDOWPOS | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SetEvent(s_Queued);
    WaitForSingleObject(s_Send, INFINITE);
    if (s_Callbacks != 0)
    {
        SendNotifyMessageW(s_Window, WM_SENT, 0, 0);
        SetEvent(s_Sent);
    }
    return 0;
}

/* Moves the window of another thread, which that thread does the next time it runs its queued events */
static HANDLE QueueMove(void)
{
    HANDLE Thread;
    MSG Message;

    s_Received = 0;
    s_Callbacks = 0;
    s_Waiting = FALSE;
    s_Window = CreateWindowExW(0, CLASSNAME, L"receiver", WS_POPUP, 100, 100, 100, 100, NULL, NULL,
                               GetModuleHandleW(NULL), NULL);
    ok(s_Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    Thread = CreateThread(NULL, 0, SenderThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    WaitForSingleObject(s_Queued, INFINITE);
    return Thread;
}

static void EndMove(HANDLE Thread)
{
    MSG Message;

    SetEvent(s_Send);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ResetEvent(s_Send);
    ResetEvent(s_Sent);
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    DestroyWindow(s_Window);
}

/* A peek for both sent messages and input runs the event and receives what was sent meanwhile */
static void Test_Peek(UINT Kinds, UINT Target, BOOL Ranged)
{
    UINT Flags = ((Kinds & 1) ? PM_QS_INPUT : 0) | ((Kinds & 2) ? PM_QS_POSTMESSAGE : 0) |
                 ((Kinds & 4) ? PM_QS_PAINT : 0) | ((Kinds & 8) ? PM_QS_SENDMESSAGE : 0);
    BOOL Runs = Target != 2 && (Kinds == 0 || (Kinds & 9) == 9);
    HANDLE Thread;
    MSG Message;

    winetest_push_context("peek %08x, window %u, ranged %d", Flags, Target, Ranged);
    Thread = QueueMove();
    s_Waiting = TRUE;
    PeekMessageW(&Message, Target == 0 ? NULL : Target == 1 ? s_Window : (HWND)-1, Ranged ? WM_SENT : 0,
                 Ranged ? WM_SENT : 0, PM_NOREMOVE | Flags);
    s_Waiting = FALSE;
    ok(s_Callbacks == Runs, "%u callbacks\n", s_Callbacks);
    ok(s_Received == Runs, "%u messages received\n", s_Received);
    EndMove(Thread);
    winetest_pop_context();
}

/* The event ends only a wait for sent messages, and none after a peek for input that did not run it */
static void Test_Wait(DWORD Mask, DWORD WaitFlags, UINT PeekFlags)
{
    DWORD Expected = ((Mask & QS_SENDMESSAGE) && PeekFlags != PM_QS_INPUT) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    HANDLE Thread;
    MSG Message;
    DWORD Wait;
    UINT Index;

    winetest_push_context("wait %lx/%lx, peek %x", Mask, WaitFlags, PeekFlags);
    Thread = QueueMove();
    if (PeekFlags != 0)
        PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE | PeekFlags);
    for (Index = 0; Index < 2; Index++)
    {
        Wait = MsgWaitForMultipleObjectsEx(0, NULL, 0, Mask, WaitFlags);
        ok(Wait == Expected, "wait %u returned %lu, expected %lu\n", Index, Wait, Expected);
    }
    EndMove(Thread);
    winetest_pop_context();
}

START_TEST(SentWhilePeeking)
{
    static const DWORD Masks[] =
    {
        QS_ALLINPUT, QS_INPUT, QS_SENDMESSAGE, QS_POSTMESSAGE, QS_PAINT, QS_INPUT | QS_SENDMESSAGE, 0
    };
    static const UINT Peeks[] = { 0, PM_QS_POSTMESSAGE, PM_QS_INPUT };
    WNDCLASSW Class = { 0, WindowProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, CLASSNAME };
    UINT Kinds, Target, Mask, Peek;

    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    s_Queued = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Send = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Sent = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (Kinds = 0; Kinds < 16; Kinds++)
    {
        for (Target = 0; Target < 3; Target++)
        {
            Test_Peek(Kinds, Target, FALSE);
            Test_Peek(Kinds, Target, TRUE);
        }
    }
    for (Mask = 0; Mask < ARRAYSIZE(Masks); Mask++)
    {
        for (Peek = 0; Peek < ARRAYSIZE(Peeks); Peek++)
        {
            Test_Wait(Masks[Mask], 0, Peeks[Peek]);
            Test_Wait(Masks[Mask], MWMO_INPUTAVAILABLE, Peeks[Peek]);
        }
    }
    CloseHandle(s_Queued);
    CloseHandle(s_Send);
    CloseHandle(s_Sent);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
}
