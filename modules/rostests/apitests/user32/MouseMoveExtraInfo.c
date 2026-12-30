/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the extra information of mouse moves that replace each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <windowsx.h>

#define FIRST_EXTRA 0x4c4e0001
#define SECOND_EXTRA 0x4c4e0002
#define THIRD_EXTRA 0x4c4e0003
#define MAX_RECEIVED 100
#define INPUT_TIMEOUT 5000
#define SYSTEM_MOVE_TIMEOUT 500
#define SETUP_INTERVAL 50

typedef enum _COMMAND
{
    CommandEnd,
    CommandMove,
    CommandMoveAndLook,
    CommandSettle,
    CommandReceive
} COMMAND;

typedef struct _QUEUE
{
    ULONG Index;
    PCSTR Name;
    HWND Window;
    BOOL Usable;
    HANDLE Ready;
    HANDLE Request;
    HANDLE Done;
    COMMAND Command;
    INT Position;
    LPARAM Extra;
    ULONG Injected;
    ULONG System;
    INPUT_MESSAGE_ORIGIN_ID Origin;
    POINT Point;
    LPARAM ReceivedExtra;
} QUEUE;

static VOID
MoveTo(
    _In_ HWND Window,
    _In_ INT Position,
    _In_ LPARAM Extra)
{
    POINT Point = { Position, Position };
    INPUT Input = { INPUT_MOUSE };

    ClientToScreen(Window, &Point);
    Input.mi.dx = (Point.x * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
    Input.mi.dy = (Point.y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input.mi.dwExtraInfo = Extra;
    if (SendInput(1, &Input, sizeof(Input)) != 1)
        ok(FALSE, "SendInput failed, error %lu\n", GetLastError());
}

/* The system can add moves of its own at any time. They have no extra information and are not counted */
static VOID
ReceiveMoves(
    _Inout_ QUEUE *Queue)
{
    INPUT_MESSAGE_SOURCE Source;
    LPARAM Extra;
    ULONG i;
    MSG Msg;

    Queue->Injected = 0;
    Queue->System = 0;
    Queue->Origin = IMO_UNAVAILABLE;
    Queue->Point.x = Queue->Point.y = 0;
    Queue->ReceivedExtra = 0;
    for (i = 0; i < MAX_RECEIVED && PeekMessageW(&Msg, Queue->Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE); i++)
    {
        Extra = GetMessageExtraInfo();
        memset(&Source, 0xCC, sizeof(Source));
        if (!GetCurrentInputMessageSource(&Source))
            ok(FALSE, "GetCurrentInputMessageSource failed, error %lu\n", GetLastError());
        if (Source.originId == IMO_SYSTEM)
        {
            Queue->System++;
            if (Extra)
                ok(FALSE, "%s: a move of the system has %p\n", Queue->Name, (PVOID)Extra);
            continue;
        }
        Queue->Injected++;
        Queue->Origin = Source.originId;
        Queue->Point.x = GET_X_LPARAM(Msg.lParam);
        Queue->Point.y = GET_Y_LPARAM(Msg.lParam);
        Queue->ReceivedExtra = Extra;
    }
    if (i == MAX_RECEIVED)
        ok(FALSE, "%s: queue %lu: the moves do not end\n", Queue->Name, Queue->Index);
}

static BOOL
WaitForMessages(
    _In_ DWORD Timeout)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, WM_MOUSEMOVE - 1, PM_REMOVE))
        DispatchMessageW(&Msg);
    return MsgWaitForMultipleObjects(0, NULL, FALSE, Timeout, QS_ALLINPUT) != WAIT_TIMEOUT;
}

/*
 * After a change of a window or a queue, Windows makes a move of its own some time later.
 * Let it come first, so that it does not get into the next case. It is not an error when there is none.
 */
static VOID
Settle(
    _Inout_ QUEUE *Queue)
{
    ULONGLONG End = GetTickCount64() + SYSTEM_MOVE_TIMEOUT, Now;

    for (Now = GetTickCount64(); Now < End; Now = GetTickCount64())
    {
        ReceiveMoves(Queue);
        if (Queue->System)
            break;
        WaitForMessages((DWORD)(End - Now));
    }
}

/*
 * Move the mouse and look at the move. After a change of a window or a queue, Windows can lose a move that nobody
 * has looked at. Only when nothing comes, send the move again. A move with wrong values fails at once.
 */
static VOID
MoveAndLook(
    _Inout_ QUEUE *Queue)
{
    ULONGLONG End = GetTickCount64() + INPUT_TIMEOUT;
    INPUT_MESSAGE_SOURCE Source;
    LPARAM Extra = 0;
    BOOL Found = FALSE;
    MSG Msg;

    MoveTo(Queue->Window, Queue->Position, Queue->Extra);
    while (!Found && GetTickCount64() < End)
    {
        if (PeekMessageW(&Msg, Queue->Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE))
        {
            Extra = GetMessageExtraInfo();
            memset(&Source, 0xCC, sizeof(Source));
            GetCurrentInputMessageSource(&Source);
            if (Source.originId == IMO_SYSTEM && !Extra)
            {
                PeekMessageW(&Msg, Queue->Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE);
                continue;
            }
            Found = Msg.lParam == MAKELPARAM(Queue->Position, Queue->Position);
        }
        if (!Found && !WaitForMessages(SETUP_INTERVAL))
        {
            MoveTo(Queue->Window, Queue->Position + 1, Queue->Extra);
            MoveTo(Queue->Window, Queue->Position, Queue->Extra);
        }
    }
    ok(Found && Extra == Queue->Extra, "%s: queue %lu: looked at a move with %p\n", Queue->Name, Queue->Index,
       (PVOID)Extra);
}

static VOID
RunCommand(
    _Inout_ QUEUE *Queue)
{
    if (Queue->Command == CommandMoveAndLook)
    {
        MoveAndLook(Queue);
        return;
    }
    if (Queue->Command == CommandSettle)
    {
        Settle(Queue);
        return;
    }
    if (Queue->Command == CommandReceive)
        ReceiveMoves(Queue);
    else
        MoveTo(Queue->Window, Queue->Position, Queue->Extra);
}

static VOID
Run(
    _Inout_ QUEUE *Queue,
    _In_ PCSTR Name,
    _In_ COMMAND Command)
{
    Queue->Name = Name;
    Queue->Command = Command;
    if (!Queue->Index)
    {
        RunCommand(Queue);
        return;
    }
    SetEvent(Queue->Request);
    WaitForSingleObject(Queue->Done, INFINITE);
}

static VOID
Move(
    _Inout_ QUEUE *Queue,
    _In_ PCSTR Name,
    _In_ INT Position,
    _In_ LPARAM Extra,
    _In_ COMMAND Command)
{
    Queue->Position = Position;
    Queue->Extra = Extra;
    Run(Queue, Name, Command);
}

static VOID
CheckNoMove(
    _Inout_ QUEUE *Queue,
    _In_ PCSTR Name)
{
    Run(Queue, Name, CommandReceive);
    ok(Queue->Injected == 0, "%s: queue %lu: %lu injected moves\n", Name, Queue->Index, Queue->Injected);
}

static VOID
CheckMove(
    _Inout_ QUEUE *Queue,
    _In_ PCSTR Name,
    _In_ INT Position,
    _In_ LPARAM Extra)
{
    Run(Queue, Name, CommandReceive);
    ok(Queue->Injected == 1, "%s: queue %lu: %lu injected moves\n", Name, Queue->Index, Queue->Injected);
    ok(Queue->Injected && Queue->Origin == IMO_INJECTED && Queue->Point.x == Position && Queue->Point.y == Position &&
       Queue->ReceivedExtra == Extra,
       "%s: queue %lu: the last move is to %ld,%ld with origin %d and %p\n", Name, Queue->Index,
       Queue->Point.x, Queue->Point.y, Queue->Origin, (PVOID)Queue->ReceivedExtra);
}

static VOID
MoveAndCheck(
    _Inout_ QUEUE *Queue,
    _In_ PCSTR Name,
    _In_ INT Position,
    _In_ LPARAM Extra)
{
    Move(Queue, Name, Position, Extra, CommandMoveAndLook);
    CheckMove(Queue, Name, Position, Extra);
}

static VOID
Resize(
    _In_ const QUEUE *Queue,
    _In_ INT Width)
{
    ok(SetWindowPos(Queue->Window, NULL, 0, 0, Width, 200, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),
       "SetWindowPos failed, error %lu\n", GetLastError());
}

static VOID
TestOneQueue(
    _Inout_ QUEUE *Queue)
{
    MoveAndCheck(Queue, "one move", 30, FIRST_EXTRA);

    Move(Queue, "two moves", 40, FIRST_EXTRA, CommandMove);
    MoveAndCheck(Queue, "two moves", 50, SECOND_EXTRA);

    Move(Queue, "two moves with a look", 60, FIRST_EXTRA, CommandMoveAndLook);
    MoveAndCheck(Queue, "two moves with a look", 70, SECOND_EXTRA);

    Move(Queue, "a new size after a look", 80, FIRST_EXTRA, CommandMoveAndLook);
    Resize(Queue, 210);
    CheckMove(Queue, "a new size after a look", 80, FIRST_EXTRA);
    Settle(Queue);

    Resize(Queue, 200);
    MoveAndCheck(Queue, "a move after a new size", 90, SECOND_EXTRA);
    Settle(Queue);
}

static VOID
TestTwoQueues(
    _Inout_ QUEUE *Queues)
{
    MoveAndCheck(&Queues[1], "a second window", 20, FIRST_EXTRA);
    MoveAndCheck(&Queues[0], "a second window", 20, FIRST_EXTRA);

    Move(&Queues[0], "the other queue", 30, FIRST_EXTRA, CommandMove);
    MoveAndCheck(&Queues[1], "the other queue", 40, SECOND_EXTRA);
    CheckNoMove(&Queues[0], "the other queue");

    Move(&Queues[0], "the other queue after a look", 50, FIRST_EXTRA, CommandMoveAndLook);
    MoveAndCheck(&Queues[1], "the other queue after a look", 60, SECOND_EXTRA);
    CheckMove(&Queues[0], "the other queue after a look", 50, FIRST_EXTRA);

    Move(&Queues[0], "back to the first queue", 70, FIRST_EXTRA, CommandMove);
    Move(&Queues[1], "back to the first queue", 80, SECOND_EXTRA, CommandMove);
    MoveAndCheck(&Queues[0], "back to the first queue", 90, THIRD_EXTRA);
    CheckNoMove(&Queues[1], "back to the first queue");
}

static VOID
Attach(
    _In_ const QUEUE *Queues,
    _In_ ULONG From,
    _In_ BOOL Attach)
{
    ok(AttachThreadInput(GetWindowThreadProcessId(Queues[From].Window, NULL),
                         GetWindowThreadProcessId(Queues[!From].Window, NULL), Attach),
       "AttachThreadInput failed, error %lu\n", GetLastError());
}

static VOID
TestAttach(
    _Inout_ QUEUE *Queues,
    _In_ ULONG From,
    _In_ ULONG Target,
    _In_ BOOL TargetFirst)
{
    static const PCSTR Names[] = { "detach", "attach" };
    CHAR Name[64];
    INT Position;
    BOOL Attached;

    for (Attached = TRUE; Attached >= FALSE; Attached--)
    {
        sprintf(Name, "%s thread %lu, move to %lu, %s first", Names[Attached], From, Target,
                TargetFirst ? "target" : "other");
        Position = 60 + 10 * Attached;
        Move(&Queues[Target], Name, Position, FIRST_EXTRA, CommandMoveAndLook);
        Attach(Queues, From, Attached);
        if (!TargetFirst)
            CheckNoMove(&Queues[!Target], Name);
        CheckMove(&Queues[Target], Name, Position, FIRST_EXTRA);
        if (TargetFirst)
            CheckNoMove(&Queues[!Target], Name);
        Run(&Queues[Target], Name, CommandSettle);
    }
    Queues[0].Name = Queues[1].Name = NULL;
}

static BOOL
CreateTestWindow(
    _Inout_ QUEUE *Queue)
{
    Queue->Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"static", NULL,
                                    WS_POPUP | WS_VISIBLE | SS_NOTIFY, 50 + Queue->Index * 350, 50, 200, 200,
                                    NULL, NULL, NULL, NULL);
    ok(Queue->Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Queue->Window)
        return FALSE;
    Settle(Queue);
    return TRUE;
}

static DWORD WINAPI
OtherThread(
    _In_ PVOID Parameter)
{
    QUEUE *Queue = Parameter;

    Queue->Usable = CreateTestWindow(Queue);
    SetEvent(Queue->Ready);
    while (WaitForSingleObject(Queue->Request, INFINITE) == WAIT_OBJECT_0 && Queue->Command != CommandEnd)
    {
        RunCommand(Queue);
        SetEvent(Queue->Done);
    }
    if (Queue->Window)
        DestroyWindow(Queue->Window);
    return 0;
}

static VOID
TestQueues(
    _Inout_ QUEUE *Queues)
{
    HANDLE Thread;
    ULONG i;

    ok(SetCursorPos(410, 60), "SetCursorPos failed, error %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, OtherThread, &Queues[1], 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (!Thread)
        return;
    WaitForSingleObject(Queues[1].Ready, INFINITE);
    if (Queues[1].Usable)
    {
        TestTwoQueues(Queues);
        for (i = 0; i < 8; i++)
            TestAttach(Queues, i & 1, (i >> 1) & 1, (i >> 2) & 1);
    }
    Queues[1].Command = CommandEnd;
    SetEvent(Queues[1].Request);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(MouseMoveExtraInfo)
{
    QUEUE Queues[2] = { { 0, "a new window" }, { 1, "a new window" } };
    BOOL Saved;
    POINT Old;

    Saved = GetCursorPos(&Old);
    ok(Saved, "GetCursorPos failed, error %lu\n", GetLastError());
    ok(SetCursorPos(60, 60), "SetCursorPos failed, error %lu\n", GetLastError());
    Queues[1].Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Queues[1].Request = CreateEventW(NULL, FALSE, FALSE, NULL);
    Queues[1].Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Queues[1].Ready && Queues[1].Request && Queues[1].Done, "CreateEventW failed, error %lu\n", GetLastError());
    if (CreateTestWindow(&Queues[0]))
    {
        TestOneQueue(&Queues[0]);
        if (Queues[1].Ready && Queues[1].Request && Queues[1].Done)
            TestQueues(Queues);
    }
    if (Queues[0].Window)
        DestroyWindow(Queues[0].Window);
    if (Queues[1].Ready)
        CloseHandle(Queues[1].Ready);
    if (Queues[1].Request)
        CloseHandle(Queues[1].Request);
    if (Queues[1].Done)
        CloseHandle(Queues[1].Done);
    if (Saved)
        SetCursorPos(Old.x, Old.y);
}
