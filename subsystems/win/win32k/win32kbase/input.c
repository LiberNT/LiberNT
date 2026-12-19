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
static UCHAR W32kAsyncKeyState[256];

#define W32K_KEY_PRESSED 0x01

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
    InitializeListHead(&Queue->Messages);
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
    ASSERT(IsListEmpty(&Queue->Messages));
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

UCHAR
NTAPI
W32kSpecificKey(
    _In_ UCHAR Vk,
    _In_ USHORT Scan,
    _In_ BOOLEAN Extended)
{
    switch (Vk)
    {
        case VK_SHIFT:
            return ((Scan & 0xff) == 0x36) ? VK_RSHIFT : VK_LSHIFT;
        case VK_CONTROL:
            return Extended ? VK_RCONTROL : VK_LCONTROL;
        case VK_MENU:
            return Extended ? VK_RMENU : VK_LMENU;
        default:
            return 0;
    }
}

static
VOID
W32kSetKeyDown(
    _Inout_updates_(256) PUCHAR State,
    _In_ UCHAR Vk,
    _In_ BOOLEAN Down,
    _In_ UCHAR Pressed)
{
    if (Down)
    {
        if (!(State[Vk] & W32K_KEY_DOWN))
            State[Vk] ^= Pressed;
        State[Vk] |= W32K_KEY_DOWN;
    }
    else
    {
        State[Vk] &= ~W32K_KEY_DOWN;
    }
}

static
VOID
W32kUpdateKeyPair(
    _Inout_updates_(256) PUCHAR State,
    _In_ UCHAR Vk,
    _In_ UCHAR Specific,
    _In_ BOOLEAN Down,
    _In_ UCHAR Pressed)
{
    UCHAR Other;

    if (Specific == 0)
    {
        W32kSetKeyDown(State, Vk, Down, Pressed);
        return;
    }
    W32kSetKeyDown(State, Specific, Down, Pressed);
    Other = (Specific == VK_LSHIFT) ? VK_RSHIFT : (Specific == VK_RSHIFT) ? VK_LSHIFT :
            (Specific == VK_LCONTROL) ? VK_RCONTROL : (Specific == VK_RCONTROL) ? VK_LCONTROL :
            (Specific == VK_LMENU) ? VK_RMENU : VK_LMENU;
    W32kSetKeyDown(State, Vk, Down || (State[Other] & W32K_KEY_DOWN), Pressed);
}

VOID
NTAPI
W32kUpdateAsyncKeyState(
    _In_ UCHAR Vk,
    _In_ UCHAR Specific,
    _In_ BOOLEAN Down)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Specific == 0 || Vk == VK_SHIFT || Vk == VK_CONTROL || Vk == VK_MENU);

    if (Down)
    {
        W32kAsyncKeyState[Vk] |= W32K_KEY_PRESSED;
        if (Specific != 0)
            W32kAsyncKeyState[Specific] |= W32K_KEY_PRESSED;
    }
    W32kUpdateKeyPair(W32kAsyncKeyState, Vk, Specific, Down, 0);
}

BOOLEAN
NTAPI
W32kIsAsyncKeyDown(
    _In_ UCHAR Vk)
{
    ASSERT(W32kIsUserLocked());

    return (W32kAsyncKeyState[Vk] & W32K_KEY_DOWN) != 0;
}

SHORT
NTAPI
W32kGetAsyncKeyState(
    _In_ UCHAR Vk)
{
    SHORT State;

    ASSERT(W32kIsUserLockedExclusive());

    State = (SHORT)(((W32kAsyncKeyState[Vk] & W32K_KEY_DOWN) ? 0x8000 : 0) |
                    ((W32kAsyncKeyState[Vk] & W32K_KEY_PRESSED) ? 0x0001 : 0));
    W32kAsyncKeyState[Vk] &= ~W32K_KEY_PRESSED;
    return State;
}

SHORT
NTAPI
W32kGetKeyState(
    _In_ PW32K_INPUT_QUEUE Queue,
    _In_ UCHAR Vk)
{
    UCHAR State;

    ASSERT(W32kIsUserLocked());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Threads > 0);

    State = Queue->KeyState[Vk];
    return (SHORT)(((State & W32K_KEY_DOWN) ? 0xff80 : 0) | (State & W32K_KEY_TOGGLED));
}

VOID
NTAPI
W32kUpdateKeyStateForMessage(
    _Inout_ PW32K_INPUT_QUEUE Queue,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    UCHAR Vk = (UCHAR)WParam;
    BOOLEAN Down;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Threads > 0);

    switch (Message)
    {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            Down = TRUE;
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            Down = FALSE;
            break;
        default:
            /* TODO: the mouse button messages update the button keys */
            return;
    }
    if (Vk == VK_PACKET)
        return;
    W32kUpdateKeyPair(Queue->KeyState, Vk, W32kSpecificKey(Vk, (USHORT)((LParam >> 16) & 0xff), (LParam & 0x01000000) != 0),
                      Down, W32K_KEY_TOGGLED);
}
