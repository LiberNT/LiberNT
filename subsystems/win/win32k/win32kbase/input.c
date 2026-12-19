/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input queues, the system cursors and the cursor state of the session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"

#define W32K_TAG_INPUT_QUEUE 'qI3W'

static PW32K_USER_OBJECT W32kSystemCursors[W32kSystemCursorCount];
static PW32K_USER_OBJECT W32kScreenCursor;
static PW32K_INPUT_QUEUE W32kForegroundInput;

PW32K_INPUT_QUEUE
NTAPI
W32kAllocInputQueue(VOID)
{
    PW32K_INPUT_QUEUE Queue;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Queue = ExAllocatePoolZero(PagedPool, sizeof(*Queue), W32K_TAG_INPUT_QUEUE);
    if (Queue == NULL)
        return NULL;
    Queue->Threads = 1;
    Queue->CursorLevel = W32kGetSystemMetric(SM_MOUSEPRESENT) ? 0 : -1;
    Queue->Cursor = W32kSystemCursors[W32kSystemCursorWait];
    if (Queue->Cursor != NULL)
        W32kReferenceUserObject(Queue->Cursor);
    return Queue;
}

VOID
NTAPI
W32kReleaseInputQueue(
    _In_ PW32K_INPUT_QUEUE Queue)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Threads > 0);

    Queue->Threads--;
    if (Queue->Threads != 0)
        return;
    ASSERT(Queue->Active == NULL);
    ASSERT(Queue->Focus == NULL);
    ASSERT(Queue->Capture == NULL);
    W32kSetQueueWindow(&Queue->Active, NULL);
    W32kSetQueueWindow(&Queue->Focus, NULL);
    W32kSetQueueWindow(&Queue->Capture, NULL);
    if (W32kForegroundInput == Queue)
        W32kForegroundInput = NULL;
    if (Queue->Cursor != NULL)
        W32kDereferenceUserObject(Queue->Cursor);
    ExFreePoolWithTag(Queue, W32K_TAG_INPUT_QUEUE);
}

VOID
NTAPI
W32kSetQueueWindow(
    _Inout_ PW32K_USER_OBJECT *Slot,
    _In_opt_ PVOID Window)
{
    PW32K_USER_OBJECT Previous = *Slot;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Previous == Window)
        return;
    if (Window != NULL)
        W32kReferenceUserObject(Window);
    *Slot = Window;
    if (Previous != NULL)
        W32kDereferenceUserObject(Previous);
}

PW32K_INPUT_QUEUE
NTAPI
W32kGetForegroundInputQueue(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kForegroundInput;
}

VOID
NTAPI
W32kSetForegroundInputQueue(
    _In_opt_ PW32K_INPUT_QUEUE Queue)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue == NULL || Queue->Threads > 0);
    W32kForegroundInput = Queue;
}

PVOID
NTAPI
W32kSetQueueCursor(
    _Inout_ PW32K_INPUT_QUEUE Queue,
    _In_opt_ PVOID Cursor)
{
    PW32K_USER_OBJECT Previous;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Threads > 0);

    Previous = Queue->Cursor;
    if (Cursor != NULL)
        W32kReferenceUserObject(Cursor);
    Queue->Cursor = Cursor;
    return Previous;
}

PVOID
NTAPI
W32kGetSystemCursor(
    _In_ W32K_SYSTEM_CURSOR Index)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Index < W32kSystemCursorCount);
    return W32kSystemCursors[Index];
}

BOOLEAN
NTAPI
W32kInstallSystemCursor(
    _In_ W32K_SYSTEM_CURSOR Index,
    _In_ PVOID Cursor)
{
    PW32K_USER_OBJECT Header = Cursor;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Index < W32kSystemCursorCount);
    ASSERT(Header != NULL);
    ASSERT(Header->Owner == NULL);
    ASSERT(!(Header->Flags & W32K_USER_OBJECT_DESTROYED));

    /* TODO: SetSystemCursor replaces the contents of an installed system cursor */
    if (W32kSystemCursors[Index] != NULL)
        return FALSE;
    W32kReferenceUserObject(Header);
    W32kSystemCursors[Index] = Header;
    if (Index == W32kSystemCursorArrow && W32kScreenCursor == NULL)
    {
        W32kReferenceUserObject(Header);
        W32kScreenCursor = Header;
    }
    return TRUE;
}

VOID
NTAPI
W32kGetCursorState(
    _Out_ PULONG Flags,
    _Out_ PHANDLE Cursor,
    _Out_ PPOINT Position)
{
    ASSERT(W32kIsUserLocked());

    /* TODO: mouse input from the raw input thread shows the cursor and moves it */
    *Flags = CURSOR_SUPPRESSED;
    *Cursor = W32kScreenCursor != NULL ? W32kScreenCursor->Handle : NULL;
    Position->x = W32kGetSystemMetric(SM_CXSCREEN) / 2;
    Position->y = W32kGetSystemMetric(SM_CYSCREEN) / 2;
}
