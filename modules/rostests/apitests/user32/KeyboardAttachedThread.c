/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a thread sharing an input queue does not retrieve key messages for another thread's window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <imm.h>

#define CLASSNAME L"KeyboardAttachedThread"
#define TEST_KEY VK_F8
#define WAIT_TRIES 2000

static HANDLE s_Command, s_Done;
static volatile LONG s_Quit;
static HWND s_PeerWnd;
static UINT s_PeerKeys, s_PeerOwn;

static void
KeyInput(INPUT *Input, WORD Vk, BOOL Up)
{
    ZeroMemory(Input, sizeof(*Input));
    Input->type = INPUT_KEYBOARD;
    Input->ki.wVk = Vk;
    Input->ki.dwFlags = Up ? KEYEVENTF_KEYUP : 0;
}

/* The raw input thread updates the async key state while it queues the event */
static BOOL
WaitForKey(BOOL Down)
{
    UINT Try;

    for (Try = 0; Try < WAIT_TRIES; Try++)
    {
        if (!!(GetAsyncKeyState(TEST_KEY) & 0x8000) == Down)
            return TRUE;
        Sleep(1);
    }
    return FALSE;
}

static DWORD WINAPI
PeerThread(PVOID Param)
{
    MSG Msg;

    s_PeerWnd = CreateWindowW(CLASSNAME, L"peer", WS_OVERLAPPEDWINDOW, 400, 50, 200, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(s_Done);
    for (;;)
    {
        WaitForSingleObject(s_Command, INFINITE);
        if (s_Quit)
            break;
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            if (Msg.message >= WM_KEYFIRST && Msg.message <= WM_KEYLAST)
                s_PeerKeys++;
            else if (Msg.message == WM_APP && Msg.hwnd == s_PeerWnd)
                s_PeerOwn++;
            DispatchMessageW(&Msg);
        }
        SetEvent(s_Done);
    }
    DestroyWindow(s_PeerWnd);
    return 0;
}

static void
RunPeer(void)
{
    SetEvent(s_Command);
    ok(WaitForSingleObject(s_Done, 5000) == WAIT_OBJECT_0, "the peer thread did not answer\n");
}

START_TEST(KeyboardAttachedThread)
{
    WNDCLASSW wc = { 0 };
    HWND hwnd;
    HANDLE Thread;
    DWORD PeerTid;
    INPUT Input;
    MSG Msg;
    UINT Down = 0, Up = 0, Other = 0;

    ok(ImmDisableIME(-1), "ImmDisableIME failed\n");
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = CLASSNAME;
    ok(RegisterClassW(&wc) != 0, "RegisterClassW failed with error %lu\n", GetLastError());
    hwnd = CreateWindowW(CLASSNAME, CLASSNAME, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300, 150, NULL, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindowW failed with error %lu\n", GetLastError());
    if (!hwnd)
        return;

    s_Command = CreateEventW(NULL, FALSE, FALSE, NULL);
    s_Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, PeerThread, NULL, 0, &PeerTid);
    ok(Thread != NULL, "CreateThread failed with error %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitForSingleObject(s_Done, 5000) == WAIT_OBJECT_0, "the peer thread did not start\n");
    ok(s_PeerWnd != NULL, "the peer window was not created\n");

    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    ok(AttachThreadInput(PeerTid, GetCurrentThreadId(), TRUE), "AttachThreadInput failed with error %lu\n", GetLastError());
    RunPeer();

    if (GetForegroundWindow() != hwnd || GetFocus() != hwnd)
    {
        skip("the test window is not the foreground window with the keyboard focus\n");
    }
    else
    {
        s_PeerKeys = s_PeerOwn = 0;
        KeyInput(&Input, TEST_KEY, FALSE);
        ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed with error %lu\n", GetLastError());
        ok(WaitForKey(TRUE), "the key was not queued\n");
        ok(PostMessageW(s_PeerWnd, WM_APP, 0, 0), "PostMessageW failed with error %lu\n", GetLastError());

        /* The peer thread shares the queue but owns no window the key is for */
        RunPeer();
        ok(s_PeerKeys == 0, "the peer thread retrieved %u key messages\n", s_PeerKeys);
        ok(s_PeerOwn == 1, "the peer thread retrieved its own message %u times\n", s_PeerOwn);

        KeyInput(&Input, TEST_KEY, TRUE);
        ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed with error %lu\n", GetLastError());
        ok(WaitForKey(FALSE), "the key was not released\n");
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            if (Msg.message == WM_KEYDOWN && Msg.hwnd == hwnd && Msg.wParam == TEST_KEY)
                Down++;
            else if (Msg.message == WM_KEYUP && Msg.hwnd == hwnd && Msg.wParam == TEST_KEY)
                Up++;
            else if (Msg.message >= WM_KEYFIRST && Msg.message <= WM_KEYLAST)
                Other++;
            DispatchMessageW(&Msg);
        }
        ok(Down == 1, "the focus window got %u key down messages\n", Down);
        ok(Up == 1, "the focus window got %u key up messages\n", Up);
        ok(Other == 0, "the focus window got %u other key messages\n", Other);
    }

    ok(AttachThreadInput(PeerTid, GetCurrentThreadId(), FALSE), "AttachThreadInput failed with error %lu\n", GetLastError());
    InterlockedExchange(&s_Quit, 1);
    SetEvent(s_Command);
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the peer thread did not exit\n");
    CloseHandle(Thread);
    CloseHandle(s_Command);
    CloseHandle(s_Done);
    DestroyWindow(hwnd);
    UnregisterClassW(CLASSNAME, wc.hInstance);
}
