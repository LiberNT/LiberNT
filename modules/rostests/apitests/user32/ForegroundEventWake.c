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
    { "activation, SendMessage without a sent message", TRUE, FALSE, FALSE, TRUE },
};

static const WAKE_CASE HandshakeCase[] = { { "handshake", FALSE, TRUE, FALSE, FALSE } };

typedef enum _FAULT
{
    FAULT_NONE,
    FAULT_TARGET_SETTLE,
    FAULT_SOURCE_READY,
    FAULT_TARGET_GO,
    FAULT_SOURCE_DONE
} FAULT;

static const PCSTR FaultNames[] = { "none", "target waits for Settle", "source waits for Ready", "target waits for Go",
                                    "source waits for Done" };

typedef struct _MOUSE_MOVE
{
    BOOL Moved;
    UINT Attempts;
    DWORD Error;
    POINT Wanted, Cursor;
    HWND Hit;
} MOUSE_MOVE;

static HANDLE Ready, Go, Settle, Done, Stop, Thread;
static const WAKE_CASE *CaseList;
static UINT CaseCount;
static FAULT Fault;
static BOOL FaultReached;
static HWND TargetWindow, SourceWindow;
static LONG ActivatedAfterSend, SentAfterSend;
static DWORD StatusAfterSend, WaitAfterSend;
static LONG Sequence;
static LONG ActivatedAt, SentAt;
static DWORD ActivatedStatus, SentStatus;
static DWORD WaitResult, QueueStatus, StatusAfterPump;
static LONG ActivatedBeforePump, SentBeforePump;
static MOUSE_MOVE TargetMove;
static DWORD TrackError;
static BOOL Tracking, Left;
static HRESULT (WINAPI *pDwmFlush)(void);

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

static BOOL IsFault(FAULT Point)
{
    if (Fault != Point)
        return FALSE;
    FaultReached = TRUE;
    return TRUE;
}

static BOOL SourceWait(HANDLE Object, FAULT Point)
{
    HANDLE Objects[] = { Object, Thread };
    DWORD Result;

    do
    {
        Pump();
        Result = IsFault(Point) ? WAIT_FAILED
                                : MsgWaitForMultipleObjects(ARRAYSIZE(Objects), Objects, FALSE, INFINITE, QS_ALLINPUT);
    } while (Result == WAIT_OBJECT_0 + ARRAYSIZE(Objects));
    return Result == WAIT_OBJECT_0;
}

static BOOL TargetWait(HANDLE Object, FAULT Point)
{
    HANDLE Objects[] = { Object, Stop };

    return WaitForMultipleObjects(ARRAYSIZE(Objects), Objects, FALSE, INFINITE) == WAIT_OBJECT_0 && !IsFault(Point);
}

static DWORD WINAPI TargetThread(PVOID Parameter)
{
    UINT i;

    TargetWindow = CreateWindowExW(WS_EX_TOOLWINDOW, L"ForegroundEventWakeTarget", L"target", WS_OVERLAPPEDWINDOW,
                                   300, 0, 200, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!TargetWindow)
        return 0;
    ShowWindow(TargetWindow, SW_SHOWNOACTIVATE);

    for (i = 0; i < CaseCount; i++)
    {
        if (!TargetWait(Settle, FAULT_TARGET_SETTLE))
            break;
        Pump();
        ActivatedAt = SentAt = 0;
        Sequence = 0;
        SetEvent(Ready);
        if (!TargetWait(Go, FAULT_TARGET_GO))
            break;

        WaitResult = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_ALLINPUT);
        QueueStatus = GetQueueStatus(QS_ALLINPUT);
        ActivatedBeforePump = ActivatedAt;
        SentBeforePump = SentAt;
        if (CaseList[i].DrainBySend)
        {
            SendMessageW(SourceWindow, WM_NULL, 0, 0);
            ActivatedAfterSend = ActivatedAt;
            SentAfterSend = SentAt;
            StatusAfterSend = GetQueueStatus(QS_SENDMESSAGE);
            WaitAfterSend = MsgWaitForMultipleObjectsEx(0, NULL, 0, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE);
        }
        Pump();
        StatusAfterPump = GetQueueStatus(QS_SENDMESSAGE);
        SetEvent(Done);
    }

    DestroyWindow(TargetWindow);
    return 0;
}

static BOOL PumpUntil(HWND Window, UINT Awaited, DWORD Timeout)
{
    DWORD End = GetTickCount() + Timeout;
    LONG Remaining;
    MSG Message;

    for (;;)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            DispatchMessageW(&Message);
            if (Message.message == Awaited && Message.hwnd == Window)
                return TRUE;
        }
        Remaining = (LONG)(End - GetTickCount());
        if (Remaining <= 0 || MsgWaitForMultipleObjects(0, NULL, FALSE, Remaining, QS_ALLINPUT) != WAIT_OBJECT_0)
            return FALSE;
    }
}

static BOOL SetCursorInto(HWND Window, LONG Offset, POINT *Point)
{
    RECT Rect;

    if (!GetClientRect(Window, &Rect))
        return FALSE;
    Point->x = Rect.right / 2 + Offset;
    Point->y = Rect.bottom / 2;
    return ClientToScreen(Window, Point) && SetCursorPos(Point->x, Point->y);
}

// The first move can miss a window that was just shown, so each attempt goes to another pixel.
static void MoveMouseInto(HWND Window, MOUSE_MOVE *Move)
{
    ZeroMemory(Move, sizeof(*Move));
    while (!Move->Moved && Move->Attempts < 5)
    {
        SetLastError(ERROR_SUCCESS);
        Move->Moved = SetCursorInto(Window, Move->Attempts, &Move->Wanted);
        Move->Error = GetLastError();
        Move->Moved = Move->Moved && PumpUntil(Window, WM_MOUSEMOVE, 3000);
        Move->Attempts++;
        GetCursorPos(&Move->Cursor);
        Move->Hit = WindowFromPoint(Move->Cursor);
    }
}

static void CheckMove(PCSTR Name, HWND Window, const MOUSE_MOVE *Move)
{
    if (Move->Attempts > 1)
        trace("mouse leave: the %s needed %u moves\n", Name, Move->Attempts);
    ok(Move->Moved, "mouse leave: no WM_MOUSEMOVE in the %s %p after %u moves, error %lu, cursor %ld,%ld, "
       "expected %ld,%ld, window there %p\n", Name, Window, Move->Attempts, Move->Error, Move->Cursor.x,
       Move->Cursor.y, Move->Wanted.x, Move->Wanted.y, Move->Hit);
}

static DWORD WINAPI TrackThread(PVOID Parameter)
{
    TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE };

    TargetWindow = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"ForegroundEventWake", L"target",
                                   WS_OVERLAPPEDWINDOW, 300, 0, 200, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!TargetWindow)
        return 0;
    ShowWindow(TargetWindow, SW_SHOWNOACTIVATE);
    if (pDwmFlush)
        pDwmFlush();
    Track.hwndTrack = TargetWindow;
    MoveMouseInto(TargetWindow, &TargetMove);
    if (TargetMove.Moved)
    {
        Tracking = TrackMouseEvent(&Track);
        TrackError = GetLastError();
    }
    Pump();
    SetEvent(Ready);
    if (TargetWait(Go, FAULT_TARGET_GO))
    {
        WaitResult = MsgWaitForMultipleObjects(0, NULL, FALSE, 0, QS_ALLINPUT);
        QueueStatus = GetQueueStatus(QS_ALLINPUT);
        SendMessageW(SourceWindow, WM_NULL, 0, 0);
        StatusAfterSend = GetQueueStatus(QS_SENDMESSAGE);
        Left = PumpUntil(TargetWindow, WM_MOUSELEAVE, 10000);
        Pump();
        StatusAfterPump = GetQueueStatus(QS_SENDMESSAGE);
        SetEvent(Done);
    }
    DestroyWindow(TargetWindow);
    return 0;
}

static BOOL JoinThread(PCSTR Name, FAULT Point)
{
    BOOL Joined;

    SetEvent(Stop);
    while (MsgWaitForMultipleObjects(1, &Thread, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        Pump();
    Joined = WaitForSingleObject(Thread, 0) == WAIT_OBJECT_0;
    ok(Joined, "%s, fault '%s': the target thread did not end\n", Name, FaultNames[Point]);
    if (Joined)
    {
        CloseHandle(Thread);
        ok(FaultReached == (Point != FAULT_NONE), "%s, fault '%s': reached %d\n", Name, FaultNames[Point],
           FaultReached);
    }
    return Joined;
}

static void CheckMouseLeave(void)
{
    trace("mouse leave: wait %lu, status %#lx, after SendMessage %#lx, after pump %#lx\n", WaitResult, QueueStatus,
          StatusAfterSend, StatusAfterPump);
    ok(WaitResult == WAIT_OBJECT_0, "mouse leave: MsgWaitForMultipleObjects returned %lu\n", WaitResult);
    ok(HIWORD(QueueStatus) & QS_SENDMESSAGE, "mouse leave: GetQueueStatus returned %#lx\n", QueueStatus);
    ok(LOWORD(QueueStatus) & QS_SENDMESSAGE, "mouse leave: GetQueueStatus returned %#lx\n", QueueStatus);
    ok(StatusAfterSend == 0, "mouse leave: QS_SENDMESSAGE set after SendMessage (%#lx)\n", StatusAfterSend);
    ok(Left, "mouse leave: the target got no WM_MOUSELEAVE\n");
    ok(StatusAfterPump == 0, "mouse leave: QS_SENDMESSAGE set after the queue was read (%#lx)\n", StatusAfterPump);
}

static BOOL TestMouseLeave(FAULT Point)
{
    BOOL IsReady, IsDone = FALSE;
    MOUSE_MOVE SourceMove;
    POINT Start;

    Fault = Point;
    FaultReached = FALSE;
    Tracking = FALSE;
    ResetEvent(Ready);
    ResetEvent(Go);
    ResetEvent(Done);
    ResetEvent(Stop);
    SetWindowPos(SourceWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ok(SetCursorInto(SourceWindow, 0, &Start), "mouse leave: SetCursorPos failed: %lu\n", GetLastError());
    Pump();
    Thread = CreateThread(NULL, 0, TrackThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return TRUE;

    IsReady = SourceWait(Ready, FAULT_SOURCE_READY);
    if (IsReady)
    {
        CheckMove("target", TargetWindow, &TargetMove);
        if (TargetMove.Moved)
            ok(Tracking, "mouse leave: TrackMouseEvent failed: %lu\n", TrackError);
        if (Tracking)
        {
            MoveMouseInto(SourceWindow, &SourceMove);
            CheckMove("source", SourceWindow, &SourceMove);
            if (SourceMove.Moved)
            {
                SetEvent(Go);
                IsDone = SourceWait(Done, FAULT_SOURCE_DONE);
            }
        }
    }
    ok(IsReady == (Point != FAULT_SOURCE_READY) && IsDone == (Point == FAULT_NONE),
       "mouse leave, fault '%s': ready %d, done %d\n", FaultNames[Point], IsReady, IsDone);
    if (IsDone)
        CheckMouseLeave();
    return JoinThread("mouse leave", Point);
}

static BOOL TestCase(const WAKE_CASE *Case, HWND Window)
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
    if (!SourceWait(Done, FAULT_SOURCE_DONE))
        return FALSE;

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
    ok(!(HIWORD(StatusAfterPump) & QS_SENDMESSAGE), "%s: QS_SENDMESSAGE still set after the queue was read (%#lx)\n",
       Case->Name, StatusAfterPump);
    ok(!(LOWORD(StatusAfterPump) & QS_SENDMESSAGE), "%s: QS_SENDMESSAGE set again after the queue was read (%#lx)\n",
       Case->Name, StatusAfterPump);

    if (Case->DrainBySend)
    {
        trace("%s: after SendMessage activated %ld, sent %ld, status %#lx, wait %lu\n", Case->Name,
              ActivatedAfterSend, SentAfterSend, StatusAfterSend, WaitAfterSend);
        ok(SentAfterSend == (Case->Send ? 1 : 0), "%s: sent message handled at %ld during SendMessage\n", Case->Name,
           SentAfterSend);
        ok(ActivatedAfterSend == 0, "%s: activated during SendMessage\n", Case->Name);
        if (Case->Send)
        {
            ok(!(LOWORD(SentStatus) & QS_SENDMESSAGE),
               "%s: QS_SENDMESSAGE set in the sent message handler (%#lx)\n", Case->Name, SentStatus);
        }
        ok(!(HIWORD(StatusAfterSend) & QS_SENDMESSAGE),
           "%s: QS_SENDMESSAGE still set after SendMessage with the activation still queued (%#lx)\n", Case->Name,
           StatusAfterSend);
        ok(!(LOWORD(StatusAfterSend) & QS_SENDMESSAGE),
           "%s: QS_SENDMESSAGE set again after SendMessage with the activation still queued (%#lx)\n", Case->Name,
           StatusAfterSend);
        ok(WaitAfterSend == WAIT_TIMEOUT, "%s: a wait after SendMessage returned %lu\n", Case->Name, WaitAfterSend);
    }
    else if (Case->Activate && Case->Send)
    {
        ok(SentAt == 1 && ActivatedAt == 2, "%s: sent message handled at %ld, activation at %ld\n", Case->Name, SentAt,
           ActivatedAt);
        ok(!(LOWORD(SentStatus) & QS_SENDMESSAGE),
           "%s: QS_SENDMESSAGE set again in the sent message handler (%#lx)\n", Case->Name, SentStatus);
    }

    Set = SetForegroundWindow(Window);
    ok(Set, "%s: SetForegroundWindow back to the source failed\n", Case->Name);
    Pump();
    return TRUE;
}

static BOOL RunCases(const WAKE_CASE *List, UINT Count, FAULT Point)
{
    BOOL Completed;
    UINT i;

    CaseList = List;
    CaseCount = Count;
    Fault = Point;
    FaultReached = FALSE;
    ResetEvent(Ready);
    ResetEvent(Go);
    ResetEvent(Settle);
    ResetEvent(Done);
    ResetEvent(Stop);

    Thread = CreateThread(NULL, 0, TargetThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return TRUE;

    for (i = 0; i < Count; i++)
    {
        SetEvent(Settle);
        if (!SourceWait(Ready, FAULT_SOURCE_READY) || !TestCase(&List[i], SourceWindow))
            break;
    }
    Completed = i == Count;
    ok(Completed == (Point == FAULT_NONE), "Fault '%s': stopped at case %u of %u, error %lu\n", FaultNames[Point], i,
       Count, GetLastError());

    return JoinThread("cases", Point);
}

static BOOL RunAll(void)
{
    FAULT Point;

    SetForegroundWindow(SourceWindow);
    Pump();
    if (GetForegroundWindow() != SourceWindow)
    {
        skip("the window could not take the foreground\n");
        return TRUE;
    }
    if (!RunCases(Cases, ARRAYSIZE(Cases), FAULT_NONE))
        return FALSE;
    for (Point = FAULT_TARGET_SETTLE; Point <= FAULT_SOURCE_DONE; Point++)
    {
        if (!RunCases(HandshakeCase, ARRAYSIZE(HandshakeCase), Point))
            return FALSE;
    }
    if (!TestMouseLeave(FAULT_NONE))
        return FALSE;
    for (Point = FAULT_SOURCE_READY; Point <= FAULT_SOURCE_DONE; Point++)
    {
        if (!TestMouseLeave(Point))
            return FALSE;
    }
    return TRUE;
}

START_TEST(ForegroundEventWake)
{
    HANDLE *Events[] = { &Ready, &Go, &Settle, &Done, &Stop };
    WNDCLASSW Class = { 0 };
    BOOL Created = TRUE, Joined = TRUE;
    UINT i;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ForegroundEventWake";
    RegisterClassW(&Class);
    Class.lpfnWndProc = TargetProc;
    Class.lpszClassName = L"ForegroundEventWakeTarget";
    RegisterClassW(&Class);

    pDwmFlush = (PVOID)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    for (i = 0; i < ARRAYSIZE(Events); i++)
    {
        *Events[i] = CreateEventW(NULL, Events[i] == &Stop, FALSE, NULL);
        Created = Created && *Events[i] != NULL;
    }
    ok(Created, "CreateEvent failed: %lu\n", GetLastError());

    SourceWindow = CreateWindowExW(WS_EX_TOOLWINDOW, L"ForegroundEventWake", L"source",
                                   WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 100, NULL, NULL, Class.hInstance, NULL);
    ok(SourceWindow != NULL, "CreateWindowEx failed: %lu\n", GetLastError());

    if (Created && SourceWindow)
        Joined = RunAll();
    if (!Joined)
        return;

    if (SourceWindow)
        DestroyWindow(SourceWindow);
    for (i = 0; i < ARRAYSIZE(Events); i++)
    {
        if (*Events[i])
            CloseHandle(*Events[i]);
    }
}
