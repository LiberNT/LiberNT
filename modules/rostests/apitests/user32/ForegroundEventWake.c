/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a thread learns that another thread made its window the foreground window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WM_TEST_SENT (WM_APP + 1)

typedef struct _WAKE_CASE
{
    PCSTR Name;
    BOOL Activate;
    BOOL Send;
    BOOL SendFirst;
    BOOL DrainBySend;
} WAKE_CASE;

static const WAKE_CASE Cases[] =
{
    { "activation", TRUE, FALSE, FALSE, FALSE },
    { "sent message", FALSE, TRUE, FALSE, FALSE },
    { "activation, then sent message", TRUE, TRUE, FALSE, FALSE },
    { "sent message, then activation", TRUE, TRUE, TRUE, FALSE },
    { "sent message received in SendMessage", TRUE, TRUE, FALSE, TRUE },
};

static HANDLE Ready, Go, Settle, Done;
static HWND TargetWindow, SourceWindow;
static UINT CurrentCase;
static LONG ActivatedAfterSend, SentAfterSend;
static DWORD StatusAfterSend;
static LONG Sequence;
static LONG ActivatedAt, SentAt;
static DWORD ActivatedStatus, SentStatus;
static DWORD WaitResult, QueueStatus, StatusAfterPump;
static LONG ActivatedBeforePump, SentBeforePump;
static BOOL TargetFailed;

static LRESULT CALLBACK TargetProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && ActivatedAt == 0)
    {
        ActivatedAt = ++Sequence;
        ActivatedStatus = GetQueueStatus(QS_SENDMESSAGE);
    }
    else if (Message == WM_TEST_SENT && SentAt == 0)
    {
        SentAt = ++Sequence;
        SentStatus = GetQueueStatus(QS_SENDMESSAGE);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static BOOL WaitPumping(HANDLE Object)
{
    DWORD Result;

    for (;;)
    {
        Result = MsgWaitForMultipleObjects(1, &Object, FALSE, INFINITE, QS_ALLINPUT);
        if (Result == WAIT_OBJECT_0)
            return TRUE;
        if (Result != WAIT_OBJECT_0 + 1)
        {
            ok(0, "MsgWaitForMultipleObjects returned %lu, error %lu\n", Result, GetLastError());
            return FALSE;
        }
        Pump();
    }
}

static DWORD WINAPI TargetThread(PVOID Parameter)
{
    UINT i;

    TargetWindow = CreateWindowExW(0, L"ForegroundEventWakeTarget", L"target", WS_OVERLAPPEDWINDOW, 300, 0, 200, 100,
                                   NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!TargetWindow)
    {
        TargetFailed = TRUE;
        SetEvent(Ready);
        return 0;
    }
    ShowWindow(TargetWindow, SW_SHOWNOACTIVATE);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (WaitForSingleObject(Settle, INFINITE) != WAIT_OBJECT_0)
        {
            TargetFailed = TRUE;
            break;
        }
        Pump();
        ActivatedAt = SentAt = 0;
        Sequence = 0;
        SetEvent(Ready);
        if (WaitForSingleObject(Go, INFINITE) != WAIT_OBJECT_0)
        {
            TargetFailed = TRUE;
            break;
        }

        WaitResult = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_ALLINPUT);
        QueueStatus = GetQueueStatus(QS_ALLINPUT);
        ActivatedBeforePump = ActivatedAt;
        SentBeforePump = SentAt;
        if (Cases[CurrentCase].DrainBySend)
        {
            SendMessageW(SourceWindow, WM_NULL, 0, 0);
            ActivatedAfterSend = ActivatedAt;
            SentAfterSend = SentAt;
            StatusAfterSend = GetQueueStatus(QS_SENDMESSAGE);
        }
        Pump();
        StatusAfterPump = GetQueueStatus(QS_SENDMESSAGE);
        SetEvent(Done);
    }

    DestroyWindow(TargetWindow);
    return 0;
}

static void TestCase(const WAKE_CASE *Case, HWND Window)
{
    BOOL Set = TRUE;
    BOOL Sent = TRUE;

    if (Case->Send && Case->SendFirst)
        Sent = SendNotifyMessageW(TargetWindow, WM_TEST_SENT, 0, 0);
    if (Case->Activate)
        Set = SetForegroundWindow(TargetWindow);
    if (Case->Send && !Case->SendFirst)
        Sent = SendNotifyMessageW(TargetWindow, WM_TEST_SENT, 0, 0);
    ok(Set, "%s: SetForegroundWindow failed\n", Case->Name);
    ok(Sent, "%s: SendNotifyMessage failed: %lu\n", Case->Name, GetLastError());

    SetEvent(Go);
    if (!WaitPumping(Done))
        return;

    trace("%s: wait %lu, status %#lx, activated %ld/%ld (%#lx), sent %ld/%ld (%#lx), after %#lx\n", Case->Name,
          WaitResult, QueueStatus, ActivatedBeforePump, ActivatedAt, ActivatedStatus, SentBeforePump, SentAt,
          SentStatus, StatusAfterPump);
    ok(WaitResult == WAIT_OBJECT_0, "%s: MsgWaitForMultipleObjects returned %lu\n", Case->Name, WaitResult);
    ok(HIWORD(QueueStatus) & QS_SENDMESSAGE, "%s: GetQueueStatus returned %#lx\n", Case->Name, QueueStatus);
    ok(LOWORD(QueueStatus) & QS_SENDMESSAGE, "%s: GetQueueStatus returned %#lx\n", Case->Name, QueueStatus);
    ok(ActivatedBeforePump == 0, "%s: the target was activated before it read its queue\n", Case->Name);
    ok(SentBeforePump == 0, "%s: the target got the sent message before it read its queue\n", Case->Name);
    ok((ActivatedAt != 0) == Case->Activate, "%s: activated at %ld\n", Case->Name, ActivatedAt);
    ok((SentAt != 0) == Case->Send, "%s: sent message handled at %ld\n", Case->Name, SentAt);
    ok(!(LOWORD(StatusAfterPump) & QS_SENDMESSAGE), "%s: QS_SENDMESSAGE still set after the queue was read (%#lx)\n",
       Case->Name, StatusAfterPump);

    if (Case->DrainBySend)
    {
        trace("%s: after SendMessage activated %ld, sent %ld, status %#lx\n", Case->Name, ActivatedAfterSend,
              SentAfterSend, StatusAfterSend);
        ok(SentAfterSend == 1, "%s: sent message handled at %ld during SendMessage\n", Case->Name, SentAfterSend);
        ok(ActivatedAfterSend == 0, "%s: activated during SendMessage\n", Case->Name);
        ok(!(LOWORD(SentStatus) & QS_SENDMESSAGE), "%s: QS_SENDMESSAGE set in the sent message handler (%#lx)\n",
           Case->Name, SentStatus);
        ok(!(LOWORD(StatusAfterSend) & QS_SENDMESSAGE),
           "%s: QS_SENDMESSAGE set after SendMessage with the activation still queued (%#lx)\n", Case->Name,
           StatusAfterSend);
    }
    else if (Case->Activate && Case->Send)
    {
        ok(SentAt == 1 && ActivatedAt == 2, "%s: sent message handled at %ld, activation at %ld\n", Case->Name, SentAt,
           ActivatedAt);
        ok(!(LOWORD(SentStatus) & QS_SENDMESSAGE),
           "%s: QS_SENDMESSAGE still set once no sent message was queued (%#lx)\n", Case->Name, SentStatus);
    }

    Set = SetForegroundWindow(Window);
    ok(Set, "%s: SetForegroundWindow back to the source failed\n", Case->Name);
    Pump();
}

START_TEST(ForegroundEventWake)
{
    WNDCLASSW Class = { 0 };
    HWND Window = NULL;
    HANDLE Thread = NULL;
    UINT i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ForegroundEventWake";
    RegisterClassW(&Class);
    Class.lpfnWndProc = TargetProc;
    Class.lpszClassName = L"ForegroundEventWakeTarget";
    RegisterClassW(&Class);

    Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Go = CreateEventW(NULL, FALSE, FALSE, NULL);
    Settle = CreateEventW(NULL, FALSE, FALSE, NULL);
    Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Ready && Go && Settle && Done, "CreateEvent failed: %lu\n", GetLastError());
    if (!Ready || !Go || !Settle || !Done)
        goto Cleanup;

    Window = CreateWindowExW(0, L"ForegroundEventWake", L"source", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100,
                             NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    if (!Window)
        goto Cleanup;
    SetForegroundWindow(Window);
    Pump();
    SourceWindow = Window;
    if (GetForegroundWindow() != Window)
    {
        skip("the window could not take the foreground\n");
        goto Cleanup;
    }

    Thread = CreateThread(NULL, 0, TargetThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        goto Cleanup;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        SetEvent(Settle);
        if (!WaitPumping(Ready))
            break;
        ok(!TargetFailed, "the target thread failed\n");
        if (TargetFailed)
            break;
        CurrentCase = i;
        TestCase(&Cases[i], Window);
    }

    SetEvent(Settle);
    SetEvent(Go);
    WaitPumping(Thread);

Cleanup:
    if (Thread)
        CloseHandle(Thread);
    if (Window)
        DestroyWindow(Window);
    if (Done)
        CloseHandle(Done);
    if (Settle)
        CloseHandle(Settle);
    if (Go)
        CloseHandle(Go);
    if (Ready)
        CloseHandle(Ready);
}
