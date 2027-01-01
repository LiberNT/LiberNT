/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests when WM_MOUSELEAVE arrives after the mouse went to the window of another thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static HWND s_Tracked;
static HWND s_Other;
static HANDLE s_Ready;
static HANDLE s_Stop;

static HWND
CreateBox(INT X)
{
    HWND hWnd = CreateWindowExW(WS_EX_TOPMOST, L"Static", NULL, WS_POPUP | WS_VISIBLE | SS_NOTIFY, X, 100, 100, 100, NULL, NULL,
                                GetModuleHandleW(NULL), NULL);

    ok(hWnd != NULL, "No window, error %lu\n", GetLastError());
    return hWnd;
}

static VOID
Drain(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static DWORD WINAPI
OtherThread(PVOID Parameter)
{
    s_Other = CreateBox(300);
    Drain();
    SetEvent(s_Ready);
    WaitForSingleObject(s_Stop, INFINITE);
    DestroyWindow(s_Other);
    return 0;
}

static VOID
MoveMouse(INT X)
{
    mouse_event(MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE, MulDiv(X, 65536, GetSystemMetrics(SM_CXSCREEN)) + 20,
                MulDiv(150, 65536, GetSystemMetrics(SM_CYSCREEN)) + 20, 0, 0);
}

/* Windows can post messages of its own to a window under the mouse */
static BOOL
Peek(PMSG Message, HWND hWnd, UINT Type)
{
    while (PeekMessageW(Message, hWnd, Type, Type, PM_REMOVE))
    {
        if (Message->message == WM_MOUSELEAVE || Message->message == WM_USER)
            return TRUE;
        DispatchMessageW(Message);
    }
    return FALSE;
}

static BOOL
StartTracking(DWORD Flags)
{
    TRACKMOUSEEVENT Track = { sizeof(Track), Flags, s_Tracked, HOVER_DEFAULT };
    MSG Message;

    MoveMouse(150);
    do
    {
        if (GetMessageW(&Message, NULL, 0, 0) <= 0)
            return FALSE;
        DispatchMessageW(&Message);
    } while (Message.message != WM_MOUSEMOVE || Message.hwnd != s_Tracked);
    Drain();
    ok(TrackMouseEvent(&Track), "TrackMouseEvent failed, error %lu\n", GetLastError());
    return TRUE;
}

static VOID
Leave(VOID)
{
    TRACKMOUSEEVENT Track = { sizeof(Track), TME_QUERY };
    DWORD Result;

    MoveMouse(350);
    Result = MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT);
    ok(Result == WAIT_OBJECT_0, "The wait returned %#lx\n", Result);
    ok(TrackMouseEvent(&Track), "TME_QUERY failed, error %lu\n", GetLastError());
    ok(Track.dwFlags == 0 && Track.hwndTrack == NULL, "Still tracking %p with %#lx\n", Track.hwndTrack, Track.dwFlags);
}

START_TEST(MouseLeaveOtherThread)
{
    HANDLE Thread;
    MSG Message;
    BOOL Result;

    s_Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Stop = CreateEventW(NULL, FALSE, FALSE, NULL);
    MoveMouse(500);
    s_Tracked = CreateBox(100);
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    ok(Thread != NULL, "No thread, error %lu\n", GetLastError());
    WaitForSingleObject(s_Ready, INFINITE);

    if (StartTracking(TME_LEAVE))
    {
        Leave();
        Result = Peek(&Message, NULL, 0);
        ok(!Result, "The first peek returned %#x\n", Message.message);
        Result = Peek(&Message, NULL, 0);
        ok(Result && Message.message == WM_MOUSELEAVE && Message.hwnd == s_Tracked, "The second peek returned %d, %#x\n", Result,
           Result ? Message.message : 0);
        Result = Peek(&Message, NULL, 0);
        ok(!Result, "The third peek returned %#x\n", Message.message);
    }

    if (StartTracking(TME_LEAVE))
    {
        Leave();
        Result = Peek(&Message, s_Tracked, WM_MOUSELEAVE);
        ok(!Result, "The first filtered peek returned %#x\n", Message.message);
        Result = Peek(&Message, s_Tracked, WM_MOUSELEAVE);
        ok(Result, "The second filtered peek returned nothing\n");
    }

    if (StartTracking(TME_LEAVE))
    {
        Leave();
        ok(PostMessageW(s_Tracked, WM_USER, 0, 0), "PostMessage failed, error %lu\n", GetLastError());
        Result = Peek(&Message, NULL, 0);
        ok(Result && Message.message == WM_USER, "The posted message comes after %#x\n", Result ? Message.message : 0);
        Result = Peek(&Message, NULL, 0);
        ok(!Result, "The peek behind the posted message returned %#x\n", Message.message);
        Result = Peek(&Message, NULL, 0);
        ok(Result && Message.message == WM_MOUSELEAVE, "The last peek returned %#x\n", Result ? Message.message : 0);
    }

    if (StartTracking(TME_LEAVE))
    {
        Leave();
        do
        {
            Result = GetMessageW(&Message, NULL, 0, 0);
        } while (Result > 0 && Message.message != WM_MOUSELEAVE);
        ok(Result && Message.message == WM_MOUSELEAVE && Message.hwnd == s_Tracked, "GetMessage returned %#x\n", Message.message);
    }

    SetEvent(s_Stop);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    DestroyWindow(s_Tracked);
    CloseHandle(s_Stop);
    CloseHandle(s_Ready);
}
