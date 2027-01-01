/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A foreground idle hook runs when the foreground thread waits for messages, never in PeekMessage
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define WM_RELEASE (WM_APP + 1)
#define WM_WATCHDOG (WM_APP + 2)
#define LONG_WAIT 30000

static UINT IdleCalls, Paints;
static BOOL PostFromHook;
static HANDLE SignalFromHook;
static DWORD WaitingThread;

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
            PostThreadMessageW(GetCurrentThreadId(), WM_RELEASE, 0, 0);
        if (SignalFromHook)
            SetEvent(SignalFromHook);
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
WatchdogThread(
    PVOID Parameter)
{
    while (WaitForSingleObject(Parameter, LONG_WAIT) == WAIT_TIMEOUT)
        PostThreadMessageW(WaitingThread, WM_WATCHDOG, 0, 0);
    return 0;
}

static
DWORD
WINAPI
BackgroundThread(
    PVOID Parameter)
{
    UINT *Calls = Parameter;
    DWORD Result;
    HHOOK Hook;

    Drain();
    Hook = SetWindowsHookExW(WH_FOREGROUNDIDLE, IdleProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed, error %lu\n", GetLastError());
    if (!Hook)
        return 0;
    IdleCalls = 0;
    Result = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_POSTMESSAGE);
    ok(Result == WAIT_TIMEOUT, "MsgWaitForMultipleObjects returned %lu\n", Result);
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
    DWORD Result;

    Drain();
    IdleCalls = 0;
    ok(PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0), "PostThreadMessageW failed, error %lu\n", GetLastError());
    ok(GetMessageW(&Message, NULL, WM_APP, WM_WATCHDOG) > 0 && Message.message == WM_APP, "GetMessage got message %x\n", Message.message);
    ok(IdleCalls == 0, "%u calls when GetMessage does not wait\n", IdleCalls);

    PostFromHook = TRUE;
    Result = GetMessageW(&Message, NULL, WM_RELEASE, WM_WATCHDOG);
    PostFromHook = FALSE;
    ok((INT)Result > 0 && Message.message == WM_RELEASE, "GetMessage returned %ld with message %x\n", Result, Message.message);
    ok(IdleCalls != 0, "No call when GetMessage waits\n");

    Drain();
    IdleCalls = 0;
    PostFromHook = TRUE;
    ok(WaitMessage(), "WaitMessage failed, error %lu\n", GetLastError());
    PostFromHook = FALSE;
    ok(PeekMessageW(&Message, NULL, WM_RELEASE, WM_WATCHDOG, PM_REMOVE) && Message.message == WM_RELEASE,
       "WaitMessage did not return for the message from the hook\n");
    ok(IdleCalls != 0, "No call when WaitMessage waits\n");

    Drain();
    IdleCalls = 0;
    Result = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_POSTMESSAGE);
    ok(Result == WAIT_TIMEOUT, "MsgWaitForMultipleObjects returned %lu\n", Result);
    ok(IdleCalls != 0, "No call when MsgWaitForMultipleObjects has no time to wait\n");

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    if (!Event)
        return;

    Drain();
    IdleCalls = 0;
    SignalFromHook = Event;
    Result = MsgWaitForMultipleObjects(1, &Event, FALSE, LONG_WAIT, QS_POSTMESSAGE);
    SignalFromHook = NULL;
    ok(Result == WAIT_OBJECT_0, "MsgWaitForMultipleObjects returned %lu, expected the event\n", Result);
    ok(IdleCalls != 0, "No call when MsgWaitForMultipleObjects waits for an event\n");

    ResetEvent(Event);
    Drain();
    IdleCalls = 0;
    PostFromHook = TRUE;
    Result = MsgWaitForMultipleObjects(1, &Event, FALSE, LONG_WAIT, QS_POSTMESSAGE);
    PostFromHook = FALSE;
    ok(Result == WAIT_OBJECT_0 + 1, "MsgWaitForMultipleObjects returned %lu, expected a message\n", Result);
    ok(PeekMessageW(&Message, NULL, WM_RELEASE, WM_WATCHDOG, PM_REMOVE) && Message.message == WM_RELEASE,
       "MsgWaitForMultipleObjects did not return for the message from the hook\n");
    ok(IdleCalls != 0, "No call when MsgWaitForMultipleObjects waits for a message\n");
    CloseHandle(Event);
}

static
void
TestPaint(
    HWND Window)
{
    MSG Message;
    UINT i;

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
    HANDLE Thread, Done;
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
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        ok(BackgroundCalls == 0, "%u calls in a thread that is not in the foreground\n", BackgroundCalls);
    }

    WaitingThread = GetCurrentThreadId();
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = Done ? CreateThread(NULL, 0, WatchdogThread, Done, 0, NULL) : NULL;
    ok(Thread != NULL, "The watchdog did not start, error %lu\n", GetLastError());
    Hook = SetWindowsHookExW(WH_FOREGROUNDIDLE, IdleProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookExW failed, error %lu\n", GetLastError());

    if (Thread && Hook)
    {
        TestPeekMessage();
        TestWaits();
        TestPaint(Window);
    }

    if (Hook)
        UnhookWindowsHookEx(Hook);
    if (Thread)
    {
        SetEvent(Done);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (Done)
        CloseHandle(Done);
    DestroyWindow(Window);
    Drain();
}
