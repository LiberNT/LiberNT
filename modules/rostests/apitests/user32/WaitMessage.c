/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that WaitMessage returns for new input and leaves it in the queue
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "precomp.h"

#define WM_TEST     (WM_APP + 1)
#define WM_RELEASE  (WM_APP + 2)

typedef enum
{
    InputSend,
    InputSendTimeout,
    InputSendNotify,
    InputSendCallback,
    InputWinEvent,
    InputPost
} INPUT_KIND;

static HWND TestWindow;
static HANDLE DoneEvent;
static ULONG Calls;

/* Leaves a message behind, so that a WaitMessage that runs this and keeps waiting returns too */
static VOID
CountCall(VOID)
{
    ++Calls;
    ok(PostMessageW(TestWindow, WM_RELEASE, 0, 0), "PostMessageW failed with %lu\n", GetLastError());
}

static LRESULT CALLBACK
TestWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_TEST)
    {
        CountCall();
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static VOID CALLBACK
TestWinEvent(HWINEVENTHOOK Hook, DWORD Event, HWND hwnd, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    CountCall();
}

static VOID CALLBACK
SendResult(HWND hwnd, UINT uMsg, ULONG_PTR Data, LRESULT Result)
{
}

static DWORD WINAPI
InputThread(LPVOID Parameter)
{
    DWORD_PTR Result;
    BOOL Success = TRUE;

    switch ((INPUT_KIND)(ULONG_PTR)Parameter)
    {
        case InputSend:
            SendMessageW(TestWindow, WM_TEST, 0, 0);
            break;
        case InputSendTimeout:
            Success = SendMessageTimeoutW(TestWindow, WM_TEST, 0, 0, SMTO_NORMAL, USER_TIMER_MAXIMUM, &Result) != 0;
            break;
        case InputSendNotify:
            Success = SendNotifyMessageW(TestWindow, WM_TEST, 0, 0);
            break;
        case InputSendCallback:
            Success = SendMessageCallbackW(TestWindow, WM_TEST, 0, 0, SendResult, 0);
            break;
        case InputWinEvent:
            NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, TestWindow, OBJID_CLIENT, CHILDID_SELF);
            break;
        case InputPost:
            Success = PostMessageW(TestWindow, WM_TEST, 0, 0);
            break;
    }
    ok(Success, "the input failed with %lu\n", GetLastError());

    /* A message sent with a callback goes away with its sender */
    WaitForSingleObject(DoneEvent, INFINITE);
    return 0;
}

static VOID
DrainMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static VOID
TestInput(PCSTR Name, INPUT_KIND Kind, WORD Bit, BOOL Queued)
{
    PCSTR When = Queued ? "queued before" : "any time";
    HANDLE Thread;
    DWORD Status;
    ULONG Round;
    BOOL Result;

    DrainMessages();
    GetQueueStatus(QS_ALLINPUT);
    ResetEvent(DoneEvent);
    Calls = 0;

    Thread = CreateThread(NULL, 0, InputThread, (LPVOID)(ULONG_PTR)Kind, 0, NULL);
    ok(Thread != NULL, "%s, %s: CreateThread failed with %lu\n", Name, When, GetLastError());
    if (!Thread)
        return;

    if (Queued)
    {
        Status = MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, Bit, MWMO_INPUTAVAILABLE);
        ok(Status == WAIT_OBJECT_0, "%s, %s: the wait for the input returned 0x%lx\n", Name, When, Status);
        ok(Calls == 0, "%s, %s: %lu calls before WaitMessage\n", Name, When, Calls);
    }

    for (Round = 0; Round < 2; ++Round)
    {
        Result = WaitMessage();
        ok(Result, "%s, %s: WaitMessage %lu failed with %lu\n", Name, When, Round, GetLastError());
        ok(Calls == 0, "%s, %s: %lu calls inside WaitMessage %lu\n", Name, When, Calls, Round);
    }
    Status = GetQueueStatus(QS_ALLINPUT);
    ok(Status == MAKELONG(Bit, Bit), "%s, %s: status 0x%lx\n", Name, When, Status);

    /* The last peek can run the call that posts WM_RELEASE */
    DrainMessages();
    DrainMessages();
    ok(Calls == 1, "%s, %s: %lu calls at the end\n", Name, When, Calls);
    Status = GetQueueStatus(QS_ALLINPUT);
    ok(Status == 0, "%s, %s: status at the end 0x%lx\n", Name, When, Status);

    SetEvent(DoneEvent);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(WaitMessage)
{
    static const struct
    {
        PCSTR Name;
        INPUT_KIND Kind;
        WORD Bit;
    } Inputs[] =
    {
        { "SendMessage", InputSend, QS_SENDMESSAGE },
        { "SendMessageTimeout", InputSendTimeout, QS_SENDMESSAGE },
        { "SendNotifyMessage", InputSendNotify, QS_SENDMESSAGE },
        { "SendMessageCallback", InputSendCallback, QS_SENDMESSAGE },
        { "WinEvent", InputWinEvent, QS_SENDMESSAGE },
        { "PostMessage", InputPost, QS_POSTMESSAGE },
    };
    WNDCLASSW Class = { 0 };
    HWINEVENTHOOK Hook;
    ULONG Index;

    Class.lpfnWndProc = TestWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"WaitMessageTest";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed with %lu\n", GetLastError());
    TestWindow = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 10, 10, NULL, NULL, Class.hInstance, NULL);
    DoneEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hook = SetWinEventHook(EVENT_OBJECT_VALUECHANGE, EVENT_OBJECT_VALUECHANGE, NULL, TestWinEvent,
                           GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    ok(TestWindow && DoneEvent && Hook, "setup failed with %lu\n", GetLastError());
    if (TestWindow && DoneEvent && Hook)
    {
        for (Index = 0; Index < ARRAYSIZE(Inputs); ++Index)
        {
            TestInput(Inputs[Index].Name, Inputs[Index].Kind, Inputs[Index].Bit, TRUE);
            TestInput(Inputs[Index].Name, Inputs[Index].Kind, Inputs[Index].Bit, FALSE);
        }
    }

    if (Hook)
        UnhookWinEvent(Hook);
    if (DoneEvent)
        CloseHandle(DoneEvent);
    if (TestWindow)
        DestroyWindow(TestWindow);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
