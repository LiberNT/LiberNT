/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the input that a window delegates to another thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <windowsx.h>

#define DELEGATE_POINTER 0x1000
#define DELEGATE_BUTTONS 0x0004

#define HANDLE_PASS 1
#define HANDLE_DROP 2
#define HANDLE_KEEP 3

#define CONTEXT_VALUE ((PVOID)(ULONG_PTR)0x1234567)

#define MAX_EVENTS 64
#define MAX_ACTIONS 4
#define WAIT_MASK (QS_ALLINPUT | QS_POINTER | QS_TOUCH)

typedef INT (CALLBACK *DELEGATE_PROC)(MSG *Msg, PVOID Context);

static BOOL (WINAPI *pDelegateInput)(DWORD ThreadId, DELEGATE_PROC Proc, PVOID Context, HWND hWnd, UINT Flags, ULONG Reserved);
static BOOL (WINAPI *pHandleDelegatedInput)(const MSG *Msg, UINT Action);

/* What the target thread does with one message, and what is left of it */
typedef struct
{
    UINT Message;
    UINT32 PointerId;
    BYTE Actions[MAX_ACTIONS];
    BYTE ActionCount;
    INT Result;
} DELEGATED_EVENT;

/* The numbers of the contacts start again at some point, so they say nothing about the order */
typedef struct
{
    UINT Message;
    UINT32 PointerId;
    UINT Contact;
} RECORD;

typedef enum
{
    TaskNone,
    TaskCallback,
    TaskQueue,
    TaskPeek,
    TaskLook,
    TaskClear,
    TaskEnd,
} TASK;

static DWORD TargetId;
static HANDLE TaskEvent, DoneEvent, InsideEvent, GoOnEvent, ArrivedEvent;
static TASK Task;
static DELEGATED_EVENT Events[MAX_EVENTS];
static UINT EventCount, Expected;
static LONG Arrived;
static BOOL Checks, BlockInside;
static HWND Window;
static RECORD Seen[MAX_EVENTS * 2];
static UINT SeenCount;
static ULONG Seed;
static HRESULT (WINAPI *pDwmFlush)(void);
static LONG TouchX = 150;
static BOOL Drawn;
static UINT WantedClicks, EarlyClicks;
static BOOL Cleared;

/* What is left of a round goes with a contact that is touched elsewhere */
#define CLEAR_X 170

static UINT Random(UINT Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

static BOOL IsPointerMessage(UINT Message)
{
    return Message >= WM_POINTERUPDATE && Message <= WM_POINTERLEAVE;
}

static BOOL IsButtonMessage(UINT Message)
{
    return Message == WM_LBUTTONDOWN || Message == WM_LBUTTONUP;
}

static LRESULT CALLBACK WindowProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (IsPointerMessage(Message) || IsButtonMessage(Message))
    {
        if (IsPointerMessage(Message))
        {
            ok(GetCurrentThreadId() != TargetId, "0x%x went to the procedure on the wrong thread\n", Message);
            DWORD Position = GetMessagePos();
            POINT Cursor;

            ok(GetCursorPos(&Cursor), "error %lu\n", GetLastError());
            ok(GET_X_LPARAM(Position) == Cursor.x && GET_Y_LPARAM(Position) == Cursor.y, "0x%x: got 0x%lx, the mouse is at %ld,%ld\n",
               Message, Position, Cursor.x, Cursor.y);
        }
        if (SeenCount < _countof(Seen))
        {
            Seen[SeenCount].Message = Message;
            Seen[SeenCount++].PointerId = IsPointerMessage(Message) ? GET_POINTERID_WPARAM(wParam) : 0;
        }
        return 0;
    }
    if (Message == WM_NCHITTEST)
        return HTCLIENT;
    if (Message == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static void Arrive(LONG Count)
{
    InterlockedExchangeAdd(&Arrived, Count);
    SetEvent(ArrivedEvent);
}

static void CheckWrongMessages(const MSG *Msg)
{
    MSG Copy;
    UINT i, Action;

    for (i = 0; i < 9; i++)
    {
        for (Action = HANDLE_PASS; Action <= HANDLE_KEEP; Action++)
        {
            Copy = *Msg;
            switch (i)
            {
                case 0: Copy.hwnd = NULL; break;
                case 1: Copy.message++; break;
                case 2: Copy.wParam = 0; break;
                case 3: Copy.wParam ^= 0x10000; break;
                case 4: Copy.lParam ^= 1; break;
                case 5: Copy.time ^= 1; break;
                case 6: Copy.pt.x++; break;
                case 7: Copy.pt.y--; break;
                case 8: ZeroMemory(&Copy, sizeof(Copy)); break;
            }
            SetLastError(0xbeef);
            if (Action == HANDLE_KEEP)
            {
                ok(pHandleDelegatedInput(&Copy, Action), "changed field %u: error %lu\n", i, GetLastError());
                continue;
            }
            ok(!pHandleDelegatedInput(&Copy, Action), "changed field %u, action %u: it was accepted\n", i, Action);
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "changed field %u, action %u: error %lu\n", i, Action, GetLastError());
        }
    }
    for (i = 0; i < 8; i++)
    {
        Action = i == 0 ? 0 : HANDLE_KEEP + i;
        SetLastError(0xbeef);
        ok(!pHandleDelegatedInput(Msg, Action), "action %u was accepted\n", Action);
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "action %u: error %lu\n", Action, GetLastError());
    }
    for (Action = 0; Action <= HANDLE_KEEP + 1; Action++)
    {
        SetLastError(0xbeef);
        if (Action == HANDLE_KEEP)
        {
            ok(pHandleDelegatedInput(NULL, Action), "no message: error %lu\n", GetLastError());
            continue;
        }
        ok(!pHandleDelegatedInput(NULL, Action), "no message, action %u: it was accepted\n", Action);
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "no message, action %u: error %lu\n", Action, GetLastError());
    }
}

static void CheckMessage(const MSG *Msg)
{
    POINTER_INFO Info;
    POINT Cursor;
    DWORD Position = GetMessagePos();

    ok(Msg->hwnd == Window, "got window %p, expected %p\n", Msg->hwnd, Window);
    ok(GetCurrentThreadId() == TargetId, "the callback is on another thread\n");
    ok(InSendMessageEx(NULL) == ISMEX_NOSEND, "got 0x%lx\n", InSendMessageEx(NULL));
    ok(GetMessageExtraInfo() == 0, "got 0x%Ix\n", (ULONG_PTR)GetMessageExtraInfo());
    ok(GET_X_LPARAM(Position) == Msg->pt.x && GET_Y_LPARAM(Position) == Msg->pt.y, "got position 0x%lx\n", Position);
    if (!IsPointerMessage(Msg->message))
        return;

    /* The contact is in the parameter, and the mouse is where it was */
    ok(GET_X_LPARAM(Msg->lParam) == 150 && GET_Y_LPARAM(Msg->lParam) == 140, "0x%x: got 0x%Ix\n", Msg->message, (ULONG_PTR)Msg->lParam);
    ok(GetCursorPos(&Cursor), "error %lu\n", GetLastError());
    ok(Msg->pt.x == Cursor.x && Msg->pt.y == Cursor.y, "0x%x: got %ld,%ld, the mouse is at %ld,%ld\n", Msg->message, Msg->pt.x,
       Msg->pt.y, Cursor.x, Cursor.y);
    ZeroMemory(&Info, sizeof(Info));
    ok(GetPointerInfo(GET_POINTERID_WPARAM(Msg->wParam), &Info), "error %lu\n", GetLastError());
    ok(Info.pointerId == GET_POINTERID_WPARAM(Msg->wParam), "got pointer %u\n", Info.pointerId);
    ok(Info.pointerType == PT_TOUCH, "got type %lu\n", Info.pointerType);
    ok(Info.hwndTarget == Window, "got target %p\n", Info.hwndTarget);
    ok(LOWORD(Info.pointerFlags) == HIWORD(Msg->wParam), "got flags 0x%x\n", Info.pointerFlags);
}

static void RunActions(const MSG *Msg, DELEGATED_EVENT *Event, BOOL Queue)
{
    BOOL Gone = FALSE, Result;
    MSG Copy = *Msg;
    UINT i;

    if (Checks)
    {
        CheckMessage(Msg);
        if (IsPointerMessage(Msg->message))
            CheckWrongMessages(Msg);
    }
    for (i = 0; i < Event->ActionCount; i++)
    {
        SetLastError(0xbeef);
        Result = pHandleDelegatedInput((i & 1) ? &Copy : Msg, Event->Actions[i]);
        ok(Result == (!Gone || Event->Actions[i] == HANDLE_KEEP), "action %u of message 0x%x: got %d, it is %s\n", Event->Actions[i], Msg->message, Result,
           Gone ? "decided" : "open");
        if (!Result)
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
        if (Queue && Event->Actions[i] != HANDLE_KEEP)
            Gone = TRUE;
    }
}

static INT CALLBACK DelegateProc(MSG *Msg, PVOID Context)
{
    DELEGATED_EVENT *Event;

    if (Task == TaskClear)
    {
        ok(pHandleDelegatedInput(Msg, HANDLE_DROP), "error %lu\n", GetLastError());
        if (Msg->message == WM_POINTERLEAVE && GET_X_LPARAM(Msg->lParam) == CLEAR_X)
            Cleared = TRUE;
        return HANDLE_DROP;
    }

    ok(Context == CONTEXT_VALUE, "got context %p\n", Context);
    ok(EventCount < Expected, "message 0x%x was not expected\n", Msg->message);
    if (EventCount >= Expected)
        return HANDLE_DROP;

    Event = &Events[EventCount];
    Event->Message = Msg->message;
    Event->PointerId = IsPointerMessage(Msg->message) ? GET_POINTERID_WPARAM(Msg->wParam) : 0;
    if (BlockInside)
    {
        SetEvent(InsideEvent);
        WaitForSingleObject(GoOnEvent, INFINITE);
        SetLastError(0xbeef);
        ok(!pHandleDelegatedInput(Msg, HANDLE_PASS), "the window of the message is gone\n");
        trace("handling a message of a window that is gone: error %lu\n", GetLastError());
    }
    else
    {
        RunActions(Msg, Event, FALSE);
    }
    EventCount++;
    Arrive(1);
    return Event->Result;
}

static void WaitForInput(void)
{
    MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, WAIT_MASK, MWMO_INPUTAVAILABLE);
}

static void RunCallbackTask(void)
{
    MSG Msg;

    while (EventCount < Expected)
    {
        WaitForInput();
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            ok(!IsPointerMessage(Msg.message) && !IsButtonMessage(Msg.message), "0x%x was returned\n", Msg.message);
            DispatchMessageW(&Msg);
        }
    }
}

static void RunQueueTask(void)
{
    MSG Msg, Last = { 0 };
    BOOL Again = FALSE;
    DELEGATED_EVENT *Event;
    UINT i;

    while (EventCount < Expected)
    {
        GetMessageW(&Msg, NULL, 0, 0);
        if (!IsPointerMessage(Msg.message))
        {
            DispatchMessageW(&Msg);
            continue;
        }
        if (!Again)
            Arrive(1);
        else
            ok(RtlEqualMemory(&Last, &Msg, sizeof(Msg)), "0x%x came instead of 0x%x again\n", Msg.message, Last.message);
        Last = Msg;
        Event = &Events[EventCount];
        Event->Message = Msg.message;
        Event->PointerId = GET_POINTERID_WPARAM(Msg.wParam);
        RunActions(&Msg, Event, TRUE);

        Again = TRUE;
        for (i = 0; i < Event->ActionCount; i++)
        {
            if (Event->Actions[i] != HANDLE_KEEP)
                Again = FALSE;
        }
        EventCount++;
    }
}

static void RunPeekTask(void)
{
    MSG Msg;
    UINT i;

    /* There is nothing to decide yet, and keeping it is right even so */
    ok(pHandleDelegatedInput(NULL, HANDLE_KEEP), "error %lu\n", GetLastError());
    for (i = HANDLE_PASS; i <= HANDLE_DROP; i++)
    {
        SetLastError(0xbeef);
        ok(!pHandleDelegatedInput(NULL, i) && GetLastError() == ERROR_INVALID_PARAMETER, "action %u: error %lu\n", i, GetLastError());
    }
    Arrive(1);

    /* The message is there, but nobody has taken it */
    do
        WaitForInput();
    while (!PeekMessageW(&Msg, NULL, WM_POINTERLEAVE, WM_POINTERLEAVE, PM_NOREMOVE));
    for (i = 0; i < 3; i++)
    {
        ok(PeekMessageW(&Msg, NULL, WM_POINTERDOWN, WM_POINTERDOWN, PM_NOREMOVE), "%u: there is no message\n", i);
        ok(Msg.message == WM_POINTERDOWN && Msg.hwnd == Window, "%u: got 0x%x for %p\n", i, Msg.message, Msg.hwnd);
        ok(EventCount == 0, "%u: the callback was called\n", i);
    }

    /* Filters that leave it out */
    ok(!PeekMessageW(&Msg, NULL, WM_USER, WM_USER, PM_REMOVE), "got 0x%x\n", Msg.message);
    ok(!PeekMessageW(&Msg, NULL, WM_POINTERUPDATE, WM_POINTERUPDATE, PM_REMOVE), "got 0x%x\n", Msg.message);
    ok(!PeekMessageW(&Msg, (HWND)-1, WM_POINTERDOWN, WM_POINTERDOWN, PM_REMOVE), "got 0x%x\n", Msg.message);
    ok(!PeekMessageW(&Msg, NULL, WM_POINTERDOWN, WM_POINTERDOWN, PM_REMOVE | PM_QS_PAINT), "got 0x%x\n", Msg.message);
    ok(!PeekMessageW(&Msg, NULL, WM_POINTERDOWN, WM_POINTERDOWN, PM_REMOVE | PM_QS_SENDMESSAGE), "got 0x%x\n", Msg.message);
    ok(EventCount == 0, "the callback was called\n");

    /* A filter that names it */
    ok(!PeekMessageW(&Msg, NULL, WM_POINTERDOWN, WM_POINTERDOWN, PM_REMOVE), "got 0x%x\n", Msg.message);
    ok(EventCount == 1 && Events[0].Message == WM_POINTERDOWN, "got %u calls, 0x%x\n", EventCount, Events[0].Message);
    ok(!PeekMessageW(&Msg, NULL, WM_POINTERDOWN, WM_POINTERDOWN, PM_NOREMOVE), "got 0x%x\n", Msg.message);
    RunCallbackTask();
}

/* Sees all messages of a tap arrive and takes none */
static void RunLookTask(void)
{
    MSG Msg;

    while (!PeekMessageW(&Msg, NULL, WM_POINTERLEAVE, WM_POINTERLEAVE, PM_NOREMOVE))
        WaitForInput();
    Arrive(4);
}

/* Drops all that is left, with or without a callback, up to the end of the contact touched elsewhere */
static void RunClearTask(void)
{
    MSG Msg;

    Cleared = FALSE;
    while (!Cleared)
    {
        WaitForInput();
        while (!Cleared && PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            if (!IsPointerMessage(Msg.message))
            {
                DispatchMessageW(&Msg);
                continue;
            }
            ok(pHandleDelegatedInput(&Msg, HANDLE_DROP), "error %lu\n", GetLastError());
            if (Msg.message == WM_POINTERLEAVE && GET_X_LPARAM(Msg.lParam) == CLEAR_X)
                Cleared = TRUE;
        }
    }
    Arrive(4);
}

static DWORD WINAPI TargetThread(PVOID Parameter)
{
    MSG Msg;

    PeekMessageW(&Msg, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(DoneEvent);
    for (;;)
    {
        WaitForSingleObject(TaskEvent, INFINITE);
        switch (Task)
        {
            case TaskCallback: RunCallbackTask(); break;
            case TaskQueue: RunQueueTask(); break;
            case TaskPeek: RunPeekTask(); break;
            case TaskLook: RunLookTask(); break;
            case TaskClear: RunClearTask(); break;
            default: return 0;
        }
        SetEvent(DoneEvent);
    }
}

static HANDLE StartTarget(void)
{
    HANDLE Thread = CreateThread(NULL, 0, TargetThread, NULL, CREATE_SUSPENDED, &TargetId);

    ResumeThread(Thread);
    WaitForSingleObject(DoneEvent, INFINITE);
    return Thread;
}

static void EndTarget(HANDLE Thread)
{
    Task = TaskEnd;
    SetEvent(TaskEvent);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

static void StartTask(TASK New, UINT Count)
{
    Task = New;
    EventCount = 0;
    Expected = Count;
    Arrived = 0;
    ResetEvent(ArrivedEvent);
    SetEvent(TaskEvent);
}

static void Drain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

/* Without looking at the queue of the window: what it has had cannot be dropped any more */
static void WaitFor(HANDLE Event)
{
    WaitForSingleObject(Event, INFINITE);
}

static void FinishTask(void)
{
    WaitFor(DoneEvent);
}

static void WaitForSeen(UINT Count)
{
    while (SeenCount < Count)
    {
        WaitForInput();
        Drain();
    }
}

static HWND CreateTestWindow(HWND Parent, INT Width)
{
    Drawn = FALSE;
    return CreateWindowExW(Parent ? 0 : WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"DelegateInputTest", NULL,
                           (Parent ? WS_CHILD : WS_POPUP) | WS_VISIBLE, Parent ? 0 : 50, Parent ? 0 : 40, Width, Width,
                           Parent, NULL, NULL, NULL);
}

static void NewWindow(void)
{
    if (Window)
        DestroyWindow(Window);
    Window = CreateTestWindow(NULL, 300);
    Drawn = FALSE;
    ok(Window != NULL, "error %lu\n", GetLastError());
    Drain();
    SeenCount = 0;
}

static BOOL Touch(POINTER_FLAGS Flags)
{
    POINTER_TOUCH_INFO Contact;

    ZeroMemory(&Contact, sizeof(Contact));
    Contact.pointerInfo.pointerType = PT_TOUCH;
    Contact.pointerInfo.ptPixelLocation.x = TouchX;
    Contact.pointerInfo.ptPixelLocation.y = 140;
    Contact.pointerInfo.pointerFlags = Flags;
    return InjectTouchInput(1, &Contact);
}

/* A contact only finds the windows that have been drawn. The first frame can be one that was begun before the window. */
static void TouchDown(void)
{
    if (!Drawn && pDwmFlush)
    {
        pDwmFlush();
        pDwmFlush();
    }
    Drawn = TRUE;
    ok(Touch(POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT), "error %lu\n", GetLastError());
}

static void TouchUp(void)
{
    ok(Touch(POINTER_FLAG_UP), "error %lu\n", GetLastError());
}

static void WaitForArrived(LONG Count)
{
    while (InterlockedExchangeAdd(&Arrived, 0) < Count)
        WaitFor(ArrivedEvent);
}

/* For the other thread. A frame is only passed on when the next one comes, so there is no waiting between the two. */
static void Tap(void)
{
    LONG Before = InterlockedExchangeAdd(&Arrived, 0);

    TouchDown();
    TouchUp();
    WaitForArrived(Before + 4);
}

/* For the window itself */
static void TapWindow(void)
{
    UINT Before = SeenCount;

    TouchDown();
    TouchUp();
    WaitForSeen(Before + 4);
}

static void Delegate(DELEGATE_PROC Proc, UINT Flags)
{
    ok(pDelegateInput(TargetId, Proc, CONTEXT_VALUE, Window, Flags, 0), "error %lu\n", GetLastError());
}

static void SetEvents(INT Result, UINT Action)
{
    UINT i;

    ZeroMemory(Events, sizeof(Events));
    for (i = 0; i < _countof(Events); i++)
    {
        Events[i].Result = Result;
        Events[i].ActionCount = Action ? 1 : 0;
        Events[i].Actions[0] = (BYTE)Action;
    }
}

/* The queue of the window, as it should be */
static RECORD Queued[MAX_EVENTS];
static UINT QueuedCount;

static BOOL IsBeginning(UINT Message)
{
    return Message == WM_POINTERENTER || Message == WM_POINTERDOWN;
}

/* It is in the order in which the input came, and two messages of the same moment in the order in which they are passed */
static void Pass(const RECORD *Message)
{
    UINT i;

    for (i = QueuedCount++; i > 0 && IsPointerMessage(Message->Message); i--)
    {
        const RECORD *Before = &Queued[i - 1];

        if (Before->Contact < Message->Contact ||
            (Before->Contact == Message->Contact && (IsBeginning(Before->Message) || !IsBeginning(Message->Message))))
        {
            break;
        }
        Queued[i] = *Before;
    }
    Queued[i] = *Message;
}

/* A contact that has lost its end is taken from the window again, as far as it has not looked */
static void Drop(const RECORD *Message)
{
    UINT i, Left = 0;

    if (Message->Message != WM_POINTERUP)
        return;
    for (i = 0; i < QueuedCount; i++)
    {
        if (Queued[i].Contact != Message->Contact || Queued[i].Message == WM_POINTERLEAVE)
            Queued[Left++] = Queued[i];
    }
    QueuedCount = Left;
}

/* Compares what the window has had with what was said about each message. It has not looked at its queue until now. */
static void CheckSeen(const char *Name, BOOL Queue)
{
    RECORD Held[MAX_EVENTS + 1], Wanted[MAX_EVENTS];
    UINT HeldCount = 0, WantedCount = 0, Clicks = 0, Contact = 1, Clicked = 0, i, j, k;

    QueuedCount = 0;
    WantedClicks = 0;
    for (i = 0; i < EventCount; i++)
    {
        RECORD Current = { Events[i].Message, Events[i].PointerId };
        BOOL Decided = FALSE;

        if (i && Events[i].PointerId != Events[i - 1].PointerId)
            Contact++;
        Current.Contact = Contact;

        for (j = 0; j < Events[i].ActionCount && !Decided; j++)
        {
            if (Events[i].Actions[j] == HANDLE_KEEP)
                continue;
            if (Queue)
            {
                Held[HeldCount++] = Current;
                Decided = TRUE;
            }
            for (k = 0; k < HeldCount; k++)
            {
                if (Events[i].Actions[j] == HANDLE_PASS)
                    Pass(&Held[k]);
                else
                    Drop(&Held[k]);
            }
            HeldCount = 0;
        }
        if (Queue)
            continue;
        if (Events[i].Result == HANDLE_PASS)
            Pass(&Current);
        else if (Events[i].Result == HANDLE_DROP)
            Drop(&Current);
        else
            Held[HeldCount++] = Current;
    }

    /* The end of a contact of which the window has not had the beginning is a click of the mouse instead */
    for (i = 0; i < QueuedCount; i++)
    {
        for (j = 0; j < i && !(Queued[j].Contact == Queued[i].Contact && IsBeginning(Queued[j].Message)); j++)
            ;
        if (j < i || IsBeginning(Queued[i].Message) || !IsPointerMessage(Queued[i].Message))
        {
            Wanted[WantedCount++] = Queued[i];
        }
        else if (Clicked != Queued[i].Contact)
        {
            Clicked = Queued[i].Contact;
            WantedClicks += 2;
        }
    }

    /* What was passed is in the queue already. A click goes through the input of the system and comes later. */
    Drain();
    if (EventCount && IsPointerMessage(Events[0].Message))
    {
        for (i = j = 0; i < SeenCount; i++)
        {
            if (IsButtonMessage(Seen[i].Message))
                Clicks++;
            else
                Seen[j++] = Seen[i];
        }
        SeenCount = j;
    }
    EarlyClicks = Clicks;
    ok(SeenCount == WantedCount, "%s: the window had %u messages, expected %u, the last one is 0x%x\n", Name, SeenCount,
       WantedCount, SeenCount ? Seen[SeenCount - 1].Message : 0);
    for (i = 0; i < min(SeenCount, WantedCount); i++)
    {
        ok(Seen[i].Message == Wanted[i].Message && Seen[i].PointerId == Wanted[i].PointerId,
           "%s: message %u is 0x%x of pointer %u, expected 0x%x of pointer %u\n", Name, i, Seen[i].Message, Seen[i].PointerId,
           Wanted[i].Message, Wanted[i].PointerId);
    }
    SeenCount = 0;
}

static void CheckTap(const char *Name, UINT First)
{
    static const UINT Messages[] = { WM_POINTERENTER, WM_POINTERDOWN, WM_POINTERUP, WM_POINTERLEAVE };
    UINT i;

    for (i = 0; i < _countof(Messages); i++)
        ok(Events[First + i].Message == Messages[i], "%s: message %u is 0x%x\n", Name, First + i, Events[First + i].Message);
}

static void Test_Arguments(void)
{
    static const UINT BadFlags[] = { 0, 1, 8, 0x10, 0x400, 0x1001, 0x2000, 0x1800, 0xFFFFFFFF };
    static const UINT GoodFlags[] = { 2, 4, 6, 0x1000, 0x1002, 0x1004, 0x1006 };
    HWND Child;
    MSG Msg = { 0 };
    UINT i;

    /* This thread is nobody's target */
    for (i = 0; i <= HANDLE_KEEP + 2; i++)
    {
        DWORD Error = i >= HANDLE_PASS && i <= HANDLE_KEEP ? ERROR_ACCESS_DENIED : ERROR_INVALID_PARAMETER;

        SetLastError(0xbeef);
        ok(!pHandleDelegatedInput(&Msg, i) && GetLastError() == Error, "action %u: error %lu\n", i, GetLastError());
        SetLastError(0xbeef);
        ok(!pHandleDelegatedInput(NULL, i) && GetLastError() == Error, "no message, action %u: error %lu\n", i, GetLastError());
    }

    for (i = 0; i < _countof(BadFlags); i++)
    {
        NewWindow();
        SetLastError(0xbeef);
        ok(!pDelegateInput(TargetId, DelegateProc, NULL, Window, BadFlags[i], 0), "flags 0x%x were accepted\n", BadFlags[i]);
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "flags 0x%x: error %lu\n", BadFlags[i], GetLastError());
    }
    for (i = 0; i < _countof(GoodFlags) * 2; i++)
    {
        UINT Flags = GoodFlags[i / 2];
        PVOID Context = (i & 1) ? CONTEXT_VALUE : NULL;

        NewWindow();
        ok(pDelegateInput(TargetId, DelegateProc, Context, Window, Flags, i & 1), "flags 0x%x: error %lu\n", Flags, GetLastError());

        /* Only the very same once more, and without a context, is told apart */
        SetLastError(0xbeef);
        ok(!pDelegateInput(TargetId, DelegateProc, Context, Window, Flags, 0), "flags 0x%x: accepted twice\n", Flags);
        ok(GetLastError() == (Context ? ERROR_ACCESS_DENIED : ERROR_ALREADY_REGISTERED), "flags 0x%x: error %lu\n", Flags, GetLastError());
        SetLastError(0xbeef);
        ok(!pDelegateInput(TargetId, NULL, Context, Window, Flags, 0), "flags 0x%x: accepted twice\n", Flags);
        ok(GetLastError() == ERROR_ACCESS_DENIED, "flags 0x%x: error %lu\n", Flags, GetLastError());
        SetLastError(0xbeef);
        ok(!pDelegateInput(TargetId, DelegateProc, (PVOID)1, Window, Flags, 0), "flags 0x%x: accepted twice\n", Flags);
        ok(GetLastError() == ERROR_ACCESS_DENIED, "flags 0x%x: error %lu\n", Flags, GetLastError());
        SetLastError(0xbeef);
        ok(!pDelegateInput(TargetId, DelegateProc, Context, Window, Flags ^ 4 ? Flags ^ 4 : 2, 0), "flags 0x%x: accepted twice\n", Flags);
        ok(GetLastError() == ERROR_ACCESS_DENIED, "flags 0x%x: error %lu\n", Flags, GetLastError());
    }

    NewWindow();
    SetLastError(0xbeef);
    ok(!pDelegateInput(0, DelegateProc, NULL, Window, DELEGATE_POINTER, 0), "no thread was accepted\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(!pDelegateInput(GetCurrentThreadId(), DelegateProc, NULL, Window, DELEGATE_POINTER, 0), "this thread was accepted\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(!pDelegateInput(TargetId, DelegateProc, NULL, GetDesktopWindow(), DELEGATE_POINTER, 0), "the desktop was accepted\n");
    ok(GetLastError() == ERROR_ACCESS_DENIED, "error %lu\n", GetLastError());

    /* Each window is on its own */
    Child = CreateTestWindow(Window, 20);
    ok(pDelegateInput(TargetId, DelegateProc, NULL, Child, DELEGATE_POINTER, 0), "error %lu\n", GetLastError());
    ok(pDelegateInput(TargetId, DelegateProc, NULL, Window, DELEGATE_POINTER, 0), "error %lu\n", GetLastError());
}

static void Test_Callback(void)
{
    static const INT Results[] = { -1, 0, 1, 2, 3, 4, 0x10001, 0x7FFFFFFF };
    CHAR Name[64];
    UINT Action, i;

    for (Action = 0; Action <= HANDLE_KEEP; Action++)
    {
        for (i = 0; i < _countof(Results); i++)
        {
            sprintf(Name, "action %u, result %d", Action, Results[i]);
            NewWindow();
            SetEvents(Results[i], Action);
            Delegate(DelegateProc, DELEGATE_POINTER);
            Checks = i < 3;
            StartTask(TaskCallback, 4);
            Tap();
            FinishTask();
            Checks = FALSE;
            CheckTap(Name, 0);
            CheckSeen(Name, FALSE);
        }
    }
}

static void Test_Queue(void)
{
    CHAR Name[64];
    UINT Action, i;

    for (Action = HANDLE_PASS; Action <= HANDLE_DROP; Action++)
    {
        sprintf(Name, "queue, action %u", Action);
        NewWindow();
        SetEvents(0, Action);
        Delegate(NULL, DELEGATE_POINTER);
        Checks = TRUE;
        StartTask(TaskQueue, 4);
        Tap();
        FinishTask();
        Checks = FALSE;
        CheckTap(Name, 0);
        CheckSeen(Name, TRUE);
    }

    /* The first one comes back until it is decided, whether or not it was kept on purpose */
    NewWindow();
    SetEvents(0, HANDLE_PASS);
    for (i = 0; i < 6; i++)
    {
        Events[i].ActionCount = i & 1;
        Events[i].Actions[0] = HANDLE_KEEP;
    }
    Delegate(NULL, DELEGATE_POINTER);
    StartTask(TaskQueue, 10);
    Tap();
    FinishTask();
    for (i = 0; i < 6; i++)
        ok(Events[i].Message == WM_POINTERENTER, "time %u: got 0x%x\n", i, Events[i].Message);
    CheckTap("again", 6);
    CheckSeen("again", TRUE);
}

/* One window for each way of delegating, so that the screen is drawn again only once */
static void Test_Torture(void)
{
    CHAR Name[64];
    UINT Round, Way, i, j, Count, Open;

    Seed = 2026;
    for (Way = 0; Way < 2; Way++)
    {
        BOOL Queue = Way == 1;

        NewWindow();
        Delegate(Queue ? NULL : DelegateProc, DELEGATE_POINTER);
        for (Round = 0; Round < (Queue ? 50 : 100); Round++)
        {
            sprintf(Name, "%s round %u", Queue ? "queue" : "callback", Round);
            ZeroMemory(Events, sizeof(Events));
            Count = 4 * (1 + Random(4));
            Open = 0;
            for (i = 0; i < (Queue ? MAX_EVENTS : Count); i++)
            {
                Events[i].Result = (INT)Random(5) - 1;
                Events[i].ActionCount = (BYTE)Random(MAX_ACTIONS + 1);
                for (j = 0; j < Events[i].ActionCount; j++)
                    Events[i].Actions[j] = (BYTE)(HANDLE_PASS + Random(3));
                if (!Queue)
                    continue;
                for (j = 0; j < Events[i].ActionCount && Events[i].Actions[j] == HANDLE_KEEP; j++)
                    ;
                if (j < Events[i].ActionCount && ++Open == Count)
                    break;
            }
            if (Queue && Open < Count)
                continue;
            StartTask(Queue ? TaskQueue : TaskCallback, Queue ? i + 1 : Count);
            for (j = 0; j < Count; j += 4)
                Tap();
            FinishTask();
            CheckSeen(Name, Queue);

            StartTask(TaskClear, 0);
            TouchX = CLEAR_X;
            Tap();
            TouchX = 150;
            FinishTask();

            /* The input that came before the contact touched elsewhere is all there now */
            Drain();
            for (i = j = 0; i < SeenCount; i++)
                j += IsButtonMessage(Seen[i].Message);
            ok(SeenCount == j, "%s: %u messages were not dropped\n", Name, SeenCount - j);
            /* FIXME: two contacts that each become a click are sometimes one click on Windows; when is not known */
            j += EarlyClicks;
            ok(j <= WantedClicks && !j == !WantedClicks, "%s: the window had %u button messages, expected %u\n", Name, j,
               WantedClicks);
            SeenCount = 0;
        }
    }
}

static void Test_Peek(void)
{
    NewWindow();
    SetEvents(HANDLE_PASS, 0);
    Delegate(DelegateProc, DELEGATE_POINTER);
    StartTask(TaskPeek, 4);
    WaitForArrived(1);
    Tap();
    FinishTask();
    CheckSeen("peek", FALSE);
}

static void Test_Children(void)
{
    HWND Parent, Child;
    UINT i;

    /* The window that is touched counts, not its parent */
    NewWindow();
    CreateTestWindow(Window, 200);
    Delegate(DelegateProc, DELEGATE_POINTER);
    TapWindow();
    ok(SeenCount == 4, "got %u messages\n", SeenCount);

    NewWindow();
    Parent = Window;
    Child = CreateTestWindow(Parent, 20);
    Window = Child;
    Delegate(DelegateProc, DELEGATE_POINTER);
    TapWindow();
    ok(SeenCount == 4, "got %u messages\n", SeenCount);
    Window = Parent;

    for (i = HANDLE_PASS; i <= HANDLE_DROP; i++)
    {
        NewWindow();
        Parent = Window;
        Window = CreateTestWindow(Parent, 200);
        SetEvents(i, 0);
        Delegate(DelegateProc, DELEGATE_POINTER);
        Checks = TRUE;
        StartTask(TaskCallback, 4);
        Tap();
        FinishTask();
        Checks = FALSE;
        CheckTap("child", 0);
        CheckSeen("child", FALSE);
        Window = Parent;
    }
}

static void Test_Destroyed(void)
{
    UINT i;

    for (i = 0; i < 4; i++)
    {
        NewWindow();
        SetEvents(i, 0);
        Delegate(DelegateProc, DELEGATE_POINTER);
        BlockInside = TRUE;
        StartTask(TaskCallback, 1);
        TouchDown();
        TouchUp();
        WaitFor(InsideEvent);
        ok(DestroyWindow(Window), "error %lu\n", GetLastError());
        Window = NULL;
        Drawn = FALSE;
        SetEvent(GoOnEvent);
        FinishTask();
        BlockInside = FALSE;
        Drain();
        ok(SeenCount == 0, "result %u: got %u messages\n", i, SeenCount);

        /* The next window of the thread is not concerned */
        NewWindow();
        TapWindow();
        ok(SeenCount == 4, "result %u: got %u messages\n", i, SeenCount);
    }
}

static HANDLE Test_ThreadEnds(HANDLE Thread)
{
    UINT i;

    /* What it has not decided is lost, and what comes next goes to the window again */
    for (i = 0; i < 3; i++)
    {
        NewWindow();
        SetEvents(0, 0);
        Delegate(i == 2 ? NULL : DelegateProc, DELEGATE_POINTER);
        StartTask(i == 0 ? TaskCallback : TaskLook, 4);
        Tap();
        FinishTask();
        if (i == 2)
        {
            /* Without a decision it has the first one again and again */
            StartTask(TaskQueue, 4);
            FinishTask();
        }
        EndTarget(Thread);
        Drain();
        ok(SeenCount == 0, "%u: got %u messages\n", i, SeenCount);
        TapWindow();
        ok(SeenCount == 4, "%u: got %u messages\n", i, SeenCount);
        Thread = StartTarget();

        /* The window can have another target */
        SeenCount = 0;
        SetEvents(HANDLE_PASS, 0);
        Delegate(DelegateProc, DELEGATE_POINTER);
        StartTask(TaskCallback, 4);
        Tap();
        FinishTask();
        CheckSeen("another target", FALSE);
    }
    return Thread;
}

static void Test_Buttons(void)
{
    INPUT Input[2];
    UINT i;

    ZeroMemory(Input, sizeof(Input));
    Input[0].type = Input[1].type = INPUT_MOUSE;
    Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    for (i = 0; i < 4; i++)
    {
        NewWindow();
        ok(SetCursorPos(150, 140), "error %lu\n", GetLastError());
        Drain();
        SetEvents(i, 0);
        Delegate(DelegateProc, DELEGATE_BUTTONS);
        Checks = TRUE;
        StartTask(TaskCallback, 2);
        ok(SendInput(2, Input, sizeof(Input[0])) == 2, "error %lu\n", GetLastError());
        FinishTask();
        Checks = FALSE;
        ok(Events[0].Message == WM_LBUTTONDOWN, "got 0x%x\n", Events[0].Message);
        ok(Events[1].Message == WM_LBUTTONUP, "got 0x%x\n", Events[1].Message);
        CheckSeen("buttons", FALSE);
    }
}

START_TEST(DelegateInput)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    WNDCLASSW Class = { 0 };
    HANDLE Thread;

    pDelegateInput = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2503));
    pHandleDelegatedInput = (void *)GetProcAddress(Module, MAKEINTRESOURCEA(2505));
    pDwmFlush = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    ok(pDelegateInput && pHandleDelegatedInput, "an export by number is missing: %p %p\n", pDelegateInput, pHandleDelegatedInput);
    if (!pDelegateInput || !pHandleDelegatedInput)
        return;
    if (!InitializeTouchInjection(1, TOUCH_FEEDBACK_NONE))
    {
        skip("There is no touch injection, error %lu\n", GetLastError());
        return;
    }

    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = L"DelegateInputTest";
    ok(RegisterClassW(&Class) != 0, "error %lu\n", GetLastError());
    TaskEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    DoneEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    InsideEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    GoOnEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ArrivedEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = StartTarget();

    Test_Arguments();
    Test_Callback();
    Test_Queue();
    Test_Peek();
    Test_Children();
    Test_Destroyed();
    Thread = Test_ThreadEnds(Thread);
    Test_Buttons();
    Test_Torture();

    if (Window)
        DestroyWindow(Window);
    EndTarget(Thread);
}
