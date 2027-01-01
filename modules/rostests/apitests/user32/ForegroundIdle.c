/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A foreground idle hook runs when the foreground thread waits for messages, never in PeekMessage
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

static UINT IdleCalls, Paints;
static BOOL PostFromHook;

static
LRESULT
CALLBACK
IdleProc(
    INT Code,
    WPARAM wParam,
    LPARAM lParam)
{
    if (Code == HC_ACTION)
    {
        IdleCalls++;
        if (PostFromHook)
            PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static
LRESULT
CALLBACK
WindowProc(
    HWND Window,
    UINT Message,
    WPARAM wParam,
    LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        Paints++;
        ValidateRect(Window, NULL);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static
void
Drain(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static
DWORD
WINAPI
BackgroundThread(
    PVOID Parameter)
{
    UINT *Calls = Parameter;
    HHOOK Hook;

    Drain();
    Hook = SetWindowsHookExW(WH_FOREGROUNDIDLE, IdleProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed, error %lu\n", GetLastError());
    IdleCalls = 0;
    MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    *Calls = IdleCalls;
    UnhookWindowsHookEx(Hook);
    return 0;
}

static
void
TestPeekMessage(void)
{
    MSG Message;
    UINT i;

    IdleCalls = 0;
    PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
    ok(PeekMessageW(&Message, NULL, WM_APP, WM_APP, PM_NOREMOVE), "No message to look at\n");
    ok(IdleCalls == 0, "%u calls when PeekMessage looks at a message\n", IdleCalls);
    ok(PeekMessageW(&Message, NULL, WM_APP, WM_APP, PM_REMOVE), "No message to take\n");
    ok(IdleCalls == 0, "%u calls when PeekMessage takes a message\n", IdleCalls);

    Drain();
    IdleCalls = 0;
    for (i = 0; i < 10; i++)
        PeekMessageW(&Message, NULL, WM_APP, WM_APP, PM_REMOVE);
    ok(IdleCalls == 0, "%u calls when PeekMessage finds nothing\n", IdleCalls);
}

static
void
TestWaits(void)
{
    MSG Message;
    HANDLE Event;
    UINT_PTR Timer;
    DWORD Result;

    Drain();
    IdleCalls = 0;
    PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
    ok(GetMessageW(&Message, NULL, WM_APP, WM_APP) > 0, "GetMessageW failed\n");
    ok(IdleCalls == 0, "%u calls when GetMessage does not wait\n", IdleCalls);

    Drain();
    IdleCalls = 0;
    Timer = SetTimer(NULL, 0, 100, NULL);
    ok(GetMessageW(&Message, NULL, WM_TIMER, WM_TIMER) > 0, "GetMessageW failed\n");
    KillTimer(NULL, Timer);
    ok(IdleCalls != 0, "No call when GetMessage waits\n");

    Drain();
    IdleCalls = 0;
    Timer = SetTimer(NULL, 0, 100, NULL);
    ok(WaitMessage(), "WaitMessage failed, error %lu\n", GetLastError());
    KillTimer(NULL, Timer);
    ok(IdleCalls != 0, "No call when WaitMessage waits\n");

    Drain();
    IdleCalls = 0;
    Result = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_ALLINPUT);
    ok(Result == WAIT_TIMEOUT, "MsgWaitForMultipleObjects returned %lu\n", Result);
    ok(IdleCalls != 0, "No call when MsgWaitForMultipleObjects has no time to wait\n");

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Drain();
    IdleCalls = 0;
    Result = MsgWaitForMultipleObjects(1, &Event, FALSE, 10, QS_ALLINPUT);
    ok(Result == WAIT_TIMEOUT, "MsgWaitForMultipleObjects returned %lu\n", Result);
    ok(IdleCalls != 0, "No call when MsgWaitForMultipleObjects waits\n");
    CloseHandle(Event);
}

static
void
TestPostFromHook(
    HWND Window)
{
    MSG Message;
    UINT_PTR Timer;
    DWORD Result;
    UINT i;

    /* The timer only keeps a lost message from blocking the test */
    Drain();
    Timer = SetTimer(NULL, 0, 5000, NULL);
    PostFromHook = TRUE;
    ok(WaitMessage(), "WaitMessage failed, error %lu\n", GetLastError());
    PostFromHook = FALSE;
    ok(PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE) && Message.message == WM_NULL,
       "WaitMessage did not return for the message from the hook\n");
    KillTimer(NULL, Timer);

    Drain();
    PostFromHook = TRUE;
    Result = MsgWaitForMultipleObjects(0, NULL, FALSE, 5000, QS_ALLINPUT);
    PostFromHook = FALSE;
    ok(Result == WAIT_OBJECT_0, "MsgWaitForMultipleObjects returned %lu\n", Result);

    Drain();
    Paints = 0;
    InvalidateRect(Window, NULL, FALSE);
    PostFromHook = TRUE;
    for (i = 0; i < 100 && !Paints; i++)
    {
        if (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    PostFromHook = FALSE;
    ok(Paints != 0, "No WM_PAINT after %u calls of PeekMessage\n", i);
}

START_TEST(ForegroundIdle)
{
    WNDCLASSW Class = { 0 };
    HWND Window;
    HHOOK Hook;
    HANDLE Thread;
    UINT BackgroundCalls = ~0U;

    Class.lpfnWndProc = WindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ForegroundIdle";
    RegisterClassW(&Class);
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE, 50, 50, 100, 100,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    SetForegroundWindow(Window);
    Drain();
    ok(GetForegroundWindow() == Window, "The window is not in the foreground\n");

    Thread = CreateThread(NULL, 0, BackgroundThread, &BackgroundCalls, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(BackgroundCalls == 0, "%u calls in a thread that is not in the foreground\n", BackgroundCalls);

    Hook = SetWindowsHookExW(WH_FOREGROUNDIDLE, IdleProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed, error %lu\n", GetLastError());

    TestPeekMessage();
    TestWaits();
    TestPostFromHook(Window);

    UnhookWindowsHookEx(Hook);
    DestroyWindow(Window);
    Drain();
}
