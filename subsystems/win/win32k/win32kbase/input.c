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
static POINT W32kCursorPosition;
static BOOLEAN W32kCursorPositionSet;
static RECT W32kCursorClip;
static BOOLEAN W32kCursorClipped;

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

static
VOID
W32kFreeInputQueue(
    _In_ PW32K_INPUT_QUEUE Queue)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue->Threads == 0);
    ASSERT(Queue->Locks == 0);
    ASSERT(IsListEmpty(&Queue->Messages));

    W32kSetQueueWindow(&Queue->Active, NULL);
    W32kSetQueueWindow(&Queue->Focus, NULL);
    W32kSetQueueWindow(&Queue->Capture, NULL);
    W32kSetQueueWindow(&Queue->MenuOwner, NULL);
    W32kSetQueueWindow(&Queue->MoveSize, NULL);
    W32kSetQueueWindow(&Queue->Caret.Window, NULL);
    if (W32kForegroundInput == Queue)
        W32kForegroundInput = NULL;
    if (Queue->Cursor != NULL)
        W32kDereferenceUserObject(Queue->Cursor);
    ExFreePoolWithTag(Queue, W32K_TAG_INPUT_QUEUE);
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
    ASSERT(Queue->MenuOwner == NULL);
    ASSERT(Queue->MoveSize == NULL);
    ASSERT(Queue->Caret.Window == NULL);
    ASSERT(IsListEmpty(&Queue->Messages));
    if (W32kForegroundInput == Queue)
        W32kForegroundInput = NULL;
    if (Queue->Locks == 0)
        W32kFreeInputQueue(Queue);
}

static
VOID
NTAPI
W32kReleaseInputQueueLock(
    _In_ PVOID Object)
{
    PW32K_INPUT_QUEUE Queue = Object;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Locks > 0);

    Queue->Locks--;
    if (Queue->Locks == 0 && Queue->Threads == 0)
        W32kFreeInputQueue(Queue);
}

VOID
NTAPI
W32kLockInputQueue(
    _Inout_ PW32K_INPUT_QUEUE Queue,
    _Out_ PW32K_POOL_LOCK Lock)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Locks >= 0);

    Queue->Locks++;
    W32kPushReleaseLock(Queue, W32kReleaseInputQueueLock, Lock);
}

VOID
NTAPI
W32kUnlockInputQueue(
    _Inout_ PW32K_POOL_LOCK Lock)
{
    PAGED_CODE();
    ASSERT(Lock != NULL);
    ASSERT(Lock->Release == W32kReleaseInputQueueLock);

    W32kPopAndFreePoolLock(Lock);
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

    /* TODO: mouse input from the raw input thread shows the cursor */
    *Flags = CURSOR_SUPPRESSED;
    *Cursor = W32kScreenCursor != NULL ? W32kScreenCursor->Handle : NULL;
    W32kGetCursorPosition(Position);
}

static
BOOLEAN
W32kIntersectRect(
    _Out_ PRECT Result,
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    RECT Rect;

    Rect.left = max(First->left, Second->left);
    Rect.top = max(First->top, Second->top);
    Rect.right = min(First->right, Second->right);
    Rect.bottom = min(First->bottom, Second->bottom);
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
        return FALSE;
    *Result = Rect;
    return TRUE;
}

static
VOID
W32kGetScreenBounds(
    _Out_ PRECT Bounds)
{
    ASSERT(W32kIsUserLocked());

    Bounds->left = W32kGetSystemMetric(SM_XVIRTUALSCREEN);
    Bounds->top = W32kGetSystemMetric(SM_YVIRTUALSCREEN);
    Bounds->right = Bounds->left + W32kGetSystemMetric(SM_CXVIRTUALSCREEN);
    Bounds->bottom = Bounds->top + W32kGetSystemMetric(SM_CYVIRTUALSCREEN);
}

static
VOID
W32kGetCursorBounds(
    _Out_ PRECT Bounds)
{
    ASSERT(W32kIsUserLocked());

    if (W32kCursorClipped)
        *Bounds = W32kCursorClip;
    else
        W32kGetScreenBounds(Bounds);
}

VOID
NTAPI
W32kGetCursorPosition(
    _Out_ PPOINT Position)
{
    ASSERT(W32kIsUserLocked());

    if (W32kCursorPositionSet)
    {
        *Position = W32kCursorPosition;
        return;
    }
    Position->x = W32kGetSystemMetric(SM_CXSCREEN) / 2;
    Position->y = W32kGetSystemMetric(SM_CYSCREEN) / 2;
}

VOID
NTAPI
W32kClampCursorPosition(
    _Inout_ PPOINT Point)
{
    RECT Bounds;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetCursorBounds(&Bounds);
    if (Bounds.right <= Bounds.left || Bounds.bottom <= Bounds.top)
        return;
    Point->x = max(Point->x, Bounds.left);
    Point->x = min(Point->x, Bounds.right - 1);
    Point->y = max(Point->y, Bounds.top);
    Point->y = min(Point->y, Bounds.bottom - 1);
}

BOOLEAN
NTAPI
W32kSetCursorPosition(
    _In_ LONG X,
    _In_ LONG Y)
{
    POINT Previous;
    RECT Bounds;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetCursorPosition(&Previous);
    W32kGetCursorBounds(&Bounds);
    if (Bounds.right <= Bounds.left || Bounds.bottom <= Bounds.top)
        return FALSE;
    X = max(X, Bounds.left);
    X = min(X, Bounds.right - 1);
    Y = max(Y, Bounds.top);
    Y = min(Y, Bounds.bottom - 1);
    W32kCursorPosition.x = X;
    W32kCursorPosition.y = Y;
    W32kCursorPositionSet = TRUE;
    ASSERT(X >= Bounds.left && X < Bounds.right);
    ASSERT(Y >= Bounds.top && Y < Bounds.bottom);
    return Previous.x != X || Previous.y != Y;
}

BOOL
APIENTRY
NtUserClipCursor(
    _In_opt_ const RECT *UserRect)
{
    POINT Position;
    RECT Screen;
    RECT Rect;

    PAGED_CODE();

    if (UserRect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            W32kSetLastError(RtlNtStatusToDosError(_SEH2_GetExceptionCode()));
            _SEH2_YIELD(return FALSE);
        }
        _SEH2_END;
        if (Rect.left > Rect.right || Rect.top > Rect.bottom)
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }

    /* TODO: refuse a caller without WINSTA_WRITEATTRIBUTES or whose desktop is not the input desktop */
    W32kEnterUserExclusive();
    W32kGetScreenBounds(&Screen);
    if (UserRect == NULL || !W32kIntersectRect(&Rect, &Rect, &Screen))
    {
        W32kCursorClipped = FALSE;
    }
    else
    {
        W32kCursorClip = Rect;
        W32kCursorClipped = TRUE;
    }
    W32kGetCursorPosition(&Position);
    W32kSetCursorPosition(Position.x, Position.y);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserGetClipCursor(
    _Out_ RECT *UserRect)
{
    RECT Rect;

    PAGED_CODE();

    if (UserRect == NULL)
        return FALSE;
    W32kEnterUserShared();
    W32kGetCursorBounds(&Rect);
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastError(RtlNtStatusToDosError(_SEH2_GetExceptionCode()));
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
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
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            W32kSetKeyDown(Queue->KeyState, VK_LBUTTON, TRUE, W32K_KEY_TOGGLED);
            return;
        case WM_LBUTTONUP:
        case WM_NCLBUTTONUP:
            W32kSetKeyDown(Queue->KeyState, VK_LBUTTON, FALSE, W32K_KEY_TOGGLED);
            return;
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_NCRBUTTONDOWN:
        case WM_NCRBUTTONDBLCLK:
            W32kSetKeyDown(Queue->KeyState, VK_RBUTTON, TRUE, W32K_KEY_TOGGLED);
            return;
        case WM_RBUTTONUP:
        case WM_NCRBUTTONUP:
            W32kSetKeyDown(Queue->KeyState, VK_RBUTTON, FALSE, W32K_KEY_TOGGLED);
            return;
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        case WM_NCMBUTTONDOWN:
        case WM_NCMBUTTONDBLCLK:
            W32kSetKeyDown(Queue->KeyState, VK_MBUTTON, TRUE, W32K_KEY_TOGGLED);
            return;
        case WM_MBUTTONUP:
        case WM_NCMBUTTONUP:
            W32kSetKeyDown(Queue->KeyState, VK_MBUTTON, FALSE, W32K_KEY_TOGGLED);
            return;
        case WM_XBUTTONDOWN:
        case WM_XBUTTONDBLCLK:
        case WM_XBUTTONUP:
        case WM_NCXBUTTONDOWN:
        case WM_NCXBUTTONDBLCLK:
        case WM_NCXBUTTONUP:
            W32kSetKeyDown(Queue->KeyState, (HIWORD(WParam) == XBUTTON2) ? VK_XBUTTON2 : VK_XBUTTON1,
                           Message != WM_XBUTTONUP && Message != WM_NCXBUTTONUP, W32K_KEY_TOGGLED);
            return;
        default:
            return;
    }
    if (Vk == VK_PACKET)
        return;
    W32kUpdateKeyPair(Queue->KeyState, Vk, W32kSpecificKey(Vk, (USHORT)((LParam >> 16) & 0xff), (LParam & 0x01000000) != 0),
                      Down, W32K_KEY_TOGGLED);
}
