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
#define LAST_POSITION 20
#define MESSAGE_TIMEOUT 10000
#define MAX_TRIES 3
#define MAX_MOVES 8
#define RESIZE_FLAGS (SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)

typedef enum _STEP_TYPE
{
    StepEnd,
    StepMove,
    StepLook,
    StepResize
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
    CheckMoves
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
    const TEST_CASE *Case;
    BOOL StatusSet;
    BOOL StatusCleared;
    ULONG Count;
    MOVE Moves[MAX_MOVES];
} QUEUE;

typedef enum _RESULT
{
    ResultSame,
    ResultOtherMoves,
    ResultWrong
} RESULT;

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
      { { CheckMoves, 2, { { IMO_INJECTED, 80, 80, FIRST_EXTRA }, { IMO_SYSTEM, 80, 80, 0 } } } } },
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
      { { CheckNoMove }, { CheckMoves, 1, { { IMO_INJECTED, 40, 40, SECOND_EXTRA } } } } },
    { "the other queue after a look", 1,
      { { StepMove, 0, 30, FIRST_EXTRA }, { StepLook, 0, 30 }, { StepMove, 1, 40, SECOND_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 30, 30, FIRST_EXTRA } } },
        { CheckMoves, 1, { { IMO_INJECTED, 40, 40, SECOND_EXTRA } } } } },
    { "back to the first queue", 1,
      { { StepMove, 0, 30, FIRST_EXTRA }, { StepMove, 1, 40, SECOND_EXTRA }, { StepMove, 0, 60, THIRD_EXTRA } },
      { { CheckMoves, 1, { { IMO_INJECTED, 60, 60, THIRD_EXTRA } } }, { CheckNoMove } } },
};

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
    ULONGLONG End = GetTickCount64() + MESSAGE_TIMEOUT, Now;

    for (Now = GetTickCount64(); Now < End; Now = GetTickCount64())
    {
        if (PeekMessageW(Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, Remove))
            return TRUE;
        DispatchOthers();
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
    }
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

    if (!WaitForMove(Queue->Window, PM_REMOVE, &Msg))
        return FALSE;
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

static BOOL
ReceiveLastMove(
    _Inout_ QUEUE *Queue)
{
    ULONG Try;
    MOVE Move;

    for (Try = 0; Try < MAX_TRIES; Try++)
    {
        Queue->LastPosition = LAST_POSITION + (Queue->LastPosition == LAST_POSITION);
        Queue->LastExtra++;
        MoveTo(Queue->Window, Queue->LastPosition, Queue->LastExtra);
        while (ReceiveMove(Queue, &Move))
        {
            if (IsMove(&Move, IMO_INJECTED, Queue->LastPosition, Queue->LastExtra))
            {
                if (Queue->Count < MAX_MOVES)
                    Queue->Count--;
                return TRUE;
            }
            if (IsMove(&Move, IMO_SYSTEM, Queue->LastPosition, 0))
                break;
        }
    }
    return FALSE;
}

static VOID
ReceiveMoves(
    _Inout_ QUEUE *Queue)
{
    const EXPECTED *Expected = &Queue->Case->Expected[Queue->Index];
    MOVE Move;
    MSG Msg;

    Queue->Count = 0;
    if (Expected->Check == CheckNoMove)
    {
        Queue->StatusSet = HIWORD(GetQueueStatus(QS_MOUSEMOVE)) == QS_MOUSEMOVE;
        if (PeekMessageW(&Msg, Queue->Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE))
            ReceiveMove(Queue, &Move);
        Queue->StatusCleared = HIWORD(GetQueueStatus(QS_MOUSEMOVE)) == 0;
        return;
    }
    while (Queue->Count < Expected->Count && ReceiveMove(Queue, &Move));
    ok(ReceiveLastMove(Queue), "%s: queue %lu: the last move is missing\n", Queue->Case->Name, Queue->Index);
}

static RESULT
CompareMoves(
    _In_ const QUEUE *Queue,
    _In_ INT OldPosition)
{
    const EXPECTED *Expected = &Queue->Case->Expected[Queue->Index];
    BOOL Same = Queue->Count == Expected->Count && Queue->Count <= RTL_NUMBER_OF(Expected->Moves);
    const MOVE *Move, *Other;
    const STEP *Step;
    BOOL Known;
    ULONG i;

    if (Expected->Check == CheckNoMove && !Queue->Count && !(Queue->StatusSet && Queue->StatusCleared))
        return ResultWrong;
    for (i = 0; i < Queue->Count; i++)
    {
        Move = &Queue->Moves[i];
        if (Same)
        {
            Other = &Expected->Moves[i];
            Same = IsMove(Move, Other->Origin, Other->X ? Other->X : OldPosition, Other->Extra);
        }
        if (IsMove(Move, IMO_SYSTEM, OldPosition, 0) || IsMove(Move, IMO_SYSTEM, LAST_POSITION, 0) ||
            IsMove(Move, IMO_SYSTEM, LAST_POSITION + 1, 0))
        {
            continue;
        }
        Known = FALSE;
        for (Step = Queue->Case->Steps; Step->Type != StepEnd; Step++)
        {
            if (Step->Type != StepMove || Step->Queue != Queue->Index)
                continue;
            Known |= IsMove(Move, IMO_INJECTED, Step->Position, Step->Extra);
            Known |= IsMove(Move, IMO_SYSTEM, Step->Position, 0);
        }
        if (!Known)
            return ResultWrong;
    }
    return Same ? ResultSame : ResultOtherMoves;
}

static VOID
Resize(
    _Inout_ QUEUE *Queue)
{
    Queue->Width = Queue->Width == 200 ? 210 : 200;
    ok(SetWindowPos(Queue->Window, NULL, 0, 0, Queue->Width, 200, RESIZE_FLAGS), "SetWindowPos failed, error %lu\n",
       GetLastError());
}

static RESULT
RunCase(
    _Inout_ QUEUE *Queues,
    _In_ const TEST_CASE *Case)
{
    INT OldPositions[2] = { Queues[0].LastPosition, Queues[1].LastPosition };
    RESULT Result = ResultSame, QueueResult;
    const STEP *Step;
    QUEUE *Queue;
    ULONG i;
    MSG Msg;

    for (Step = Case->Steps; Step->Type != StepEnd; Step++)
    {
        Queue = &Queues[Step->Queue];
        if (Step->Type == StepMove)
            MoveTo(Queue->Window, Step->Position, Step->Extra);
        else if (Step->Type == StepResize)
            Resize(Queue);
        else
            ok(WaitForMove(Queue->Window, PM_NOREMOVE, &Msg), "%s: no move to look at\n", Case->Name);
    }
    for (i = 0; i < 2; i++)
    {
        Queue = &Queues[Case->FirstQueue ^ i];
        if (Case->Expected[Queue->Index].Check == CheckNothing)
            continue;
        Queue->Case = Case;
        if (Queue->Index)
        {
            SetEvent(Queue->Request);
            WaitForSingleObject(Queue->Done, INFINITE);
        }
        else
        {
            ReceiveMoves(Queue);
        }
    }
    for (i = 0; i < 2; i++)
    {
        if (Case->Expected[i].Check == CheckNothing)
            continue;
        QueueResult = CompareMoves(&Queues[i], OldPositions[i]);
        if (QueueResult > Result)
            Result = QueueResult;
    }
    return Result;
}

static VOID
TestCase(
    _Inout_ QUEUE *Queues,
    _In_ const TEST_CASE *Case)
{
    RESULT Result;
    ULONG Try = 0, i, j;

    while ((Result = RunCase(Queues, Case)) == ResultOtherMoves && ++Try < MAX_TRIES)
        trace("%s: other moves came between, trying again\n", Case->Name);
    ok(Result == ResultSame, "%s: %s\n", Case->Name, Result == ResultWrong ? "a wrong move" : "not the expected moves");
    if (Result == ResultSame)
        return;
    for (i = 0; i < 2; i++)
    {
        for (j = 0; Case->Expected[i].Check != CheckNothing && j < Queues[i].Count; j++)
        {
            trace("queue %lu, move %lu of %lu: to %d,%d with origin %d and %p\n", i, j, Queues[i].Count,
                  Queues[i].Moves[j].X, Queues[i].Moves[j].Y, Queues[i].Moves[j].Origin,
                  (PVOID)Queues[i].Moves[j].Extra);
        }
    }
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
    ok(ReceiveLastMove(Queue), "a new window: the last move is missing\n");
    return TRUE;
}

static DWORD WINAPI
OtherThread(
    _In_ PVOID Parameter)
{
    QUEUE *Queue = Parameter;

    CreateTestWindow(Queue);
    SetEvent(Queue->Ready);
    while (WaitForSingleObject(Queue->Request, INFINITE) == WAIT_OBJECT_0 && Queue->Case)
    {
        ReceiveMoves(Queue);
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
    Queues[1].Case = NULL;
    SetEvent(Queues[1].Request);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(MouseMoveExtraInfo)
{
    QUEUE Queues[2] = { { 0 }, { 1 } };
    POINT Old;
    ULONG i;

    ok(GetCursorPos(&Old), "GetCursorPos failed, error %lu\n", GetLastError());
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
    SetCursorPos(Old.x, Old.y);
}
