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
#define LAST_EXTRA 0x4c4e1000
#define FIRST_POSITION 15
#define LAST_POSITION 20
#define MESSAGE_TIMEOUT 10000
#define SHORT_TIMEOUT 500
#define MAX_LAST_MOVES 10
#define MAX_ATTEMPTS 10
#define MAX_MOVES 8
#define MAX_RECEIVED 100
#define RESIZE_FLAGS (SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)

typedef enum _STEP_TYPE
{
    StepEnd,
    StepMove,
    StepLook,
    StepResize,
    StepAttach,
    StepDetach
} STEP_TYPE;

typedef struct _STEP
{
    STEP_TYPE Type;
    ULONG Queue;
    INT Position;
    LPARAM Extra;
} STEP;

typedef struct _MOVE
{
    INPUT_MESSAGE_ORIGIN_ID Origin;
    INT X;
    INT Y;
    LPARAM Extra;
} MOVE;

typedef enum _CHECK
{
    CheckNothing,
    CheckNoMove,
    CheckCanceledMove,
    CheckMoves,
    ObserveMoves
} CHECK;

typedef struct _EXPECTED
{
    CHECK Check;
    ULONG Count;
    MOVE Moves[2];
} EXPECTED;

typedef struct _TEST_CASE
{
    PCSTR Name;
    ULONG FirstQueue;
    STEP Steps[4];
    EXPECTED Expected[2];
} TEST_CASE;

typedef enum _COMMAND
{
    CommandEnd,
    CommandLook,
    CommandReceive,
    CommandDiscard,
    CommandReceiveLast,
    CommandReceiveSystem
} COMMAND;

typedef struct _QUEUE
{
    ULONG Index;
    HWND Window;
    INT Width;
    INT LastPosition;
    LPARAM LastExtra;
    HANDLE Ready;
    HANDLE Request;
    HANDLE Done;
    COMMAND Command;
    const TEST_CASE *Case;
    ULONG Received;
    ULONG Count;
    MOVE Moves[MAX_MOVES];
} QUEUE;

#define SYSTEM_MOVE_IN_PLACE { IMO_SYSTEM, 0, 0, 0 }

static const TEST_CASE OneQueueCases[] =
{
    { "one move", 0,
      { { StepMove, 0, 30, FIRST_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 30, 30, FIRST_EXTRA } } } } },
    { "two moves", 0,
      { { StepMove, 0, 40, FIRST_EXTRA }, { StepMove, 0, 50, SECOND_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 50, 50, SECOND_EXTRA } } } } },
    { "a move after a look at the first", 0,
      { { StepMove, 0, 60, FIRST_EXTRA }, { StepLook, 0, 60 }, { StepMove, 0, 70, SECOND_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 70, 70, SECOND_EXTRA } } } } },
    { "a new size after a move", 0,
      { { StepMove, 0, 80, FIRST_EXTRA }, { StepResize } },
      { { ObserveMoves, 2, { { IMO_INJECTED, 80, 80, FIRST_EXTRA }, { IMO_SYSTEM, 80, 80, 0 } } } } },
    { "a new size after a look at the move", 0,
      { { StepMove, 0, 90, FIRST_EXTRA }, { StepLook, 0, 90 }, { StepResize } },
      { { CheckMoves, 2, { { IMO_INJECTED, 90, 90, FIRST_EXTRA }, { IMO_SYSTEM, 90, 90, 0 } } } } },
    { "a move after a new size", 0,
      { { StepResize }, { StepLook }, { StepMove, 0, 100, FIRST_EXTRA } },
      { { CheckMoves, 2, { SYSTEM_MOVE_IN_PLACE, { IMO_INJECTED, 100, 100, FIRST_EXTRA } } } } },
};

static const TEST_CASE TwoQueueCases[] =
{
    { "the other queue", 0,
      { { StepMove, 0, 30, FIRST_EXTRA }, { StepMove, 1, 40, SECOND_EXTRA } },
      { { CheckCanceledMove }, { CheckMoves, 1, { { IMO_INJECTED, 40, 40, SECOND_EXTRA } } } } },
    { "the other queue after a look", 1,
      { { StepMove, 0, 30, FIRST_EXTRA }, { StepLook, 0, 30 }, { StepMove, 1, 40, SECOND_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 30, 30, FIRST_EXTRA } } },
        { CheckMoves, 1, { { IMO_INJECTED, 40, 40, SECOND_EXTRA } } } } },
    { "back to the first queue", 1,
      { { StepMove, 0, 30, FIRST_EXTRA }, { StepMove, 1, 40, SECOND_EXTRA }, { StepMove, 0, 60, THIRD_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 60, 60, THIRD_EXTRA } } }, { CheckCanceledMove } } },
};

static LONG MissingMessages;

static VOID
DispatchOthers(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, WM_MOUSEMOVE - 1, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static BOOL
WaitForMove(
    _In_ HWND Window,
    _In_ UINT Remove,
    _Out_ MSG *Msg)
{
    ULONGLONG End = GetTickCount64() + (MissingMessages ? SHORT_TIMEOUT : MESSAGE_TIMEOUT), Now;

    for (Now = GetTickCount64(); Now < End; Now = GetTickCount64())
    {
        if (PeekMessageW(Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, Remove))
            return TRUE;
        DispatchOthers();
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
    }
    InterlockedIncrement(&MissingMessages);
    return FALSE;
}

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
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed, error %lu\n", GetLastError());
}

static BOOL
ReceiveMove(
    _Inout_ QUEUE *Queue,
    _Out_ MOVE *Move)
{
    INPUT_MESSAGE_SOURCE Source;
    MSG Msg;

    if (Queue->Received >= MAX_RECEIVED)
    {
        ok(FALSE, "queue %lu: the moves do not end\n", Queue->Index);
        return FALSE;
    }
    if (!WaitForMove(Queue->Window, PM_REMOVE, &Msg))
        return FALSE;
    Queue->Received++;
    memset(&Source, 0xCC, sizeof(Source));
    ok(GetCurrentInputMessageSource(&Source), "GetCurrentInputMessageSource failed, error %lu\n", GetLastError());
    Move->Origin = Source.originId;
    Move->X = GET_X_LPARAM(Msg.lParam);
    Move->Y = GET_Y_LPARAM(Msg.lParam);
    Move->Extra = GetMessageExtraInfo();
    if (Queue->Count < MAX_MOVES)
        Queue->Moves[Queue->Count++] = *Move;
    return TRUE;
}

static BOOL
IsMove(
    _In_ const MOVE *Move,
    _In_ INPUT_MESSAGE_ORIGIN_ID Origin,
    _In_ INT Position,
    _In_ LPARAM Extra)
{
    return Move->Origin == Origin && Move->X == Position && Move->Y == Position && Move->Extra == Extra;
}

static VOID
ReceiveLastMove(
    _Inout_ QUEUE *Queue)
{
    ULONG Moves = 0, Count;
    BOOL Received;
    MOVE Move;

    do
    {
        Queue->LastPosition = LAST_POSITION + (Queue->LastPosition == LAST_POSITION);
        Queue->LastExtra++;
        Moves++;
        MoveTo(Queue->Window, Queue->LastPosition, Queue->LastExtra);
        do
        {
            Count = Queue->Count;
            Received = ReceiveMove(Queue, &Move);
            if (Received && (Move.X == Queue->LastPosition || (Moves > 1 && Move.X <= LAST_POSITION + 1)))
                Queue->Count = Count;
        } while (Received && Move.X != Queue->LastPosition);
    } while (Received && Move.Origin == IMO_SYSTEM && Moves < MAX_LAST_MOVES);
    ok(Received && IsMove(&Move, IMO_INJECTED, Queue->LastPosition, Queue->LastExtra),
       "%s: queue %lu: the last move is missing\n", Queue->Case ? Queue->Case->Name : "a new window", Queue->Index);
    if (Moves > 1)
        trace("queue %lu: the system replaced %lu last moves\n", Queue->Index, Moves - 1);
}

static VOID
ReceiveSystemMove(
    _Inout_ QUEUE *Queue)
{
    MOVE Move = { IMO_UNAVAILABLE };

    while (ReceiveMove(Queue, &Move) && Move.Origin != IMO_SYSTEM);
    ok(Move.Origin == IMO_SYSTEM && !Move.Extra, "queue %lu: no move of the system\n", Queue->Index);
    ReceiveLastMove(Queue);
}

static VOID
ReceiveMoves(
    _Inout_ QUEUE *Queue)
{
    const EXPECTED *Expected = &Queue->Case->Expected[Queue->Index];
    MOVE Move;
    MSG Msg;

    if (Expected->Check != CheckMoves && Expected->Check != ObserveMoves)
    {
        ok(Expected->Check != CheckCanceledMove || HIWORD(GetQueueStatus(QS_MOUSEMOVE)) == QS_MOUSEMOVE,
           "%s: queue %lu: QS_MOUSEMOVE is not set\n", Queue->Case->Name, Queue->Index);
        if (PeekMessageW(&Msg, Queue->Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE))
            ReceiveMove(Queue, &Move);
        ok(Expected->Check != CheckCanceledMove || HIWORD(GetQueueStatus(QS_MOUSEMOVE)) == 0,
           "%s: queue %lu: QS_MOUSEMOVE is still set\n",
           Queue->Case->Name, Queue->Index);
        return;
    }
    while (Queue->Count < Expected->Count && ReceiveMove(Queue, &Move));
    ReceiveLastMove(Queue);
}

static VOID
RunCommand(
    _Inout_ QUEUE *Queue)
{
    MSG Msg;
    ULONG i;

    Queue->Received = 0;
    Queue->Count = 0;
    if (Queue->Command == CommandLook)
        ok(WaitForMove(Queue->Window, PM_NOREMOVE, &Msg), "%s: no move to look at\n", Queue->Case->Name);
    else if (Queue->Command == CommandReceive)
        ReceiveMoves(Queue);
    else if (Queue->Command == CommandReceiveLast)
        ReceiveLastMove(Queue);
    else if (Queue->Command == CommandReceiveSystem)
        ReceiveSystemMove(Queue);
    else
    {
        for (i = 0; i < MAX_RECEIVED && PeekMessageW(&Msg, Queue->Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE); i++);
        if (i == MAX_RECEIVED)
            ok(FALSE, "queue %lu: the old moves do not end\n", Queue->Index);
    }
}

static VOID
Run(
    _Inout_ QUEUE *Queue,
    _In_ const TEST_CASE *Case,
    _In_ COMMAND Command)
{
    Queue->Case = Case;
    Queue->Command = Command;
    if (!Queue->Index)
    {
        RunCommand(Queue);
        return;
    }
    SetEvent(Queue->Request);
    WaitForSingleObject(Queue->Done, INFINITE);
}

static BOOL
IsExpected(
    _In_ const QUEUE *Queue,
    _In_ const MOVE *Expected,
    _In_ ULONG Count,
    _In_ INT OldPosition)
{
    ULONG i;

    if (Queue->Count != Count)
        return FALSE;
    for (i = 0; i < Count; i++)
    {
        if (!IsMove(&Queue->Moves[i], Expected[i].Origin, Expected[i].X ? Expected[i].X : OldPosition,
                    Expected[i].Extra))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static VOID
RemoveRepeatedMoves(
    _Inout_ QUEUE *Queue,
    _In_ INT OldPosition)
{
    const MOVE *First = Queue->Case->Expected[Queue->Index].Moves;
    BOOL InPlace = First->Origin == IMO_SYSTEM && !First->X;
    ULONG Repeated = 0, i, j;
    BOOL System = FALSE;
    MOVE *Move;

    for (i = 0, j = 0; i < Queue->Count; i++)
    {
        Move = &Queue->Moves[i];
        if ((j && System && IsMove(Move, IMO_SYSTEM, Queue->Moves[j - 1].X, 0)) ||
            (!j && !InPlace && IsMove(Move, IMO_SYSTEM, OldPosition, 0)))
        {
            Repeated++;
            continue;
        }
        System |= Move->Origin == IMO_SYSTEM;
        Queue->Moves[j++] = *Move;
    }
    Queue->Count = j;
    if (Repeated)
        trace("%s: the system repeated %lu moves\n", Queue->Case->Name, Repeated);
}

/* Windows can make a move of its own at any time, and it can replace an injected move that nobody has looked at */
static BOOL
IsDisturbed(
    _In_ const QUEUE *Queue)
{
    const EXPECTED *Expected = &Queue->Case->Expected[Queue->Index];

    return Expected->Check == CheckMoves && Expected->Count == 1 && Queue->Count == 1 &&
           IsMove(&Queue->Moves[0], IMO_SYSTEM, Expected->Moves[0].X, 0);
}

static VOID
TraceMoves(
    _In_ const QUEUE *Queue)
{
    ULONG i;

    for (i = 0; i < Queue->Count; i++)
    {
        trace("%s: queue %lu: move %lu of %lu: to %d,%d with origin %d and %p\n", Queue->Case->Name, Queue->Index, i,
              Queue->Count, Queue->Moves[i].X, Queue->Moves[i].Y, Queue->Moves[i].Origin,
              (PVOID)Queue->Moves[i].Extra);
    }
}

/* The builds of Windows 11 do not agree on these moves, so the result is printed and not checked */
static VOID
ObserveReceivedMoves(
    _In_ const QUEUE *Queue,
    _In_ INT OldPosition)
{
    const EXPECTED *Expected = &Queue->Case->Expected[Queue->Index];
    PCSTR Result = "something else";

    if (IsExpected(Queue, Expected->Moves, Expected->Count, OldPosition))
        Result = "both moves";
    else if (IsExpected(Queue, &Expected->Moves[1], 1, OldPosition))
        Result = "only the move of the system";
    else if (Queue->Count == 2 && Queue->Moves[0].Origin == IMO_UNAVAILABLE)
        Result = "a first move without its values";
    trace("observed: %s: queue %lu: %s\n", Queue->Case->Name, Queue->Index, Result);
}

static VOID
CheckReceivedMoves(
    _In_ const QUEUE *Queue,
    _In_ INT OldPosition)
{
    const EXPECTED *Expected = &Queue->Case->Expected[Queue->Index];
    BOOL Same = IsExpected(Queue, Expected->Moves, Expected->Count, OldPosition);

    ok(Same, "%s: queue %lu: not the expected moves\n", Queue->Case->Name, Queue->Index);
    if (!Same)
        TraceMoves(Queue);
}

static VOID
Resize(
    _Inout_ QUEUE *Queue)
{
    Queue->Width = Queue->Width == 200 ? 210 : 200;
    ok(SetWindowPos(Queue->Window, NULL, 0, 0, Queue->Width, 200, RESIZE_FLAGS), "SetWindowPos failed, error %lu\n",
       GetLastError());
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

static BOOL
TryCase(
    _Inout_ QUEUE *Queues,
    _In_ const TEST_CASE *Case,
    _In_ BOOL LastAttempt)
{
    INT OldPositions[2] = { Queues[0].LastPosition, Queues[1].LastPosition };
    BOOL Disturbed = FALSE;
    const STEP *Step;
    QUEUE *Queue;
    ULONG i;

    for (Step = Case->Steps; Step->Type != StepEnd; Step++)
    {
        Queue = &Queues[Step->Queue];
        if (Step->Type == StepMove)
            MoveTo(Queue->Window, Step->Position, Step->Extra);
        else if (Step->Type == StepResize)
            Resize(Queue);
        else if (Step->Type == StepLook)
            Run(Queue, Case, CommandLook);
        else
            Attach(Queues, Step->Queue, Step->Type == StepAttach);
    }
    for (i = 0; i < 2; i++)
    {
        Queue = &Queues[Case->FirstQueue ^ i];
        if (Case->Expected[Queue->Index].Check == CheckNothing)
            continue;
        Run(Queue, Case, CommandReceive);
        RemoveRepeatedMoves(Queue, OldPositions[Queue->Index]);
        if (Case->Expected[Queue->Index].Check == ObserveMoves)
            ObserveReceivedMoves(Queue, OldPositions[Queue->Index]);
        else if (!LastAttempt && IsDisturbed(Queue))
            Disturbed = TRUE;
        else
            CheckReceivedMoves(Queue, OldPositions[Queue->Index]);
    }
    return !Disturbed;
}

static VOID
TestCase(
    _Inout_ QUEUE *Queues,
    _In_ const TEST_CASE *Case)
{
    ULONG Attempt;

    for (Attempt = 1; !TryCase(Queues, Case, Attempt == MAX_ATTEMPTS); Attempt++)
        trace("%s: a move of the system replaced the injected one, attempt %lu\n", Case->Name, Attempt);
}

static VOID
TestAttachedQueues(
    _Inout_ QUEUE *Queues,
    _In_ BOOL Attached,
    _In_ ULONG From,
    _In_ ULONG Target,
    _In_ BOOL Look)
{
    TEST_CASE Case = { NULL };
    EXPECTED *Expected = &Case.Expected[Target];
    INT Position = 60 + 10 * Look;
    CHAR Name[100];
    ULONG i = 0;

    sprintf(Name, "thread %lu %s, move to %lu%s", From, Attached ? "attaches" : "detaches", Target,
            Look ? " with a look" : "");
    Case.Name = Name;
    MoveTo(Queues[Target].Window, FIRST_POSITION, 0);
    Run(&Queues[Target], &Case, CommandLook);
    Run(&Queues[!Target], &Case, CommandDiscard);
    if (!Attached)
        Attach(Queues, From, TRUE);
    Run(&Queues[Target], &Case, Attached ? CommandReceiveLast : CommandReceiveSystem);
    Case.Steps[i++] = (STEP){ StepMove, Target, Position, FIRST_EXTRA };
    if (Look)
        Case.Steps[i++] = (STEP){ StepLook, Target };
    Case.Steps[i] = (STEP){ Attached ? StepAttach : StepDetach, From };
    Case.Expected[!Target].Check = CheckNoMove;
    Expected->Check = Look ? CheckMoves : ObserveMoves;
    Expected->Count = 2;
    Expected->Moves[0] = (MOVE){ IMO_INJECTED, Position, Position, FIRST_EXTRA };
    Expected->Moves[1] = (MOVE){ IMO_SYSTEM, Position, Position, 0 };
    for (Case.FirstQueue = 0; Case.FirstQueue < 2; Case.FirstQueue++)
    {
        TestCase(Queues, &Case);
        Attach(Queues, From, !Attached);
        Run(&Queues[Target], &Case, CommandReceiveSystem);
    }
    if (!Attached)
    {
        Attach(Queues, From, FALSE);
        Run(&Queues[Target], &Case, CommandReceiveSystem);
    }
    Queues[0].Case = NULL;
    Queues[1].Case = NULL;
}

static BOOL
CreateTestWindow(
    _Inout_ QUEUE *Queue)
{
    INT Left = 50 + Queue->Index * 350;
    MOVE Move;

    Queue->LastExtra = LAST_EXTRA + Queue->Index * 0x1000;
    Queue->Width = 200;
    Queue->Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"static", NULL,
                                    WS_POPUP | WS_VISIBLE | SS_NOTIFY, Left, 50, 200, 200, NULL, NULL, NULL, NULL);
    ok(Queue->Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Queue->Window)
        return FALSE;
    ok(ReceiveMove(Queue, &Move) && IsMove(&Move, IMO_SYSTEM, 10, 0), "a new window: no move of the system\n");
    ReceiveLastMove(Queue);
    return TRUE;
}

static DWORD WINAPI
OtherThread(
    _In_ PVOID Parameter)
{
    QUEUE *Queue = Parameter;

    CreateTestWindow(Queue);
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
TestTwoQueues(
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
    for (i = 0; Queues[1].Window && i < RTL_NUMBER_OF(TwoQueueCases); i++)
        TestCase(Queues, &TwoQueueCases[i]);
    for (i = 0; Queues[1].Window && i < 8; i++)
        TestAttachedQueues(Queues, FALSE, i & 1, (i >> 1) & 1, (i >> 2) & 1);
    for (i = 0; Queues[1].Window && i < 8; i++)
        TestAttachedQueues(Queues, TRUE, i & 1, (i >> 1) & 1, (i >> 2) & 1);
    Queues[1].Command = CommandEnd;
    SetEvent(Queues[1].Request);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(MouseMoveExtraInfo)
{
    QUEUE Queues[2] = { { 0 }, { 1 } };
    BOOL Saved;
    POINT Old;
    ULONG i;

    Saved = GetCursorPos(&Old);
    ok(Saved, "GetCursorPos failed, error %lu\n", GetLastError());
    ok(SetCursorPos(60, 60), "SetCursorPos failed, error %lu\n", GetLastError());
    Queues[1].Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Queues[1].Request = CreateEventW(NULL, FALSE, FALSE, NULL);
    Queues[1].Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Queues[1].Ready && Queues[1].Request && Queues[1].Done, "CreateEventW failed, error %lu\n", GetLastError());
    if (CreateTestWindow(&Queues[0]))
    {
        for (i = 0; i < RTL_NUMBER_OF(OneQueueCases); i++)
            TestCase(Queues, &OneQueueCases[i]);
        if (Queues[1].Ready && Queues[1].Request && Queues[1].Done)
            TestTwoQueues(Queues);
        DestroyWindow(Queues[0].Window);
    }
    if (Queues[1].Ready)
        CloseHandle(Queues[1].Ready);
    if (Queues[1].Request)
        CloseHandle(Queues[1].Request);
    if (Queues[1].Done)
        CloseHandle(Queues[1].Done);
    if (Saved)
        SetCursorPos(Old.x, Old.y);
}
