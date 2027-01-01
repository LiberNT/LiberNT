/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The screen cursor taken from the queue that owns the pointer, its suppression and its moves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/input.c"
#include <hostrt.h>
#include "session.h"

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kInputSessionPart };

W32K_FULL_CALLBACKS W32kFullCallbacks;

static LONG LockDepth;
static W32K_USER_OBJECT ArrowCursor = { (HANDLE)(ULONG_PTR)0x10003 };
static W32K_USER_OBJECT WaitCursor = { (HANDLE)(ULONG_PTR)0x10005 };
static W32K_USER_OBJECT BeamCursor = { (HANDLE)(ULONG_PTR)0x10007 };
static ULONG Moves;
static ULONG DisplayMoves;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
VOID W32kMovePointToMonitorLocked(PPOINT Point) { (VOID)Point; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
VOID NTAPI W32kReferenceUserObject(PVOID Object) { ((PW32K_USER_OBJECT)Object)->References++; }

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(((PW32K_USER_OBJECT)Object)->References > 0);
    ((PW32K_USER_OBJECT)Object)->References--;
}

LONG NTAPI W32kGetSystemMetric(INT Index)
{
    switch (Index)
    {
        case SM_MOUSEPRESENT:
            return 1;
        case SM_CXSCREEN:
        case SM_CXVIRTUALSCREEN:
            return 800;
        case SM_CYSCREEN:
        case SM_CYVIRTUALSCREEN:
            return 600;
        default:
            return 0;
    }
}

static VOID NTAPI PointerMoved(BOOLEAN DisplayChanged)
{
    HOST_CHECK_MSG(LockDepth > 0, "the pointer is moved on the screen without the user lock");
    if (DisplayChanged)
        DisplayMoves++;
    else
        Moves++;
}

static ULONG Flags(PHANDLE Cursor)
{
    ULONG Result;
    POINT Position;

    W32kGetCursorState(&Result, Cursor, &Position);
    return Result;
}

static VOID TestBeforeInput(VOID)
{
    HANDLE Cursor;

    HOST_CHECK(W32kInstallSystemCursor(W32kSystemCursorWait, &WaitCursor));
    HOST_CHECK(W32kInstallSystemCursor(W32kSystemCursorArrow, &ArrowCursor));
    HOST_CHECK_MSG(Flags(&Cursor) == CURSOR_SUPPRESSED && Cursor == ArrowCursor.Handle,
                   "before any mouse input the cursor is not the suppressed arrow");
    HOST_CHECK_MSG(W32kGetDrawnCursor() == NULL, "a suppressed cursor is drawn");
    HOST_CHECK_MSG(!W32kUpdateScreenCursor() && Flags(&Cursor) == CURSOR_SUPPRESSED && Cursor == ArrowCursor.Handle,
                   "without a queue that owns the pointer the screen loses the arrow");

    W32kSetCursorSuppressed(FALSE);
    HOST_CHECK_MSG(Flags(&Cursor) == CURSOR_SHOWING && W32kGetDrawnCursor() == &ArrowCursor,
                   "mouse input does not show the arrow");
}

static VOID TestOwnerQueue(VOID)
{
    PW32K_INPUT_QUEUE First, Second;
    HANDLE Cursor;
    PVOID Previous;

    First = W32kAllocInputQueue();
    Second = W32kAllocInputQueue();
    HOST_CHECK(First != NULL && Second != NULL);
    HOST_CHECK_MSG(First->Cursor == &WaitCursor && First->CursorLevel == 0, "a new queue does not start with the wait cursor");

    W32kSetPointerQueue(First);
    HOST_CHECK(W32kGetPointerQueue() == First);
    HOST_CHECK_MSG(W32kUpdateScreenCursor() && W32kGetDrawnCursor() == &WaitCursor,
                   "the screen does not take the cursor of the queue that owns the pointer");
    HOST_CHECK_MSG(!W32kUpdateScreenCursor(), "an unchanged screen cursor reports a change");

    Previous = W32kSetQueueCursor(Second, &BeamCursor);
    W32kDereferenceUserObject(Previous);
    HOST_CHECK_MSG(!W32kUpdateScreenCursor() && W32kGetDrawnCursor() == &WaitCursor,
                   "a queue that does not own the pointer changes the screen");
    W32kSetPointerQueue(Second);
    HOST_CHECK(W32kUpdateScreenCursor() && W32kGetDrawnCursor() == &BeamCursor);

    Second->CursorLevel = -1;
    HOST_CHECK_MSG(W32kUpdateScreenCursor() && W32kGetDrawnCursor() == NULL && Flags(&Cursor) == 0,
                   "a queue that hides the cursor leaves it on the screen");
    HOST_CHECK(Cursor == NULL);
    Second->CursorLevel = 0;
    HOST_CHECK(W32kUpdateScreenCursor() && Flags(&Cursor) == CURSOR_SHOWING);

    Previous = W32kSetQueueCursor(Second, NULL);
    W32kDereferenceUserObject(Previous);
    HOST_CHECK_MSG(W32kUpdateScreenCursor() && W32kGetDrawnCursor() == NULL && Flags(&Cursor) == 0 && Cursor == NULL,
                   "a queue without a cursor leaves one on the screen");
    HOST_CHECK_MSG(BeamCursor.References == 0, "the screen keeps the cursor it no longer shows");

    W32kSetCursorSuppressed(TRUE);
    Previous = W32kSetQueueCursor(Second, &BeamCursor);
    HOST_CHECK(Previous == NULL);
    HOST_CHECK(W32kUpdateScreenCursor() && Flags(&Cursor) == CURSOR_SUPPRESSED && W32kGetDrawnCursor() == NULL);
    W32kSetCursorSuppressed(FALSE);
    HOST_CHECK(Flags(&Cursor) == CURSOR_SHOWING && W32kGetDrawnCursor() == &BeamCursor);

    HOST_CHECK(BeamCursor.References == 2);
    W32kReleaseInputQueue(Second);
    HOST_CHECK_MSG(W32kGetPointerQueue() == NULL, "a freed queue keeps owning the pointer");
    HOST_CHECK_MSG(!W32kUpdateScreenCursor() && W32kGetDrawnCursor() == &BeamCursor && BeamCursor.References == 1,
                   "the screen loses its cursor when the queue that owned the pointer goes");
    W32kSetPointerQueue(First);
    HOST_CHECK(W32kUpdateScreenCursor() && W32kGetDrawnCursor() == &WaitCursor && BeamCursor.References == 0);
    W32kReleaseInputQueue(First);
    HOST_CHECK(W32kGetPointerQueue() == NULL);
}

static VOID TestMoves(VOID)
{
    POINT Position;

    W32kFullCallbacks.PointerMoved = PointerMoved;
    W32kGetCursorPosition(&Position);
    HOST_CHECK_MSG(Position.x == 400 && Position.y == 300, "before any input the pointer is not at the screen centre");
    HOST_CHECK_MSG(!W32kSetCursorPosition(400, 300) && Moves == 0, "a move to the same place moves the pointer");
    HOST_CHECK_MSG(W32kSetCursorPosition(10, 20) && Moves == 1, "the screen pointer does not follow a move");
    HOST_CHECK_MSG(W32kSetCursorPosition(900, 20) && Moves == 2, "a move clamped to the screen edge is lost");
    W32kGetCursorPosition(&Position);
    HOST_CHECK(Position.x == 799 && Position.y == 20);
    HOST_CHECK(!W32kSetCursorPosition(1000, 20) && Moves == 2);
    W32kFitCursorToScreen();
    HOST_CHECK_MSG(DisplayMoves == 1 && Moves == 2, "a display change does not give the pointer again");
    W32kFullCallbacks.PointerMoved = NULL;
}

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    LockDepth = 1;
    TestBeforeInput();
    TestOwnerQueue();
    TestMoves();
    LockDepth = 0;
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
