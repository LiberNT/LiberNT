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
#define LAST_EXTRA 0x4c4e00ff
#define MESSAGE_TIMEOUT 10000
#define RESIZE_FLAGS (SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)

typedef struct _MOVE
{
    INPUT_MESSAGE_ORIGIN_ID Origin;
    INT X;
    INT Y;
    LPARAM Extra;
} MOVE;

typedef struct _OTHER_THREAD
{
    HWND Window;
    HANDLE Ready;
    HANDLE Check;
    HANDLE Checked;
    BOOL Stop;
    PCSTR Case;
    const MOVE *Moves;
    ULONG Count;
} OTHER_THREAD;

static const MOVE NewWindow = { IMO_SYSTEM, 10, 10, 0 };
static const MOVE LastMove = { IMO_INJECTED, 20, 20, LAST_EXTRA };

static VOID
DispatchOthers(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, WM_MOUSEMOVE - 1, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static BOOL
LookForMove(
    _In_ HWND Window,
    _In_ INT X,
    _In_ INT Y)
{
    ULONGLONG End = GetTickCount64() + MESSAGE_TIMEOUT, Now;
    MSG Msg;

    for (Now = GetTickCount64(); Now < End; Now = GetTickCount64())
    {
        if (PeekMessageW(&Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_NOREMOVE))
            return Msg.lParam == MAKELPARAM(X, Y);
        DispatchOthers();
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
    }
    return FALSE;
}

static VOID
MoveTo(
    _In_ HWND Window,
    _In_ INT X,
    _In_ INT Y,
    _In_ ULONG_PTR Extra)
{
    POINT Point = { X, Y };
    INPUT Input = { INPUT_MOUSE };

    ClientToScreen(Window, &Point);
    Input.mi.dx = (Point.x * 65536 + 32768) / GetSystemMetrics(SM_CXSCREEN);
    Input.mi.dy = (Point.y * 65536 + 32768) / GetSystemMetrics(SM_CYSCREEN);
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    Input.mi.dwExtraInfo = Extra;
    ok(SendInput(1, &Input, sizeof(Input)) == 1, "SendInput failed, error %lu\n", GetLastError());
}

static BOOL
IsSameMove(
    _In_ const MOVE *Move,
    _In_ const MOVE *Expected)
{
    return Move->Origin == Expected->Origin && Move->X == Expected->X && Move->Y == Expected->Y &&
           Move->Extra == Expected->Extra;
}

static BOOL
ReceiveMove(
    _In_ HWND Window,
    _In_ PCSTR Case,
    _Out_ MOVE *Move)
{
    ULONGLONG End = GetTickCount64() + MESSAGE_TIMEOUT, Now;
    INPUT_MESSAGE_SOURCE Source;
    MSG Msg;

    for (Now = GetTickCount64(); Now < End; Now = GetTickCount64())
    {
        if (PeekMessageW(&Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE))
        {
            memset(&Source, 0xCC, sizeof(Source));
            ok(GetCurrentInputMessageSource(&Source), "%s: no source, error %lu\n", Case, GetLastError());
            Move->Origin = Source.originId;
            Move->X = GET_X_LPARAM(Msg.lParam);
            Move->Y = GET_Y_LPARAM(Msg.lParam);
            Move->Extra = GetMessageExtraInfo();
            return TRUE;
        }
        DispatchOthers();
        MsgWaitForMultipleObjects(0, NULL, FALSE, (DWORD)(End - Now), QS_ALLINPUT);
    }
    return FALSE;
}

static VOID
CheckLastMove(
    _In_ HWND Window,
    _In_ PCSTR Case,
    _In_ BOOL NewWindowMoves)
{
    BOOL Received;
    MOVE Move;

    MoveTo(Window, LastMove.X, LastMove.Y, LastMove.Extra);
    while ((Received = ReceiveMove(Window, Case, &Move)) && !IsSameMove(&Move, &LastMove))
    {
        ok(NewWindowMoves && IsSameMove(&Move, &NewWindow), "%s: one more move to %d,%d with origin %d and %p\n", Case,
           Move.X, Move.Y, Move.Origin, (PVOID)Move.Extra);
    }
    ok(Received, "%s: the last move is missing\n", Case);
}

static VOID
CheckMoves(
    _In_ HWND Window,
    _In_ PCSTR Case,
    _In_reads_(Count) const MOVE *Moves,
    _In_ ULONG Count)
{
    ULONG Received;
    MOVE Move;

    for (Received = 0; Received < Count && ReceiveMove(Window, Case, &Move); Received++)
    {
        ok(IsSameMove(&Move, &Moves[Received]), "%s: move %lu of %lu is to %d,%d with origin %d and %p\n", Case,
           Received, Count, Move.X, Move.Y, Move.Origin, (PVOID)Move.Extra);
    }
    ok(Received == Count, "%s: %lu moves, not %lu\n", Case, Received, Count);
    CheckLastMove(Window, Case, FALSE);
}

static VOID
CheckNewWindow(
    _In_ HWND Window,
    _In_ PCSTR Case)
{
    MOVE Move;

    ok(ReceiveMove(Window, Case, &Move) && IsSameMove(&Move, &NewWindow), "%s: no move of the system\n", Case);
    CheckLastMove(Window, Case, TRUE);
}

static VOID
CheckNoMove(
    _In_ HWND Window,
    _In_ PCSTR Case)
{
    MSG Msg;

    ok(HIWORD(GetQueueStatus(QS_MOUSEMOVE)) == QS_MOUSEMOVE, "%s: the status has no mouse move\n", Case);
    ok(!PeekMessageW(&Msg, Window, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE), "%s: a move to 0x%lx\n", Case,
       (ULONG)Msg.lParam);
    ok(HIWORD(GetQueueStatus(QS_MOUSEMOVE)) == 0, "%s: the status still has a mouse move\n", Case);
}

static VOID
Resize(
    _In_ HWND Window,
    _In_ INT Width)
{
    ok(SetWindowPos(Window, NULL, 0, 0, Width, 200, RESIZE_FLAGS), "SetWindowPos failed, error %lu\n", GetLastError());
}

static HWND
CreateTestWindow(
    _In_ INT X)
{
    HWND Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"static", NULL, WS_POPUP | WS_VISIBLE | SS_NOTIFY,
                                  X, 50, 200, 200, NULL, NULL, NULL, NULL);

    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    return Window;
}

static VOID
TestOneQueue(
    _In_ HWND Window)
{
    static const MOVE One[] = { { IMO_INJECTED, 30, 30, FIRST_EXTRA } };
    static const MOVE Two[] = { { IMO_INJECTED, 50, 50, SECOND_EXTRA } };
    static const MOVE AfterLook[] = { { IMO_INJECTED, 70, 70, SECOND_EXTRA } };
    static const MOVE SizeAfterMove[] = { { IMO_INJECTED, 80, 80, FIRST_EXTRA }, { IMO_SYSTEM, 80, 80, 0 } };
    static const MOVE SizeAfterLook[] = { { IMO_INJECTED, 90, 90, FIRST_EXTRA }, { IMO_SYSTEM, 90, 90, 0 } };
    static const MOVE MoveAfterSize[] = { { IMO_SYSTEM, 20, 20, 0 }, { IMO_INJECTED, 100, 100, FIRST_EXTRA } };

    CheckNewWindow(Window, "a new window");

    MoveTo(Window, 30, 30, FIRST_EXTRA);
    CheckMoves(Window, "one move", One, RTL_NUMBER_OF(One));

    MoveTo(Window, 40, 40, FIRST_EXTRA);
    MoveTo(Window, 50, 50, SECOND_EXTRA);
    CheckMoves(Window, "two moves", Two, RTL_NUMBER_OF(Two));

    MoveTo(Window, 60, 60, FIRST_EXTRA);
    ok(LookForMove(Window, 60, 60), "no mouse move to 60,60\n");
    MoveTo(Window, 70, 70, SECOND_EXTRA);
    CheckMoves(Window, "a move after a look at the first", AfterLook, RTL_NUMBER_OF(AfterLook));

    MoveTo(Window, 80, 80, FIRST_EXTRA);
    Resize(Window, 210);
    CheckMoves(Window, "a new size after a move", SizeAfterMove, RTL_NUMBER_OF(SizeAfterMove));

    MoveTo(Window, 90, 90, FIRST_EXTRA);
    ok(LookForMove(Window, 90, 90), "no mouse move to 90,90\n");
    Resize(Window, 220);
    CheckMoves(Window, "a new size after a look at the move", SizeAfterLook, RTL_NUMBER_OF(SizeAfterLook));

    Resize(Window, 230);
    ok(LookForMove(Window, LastMove.X, LastMove.Y), "no mouse move after the new size\n");
    MoveTo(Window, 100, 100, FIRST_EXTRA);
    CheckMoves(Window, "a move after a new size", MoveAfterSize, RTL_NUMBER_OF(MoveAfterSize));
}

static DWORD WINAPI
OtherThread(
    _In_ PVOID Parameter)
{
    OTHER_THREAD *Other = Parameter;

    Other->Window = CreateTestWindow(400);
    if (Other->Window)
        CheckNewWindow(Other->Window, "a new window of the other thread");
    SetEvent(Other->Ready);
    while (WaitForSingleObject(Other->Check, INFINITE) == WAIT_OBJECT_0 && !Other->Stop)
    {
        if (Other->Count)
            CheckMoves(Other->Window, Other->Case, Other->Moves, Other->Count);
        else
            CheckNoMove(Other->Window, Other->Case);
        SetEvent(Other->Checked);
    }
    if (Other->Window)
        DestroyWindow(Other->Window);
    return 0;
}

static VOID
CheckOther(
    _Inout_ OTHER_THREAD *Other,
    _In_ PCSTR Case,
    _In_reads_opt_(Count) const MOVE *Moves,
    _In_ ULONG Count)
{
    Other->Case = Case;
    Other->Moves = Moves;
    Other->Count = Count;
    SetEvent(Other->Check);
    WaitForSingleObject(Other->Checked, INFINITE);
}

static VOID
TestTwoQueues(
    _In_ HWND Window,
    _Inout_ OTHER_THREAD *Other)
{
    static const MOVE First[] = { { IMO_INJECTED, 30, 30, FIRST_EXTRA } };
    static const MOVE Second[] = { { IMO_INJECTED, 40, 40, SECOND_EXTRA } };
    static const MOVE Third[] = { { IMO_INJECTED, 60, 60, THIRD_EXTRA } };

    MoveTo(Window, 30, 30, FIRST_EXTRA);
    MoveTo(Other->Window, 40, 40, SECOND_EXTRA);
    CheckNoMove(Window, "the other queue, the first");
    CheckOther(Other, "the other queue, the second", Second, RTL_NUMBER_OF(Second));

    MoveTo(Window, 30, 30, FIRST_EXTRA);
    ok(LookForMove(Window, 30, 30), "no mouse move to 30,30\n");
    MoveTo(Other->Window, 40, 40, SECOND_EXTRA);
    CheckOther(Other, "the other queue after a look, the second", Second, RTL_NUMBER_OF(Second));
    CheckMoves(Window, "the other queue after a look, the first", First, RTL_NUMBER_OF(First));

    MoveTo(Window, 30, 30, FIRST_EXTRA);
    MoveTo(Other->Window, 40, 40, SECOND_EXTRA);
    MoveTo(Window, 60, 60, THIRD_EXTRA);
    CheckOther(Other, "back to the first queue, the second", NULL, 0);
    CheckMoves(Window, "back to the first queue, the first", Third, RTL_NUMBER_OF(Third));
}

START_TEST(MouseMoveExtraInfo)
{
    OTHER_THREAD Other = { NULL };
    HANDLE Thread;
    HWND Window;
    POINT Old;

    ok(GetCursorPos(&Old), "GetCursorPos failed, error %lu\n", GetLastError());
    ok(SetCursorPos(60, 60), "SetCursorPos failed, error %lu\n", GetLastError());
    Other.Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Check = CreateEventW(NULL, FALSE, FALSE, NULL);
    Other.Checked = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Other.Ready && Other.Check && Other.Checked, "CreateEventW failed, error %lu\n", GetLastError());
    Window = CreateTestWindow(50);
    if (Window && Other.Ready && Other.Check && Other.Checked)
    {
        TestOneQueue(Window);
        ok(SetCursorPos(410, 60), "SetCursorPos failed, error %lu\n", GetLastError());
        Thread = CreateThread(NULL, 0, OtherThread, &Other, 0, NULL);
        ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
        if (Thread)
        {
            WaitForSingleObject(Other.Ready, INFINITE);
            if (Other.Window)
                TestTwoQueues(Window, &Other);
            Other.Stop = TRUE;
            SetEvent(Other.Check);
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);
        }
    }
    if (Window)
        DestroyWindow(Window);
    if (Other.Ready)
        CloseHandle(Other.Ready);
    if (Other.Check)
        CloseHandle(Other.Check);
    if (Other.Checked)
        CloseHandle(Other.Checked);
    SetCursorPos(Old.x, Old.y);
}
