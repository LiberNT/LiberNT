/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input queues, the system cursors and the cursor state of the session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <ntddkbd.h>

#define W32K_TAG_INPUT_QUEUE 'qI3W'

typedef struct _W32K_INPUT_SESSION
{
    PW32K_USER_OBJECT W32kSystemCursors[W32kSystemCursorCount];
    PW32K_USER_OBJECT W32kScreenCursor;
    BOOLEAN W32kScreenCursorShown;
    BOOLEAN W32kMousePointing;
    BOOLEAN W32kSystemCursorHidden;
    BOOLEAN W32kCursorVanished;
    BOOLEAN W32kMouseKeepsSuppression;
    PW32K_INPUT_QUEUE W32kPointerQueue;
    PW32K_INPUT_QUEUE W32kForegroundInput;
    PW32K_INPUT_QUEUE W32kLastForegroundInput;
    UCHAR W32kAsyncKeyState[256];
    POINT W32kCursorPosition;
    BOOLEAN W32kCursorPositionSet;
    RECT W32kCursorClip;
    BOOLEAN W32kCursorClipped;
    RECT W32kCursorLock;
    BOOLEAN W32kCursorLocked;
    ULONG W32kLastInputTime;
    BOOLEAN W32kLastInputMouse;
    USHORT W32kKeyboardIndicators;
    BOOLEAN W32kOneCoreTransformMode;
} W32K_INPUT_SESSION;

W32K_DEFINE_SESSION_PART(W32kInputSession, W32K_INPUT_SESSION, NULL);

#define W32kInputSessionOf() W32K_BASE_SESSION(W32kInputSession, W32K_INPUT_SESSION)
#define W32kSystemCursors (W32kInputSessionOf()->W32kSystemCursors)
#define W32kScreenCursor (W32kInputSessionOf()->W32kScreenCursor)
#define W32kScreenCursorShown (W32kInputSessionOf()->W32kScreenCursorShown)
#define W32kMousePointing (W32kInputSessionOf()->W32kMousePointing)
#define W32kSystemCursorHidden (W32kInputSessionOf()->W32kSystemCursorHidden)
#define W32kCursorVanished (W32kInputSessionOf()->W32kCursorVanished)
#define W32kMouseKeepsSuppression (W32kInputSessionOf()->W32kMouseKeepsSuppression)
#define W32kPointerQueue (W32kInputSessionOf()->W32kPointerQueue)
#define W32kForegroundInput (W32kInputSessionOf()->W32kForegroundInput)
#define W32kLastForegroundInput (W32kInputSessionOf()->W32kLastForegroundInput)
#define W32kAsyncKeyState (W32kInputSessionOf()->W32kAsyncKeyState)
#define W32kCursorPosition (W32kInputSessionOf()->W32kCursorPosition)
#define W32kCursorPositionSet (W32kInputSessionOf()->W32kCursorPositionSet)
#define W32kCursorClip (W32kInputSessionOf()->W32kCursorClip)
#define W32kCursorClipped (W32kInputSessionOf()->W32kCursorClipped)
#define W32kCursorLock (W32kInputSessionOf()->W32kCursorLock)
#define W32kCursorLocked (W32kInputSessionOf()->W32kCursorLocked)
#define W32kLastInputTime (W32kInputSessionOf()->W32kLastInputTime)
#define W32kLastInputMouse (W32kInputSessionOf()->W32kLastInputMouse)
#define W32kKeyboardIndicators (W32kInputSessionOf()->W32kKeyboardIndicators)

#define W32K_LOCK_INDICATORS (KEYBOARD_CAPS_LOCK_ON | KEYBOARD_NUM_LOCK_ON | KEYBOARD_SCROLL_LOCK_ON)

#define W32K_KEY_PRESSED 0x01
#define W32K_KEY_LOCKED 0x02

/* The tick of the last keyboard or mouse event, which GetLastInputInfo reads from KUSER_SHARED_DATA */
VOID
NTAPI
W32kUpdateLastInputTime(
    _In_ BOOLEAN Mouse)
{
    ULARGE_INTEGER Ticks;
    ULONG Tick;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Ticks.QuadPart = SharedUserData->TickCountQuad;
    Tick = (ULONG)((Ticks.QuadPart * SharedUserData->TickCountMultiplier) >> 24);
    W32kLastInputTime = Tick;
    W32kLastInputMouse = Mouse;
    W32kReportConsoleInput();
    /* FIXME: every session writes the one system-wide LastSystemRITEventTickCount */
    RtlSetSystemGlobalData(GlobalDataIdLastSystemRITEventTickCount, &Tick, sizeof(Tick));
}

ULONG
NTAPI
W32kGetLastInputTime(VOID)
{
    ASSERT(W32kIsUserLocked());

    return W32kLastInputTime;
}

BOOLEAN
NTAPI
W32kLastInputWasMouse(VOID)
{
    ASSERT(W32kIsUserLocked());

    return W32kLastInputMouse;
}

PW32K_INPUT_QUEUE
NTAPI
W32kAllocInputQueue(VOID)
{
    PW32K_INPUT_QUEUE Queue;
    ULONG Vk;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Queue = ExAllocatePoolZero(PagedPool, sizeof(*Queue), W32K_TAG_INPUT_QUEUE);
    if (Queue == NULL)
        return NULL;
    Queue->Threads = 1;
    InitializeListHead(&Queue->Messages);
    for (Vk = 0; Vk < RTL_NUMBER_OF(Queue->KeyState); Vk++)
    {
        if (W32kAsyncKeyState[Vk] & W32K_KEY_LOCKED)
            Queue->KeyState[Vk] = W32K_KEY_TOGGLED;
    }
    /* A new queue starts with the lock keys as the keyboard shows them */
    Queue->KeyState[VK_CAPITAL] = 0;
    Queue->KeyState[VK_NUMLOCK] = 0;
    Queue->KeyState[VK_SCROLL] = 0;
    if (W32kKeyboardIndicators & KEYBOARD_CAPS_LOCK_ON)
        Queue->KeyState[VK_CAPITAL] |= W32K_KEY_TOGGLED;
    if (W32kKeyboardIndicators & KEYBOARD_NUM_LOCK_ON)
        Queue->KeyState[VK_NUMLOCK] |= W32K_KEY_TOGGLED;
    if (W32kKeyboardIndicators & KEYBOARD_SCROLL_LOCK_ON)
        Queue->KeyState[VK_SCROLL] |= W32K_KEY_TOGGLED;
    RtlCopyMemory(Queue->KeyStateSync, W32kAsyncKeyState, sizeof(Queue->KeyStateSync));
    Queue->CursorLevel = W32kGetSystemMetric(SM_MOUSEPRESENT) ? 0 : -1;
    Queue->Cursor = W32kSystemCursors[W32kSystemCursorWait];
    if (Queue->Cursor != NULL)
        W32kReferenceUserObject(Queue->Cursor);
    return Queue;
}

/* The cursor stays confined while nothing is in the foreground, until another program takes it */
static
VOID
W32kChangeForegroundInput(
    _In_opt_ PW32K_INPUT_QUEUE Queue)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kForegroundInput = Queue;
    W32kKeyStateChanged();
    if (Queue == NULL || Queue == W32kLastForegroundInput)
        return;
    W32kLastForegroundInput = Queue;
    W32kCursorClipped = FALSE;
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
        W32kChangeForegroundInput(NULL);
    if (W32kLastForegroundInput == Queue)
        W32kLastForegroundInput = NULL;
    if (W32kPointerQueue == Queue)
        W32kPointerQueue = NULL;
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
        W32kChangeForegroundInput(NULL);
    if (W32kLastForegroundInput == Queue)
        W32kLastForegroundInput = NULL;
    if (W32kPointerQueue == Queue)
        W32kPointerQueue = NULL;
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
    W32kKeyStateChanged();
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
    W32kChangeForegroundInput(Queue);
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

    if (W32kSystemCursors[Index] != NULL)
        return FALSE;
    W32kReferenceUserObject(Header);
    W32kSystemCursors[Index] = Header;
    if (Index == W32kSystemCursorArrow && W32kScreenCursor == NULL)
    {
        W32kReferenceUserObject(Header);
        W32kScreenCursor = Header;
        W32kScreenCursorShown = TRUE;
    }
    return TRUE;
}

/* The queue of the window the pointer is over, or of the window capturing it, owns the screen cursor */
VOID
NTAPI
W32kSetPointerQueue(
    _In_opt_ PW32K_INPUT_QUEUE Queue)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue == NULL || Queue->Threads > 0);
    W32kPointerQueue = Queue;
}

PW32K_INPUT_QUEUE
NTAPI
W32kGetPointerQueue(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kPointerQueue;
}

/* Touch and pen input suppress the cursor until the mouse is used again */
VOID
NTAPI
W32kSetCursorSuppressed(
    _In_ BOOLEAN Suppressed)
{
    ASSERT(W32kIsUserLockedExclusive());
    W32kMousePointing = !Suppressed;
}

/* Mouse input ends the vanishing while typing; only a motion ends the touch suppression */
VOID
NTAPI
W32kMouseInputShowsCursor(
    _In_ BOOLEAN Moved)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kCursorVanished = FALSE;
    if (Moved && !W32kMouseKeepsSuppression)
        W32kMousePointing = TRUE;
}

/* FIXME: what mouse input does to the suppression while EnableMouseInputForCursorSuppression turned it off is not measured: it keeps the cursor suppressed */
VOID
NTAPI
W32kEnableMouseForCursorSuppression(
    _In_ BOOLEAN Enable)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kMouseKeepsSuppression = !Enable;
}

/* ShowSystemCursor: one state for the whole session, kept without a count, whatever the show counts of the queues */
BOOLEAN
NTAPI
W32kSetSystemCursorShown(
    _In_ BOOLEAN Shown)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kSystemCursorHidden == !Shown)
        return FALSE;
    W32kSystemCursorHidden = !Shown;
    return TRUE;
}

/* The pointer hidden while the user types, until the mouse moves again */
BOOLEAN
NTAPI
W32kSetCursorVanished(
    _In_ BOOLEAN Vanished)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kCursorVanished == Vanished)
        return FALSE;
    W32kCursorVanished = Vanished;
    return TRUE;
}

/* The screen takes the cursor and show count of the queue that owns the pointer; before any input it keeps the arrow */
BOOLEAN
NTAPI
W32kUpdateScreenCursor(VOID)
{
    PW32K_INPUT_QUEUE Owner = W32kPointerQueue;
    PW32K_USER_OBJECT Previous = W32kScreenCursor;
    PW32K_USER_OBJECT Cursor;
    BOOLEAN Shown;

    ASSERT(W32kIsUserLockedExclusive());

    if (Owner == NULL)
        return FALSE;
    ASSERT(Owner->Threads > 0);
    Cursor = Owner->Cursor;
    Shown = Owner->CursorLevel >= 0 && Cursor != NULL;
    if (Cursor == Previous && Shown == W32kScreenCursorShown)
        return FALSE;
    if (Cursor != NULL)
        W32kReferenceUserObject(Cursor);
    W32kScreenCursor = Cursor;
    W32kScreenCursorShown = Shown;
    if (Previous != NULL)
        W32kDereferenceUserObject(Previous);
    ASSERT(!W32kScreenCursorShown || W32kScreenCursor != NULL);
    return TRUE;
}

/* The cursor the screen draws: NULL while it is hidden, suppressed or vanished while typing */
PVOID
NTAPI
W32kGetDrawnCursor(VOID)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(!W32kScreenCursorShown || W32kScreenCursor != NULL);

    if (!W32kMousePointing || !W32kScreenCursorShown || W32kSystemCursorHidden || W32kCursorVanished)
        return NULL;
    return W32kScreenCursor;
}

VOID
NTAPI
W32kGetCursorState(
    _Out_ PULONG Flags,
    _Out_ PHANDLE Cursor,
    _Out_ PPOINT Position)
{
    ASSERT(W32kIsUserLocked());

    if (!W32kMousePointing)
        *Flags = CURSOR_SUPPRESSED;
    else
        *Flags = W32kScreenCursorShown ? CURSOR_SHOWING : 0;
    /* FIXME: the flags while ShowSystemCursor hides the cursor or typing made it vanish are not measured; they follow the queue */
    *Cursor = W32kScreenCursorShown ? W32kScreenCursor->Handle : NULL;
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
    /* FIXME: how a locked cursor combines with the ClipCursor rectangle is not measured: the lock wins where they do not meet */
    if (W32kCursorLocked && !W32kIntersectRect(Bounds, Bounds, &W32kCursorLock))
        *Bounds = W32kCursorLock;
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
    POINT Shown;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetCursorBounds(&Bounds);
    if (Bounds.right < Bounds.left || Bounds.bottom < Bounds.top)
        return;
    /* In a bound without width the pointer jumps from its left edge to the pixel before it and back */
    Point->x = (Point->x < Bounds.left) ? Bounds.left : min(Point->x, Bounds.right - 1);
    Point->y = (Point->y < Bounds.top) ? Bounds.top : min(Point->y, Bounds.bottom - 1);
    /* FIXME: a clip rectangle that lies between the monitors keeps the pointer where no monitor shows it */
    Shown = *Point;
    W32kMovePointToMonitorLocked(&Shown);
    if (Shown.x >= Bounds.left && Shown.x < max(Bounds.right, Bounds.left + 1) && Shown.y >= Bounds.top &&
        Shown.y < max(Bounds.bottom, Bounds.top + 1))
    {
        *Point = Shown;
    }
}

BOOLEAN
NTAPI
W32kSetCursorPosition(
    _In_ LONG X,
    _In_ LONG Y)
{
    POINT Previous;
    POINT Point = { X, Y };

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetCursorPosition(&Previous);
    W32kClampCursorPosition(&Point);
    W32kCursorPosition = Point;
    W32kCursorPositionSet = TRUE;
    if (Previous.x == Point.x && Previous.y == Point.y)
        return FALSE;
    if (W32kFullCallbacks.PointerMoved != NULL)
        W32kFullCallbacks.PointerMoved(FALSE);
    return TRUE;
}

/* After a display change the clip rectangle and the pointer stay on the screen */
VOID
W32kFitCursorToScreen(VOID)
{
    POINT Position;
    RECT Screen;

    ASSERT(W32kIsUserLockedExclusive());

    W32kGetScreenBounds(&Screen);
    if (W32kCursorClipped && !W32kIntersectRect(&W32kCursorClip, &W32kCursorClip, &Screen))
        W32kCursorClipped = FALSE;
    if (W32kCursorLocked && !W32kIntersectRect(&W32kCursorLock, &W32kCursorLock, &Screen))
        W32kCursorLocked = FALSE;
    W32kGetCursorPosition(&Position);
    W32kSetCursorPosition(Position.x, Position.y);
    if (W32kFullCallbacks.PointerMoved != NULL)
        W32kFullCallbacks.PointerMoved(TRUE);
}

/* LockCursor: a confinement the ClipCursor calls of applications do not lift; NULL ends it */
VOID
NTAPI
W32kLockCursorPosition(
    _In_opt_ const RECT *Rect)
{
    POINT Position;
    RECT Screen;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Rect == NULL || (Rect->left <= Rect->right && Rect->top <= Rect->bottom));

    W32kGetScreenBounds(&Screen);
    if (Rect == NULL || !W32kIntersectRect(&W32kCursorLock, Rect, &Screen))
        W32kCursorLocked = FALSE;
    else
        W32kCursorLocked = TRUE;
    W32kGetCursorPosition(&Position);
    W32kSetCursorPosition(Position.x, Position.y);
}

VOID
W32kEndCursorClip(VOID)
{
    ASSERT(W32kIsUserLockedExclusive());
    W32kCursorClipped = FALSE;
}

BOOL
APIENTRY
NtUserClipCursor(
    _In_opt_ const RECT *UserRect)
{
    POINT Position;
    RECT Screen;
    RECT Rect;
    ULONG Dpi;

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
            W32kSetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
    }

    W32kEnterUserExclusive();
    /* FIXME: the last error of a refused caller stands in until measured */
    if (!W32kHasWindowStationAccess(WINSTA_WRITEATTRIBUTES) || !W32kIsOnInteractiveStation())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Dpi = W32kFullCallbacks.CallerVirtualDpi != NULL ? W32kFullCallbacks.CallerVirtualDpi() : 0;
    if (UserRect != NULL && Dpi != 0)
        W32kDpiRectToPhysical(&Rect, Dpi);
    W32kGetScreenBounds(&Screen);
    if (UserRect != NULL)
    {
        Rect.left = max(Rect.left, Screen.left);
        Rect.top = max(Rect.top, Screen.top);
        Rect.right = min(Rect.right, Screen.right);
        Rect.bottom = min(Rect.bottom, Screen.bottom);
    }
    if (UserRect == NULL || Rect.left > Rect.right || Rect.top > Rect.bottom)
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
    ULONG Dpi;

    PAGED_CODE();

    if (UserRect == NULL)
        return FALSE;
    W32kEnterUserShared();
    /* FIXME: the last error of a refused caller stands in until measured */
    if (!W32kHasWindowStationAccess(WINSTA_READATTRIBUTES))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kGetCursorBounds(&Rect);
    Dpi = W32kFullCallbacks.CallerVirtualDpi != NULL ? W32kFullCallbacks.CallerVirtualDpi() : 0;
    if (Dpi != 0)
        W32kDpiRectToLogical(&Rect, Dpi);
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
    _In_ BOOLEAN Right)
{
    switch (Vk)
    {
        case VK_SHIFT:
            return Right ? VK_RSHIFT : VK_LSHIFT;
        case VK_CONTROL:
            return Right ? VK_RCONTROL : VK_LCONTROL;
        case VK_MENU:
            return Right ? VK_RMENU : VK_LMENU;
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
    W32kKeyStateChanged();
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
    USHORT Indicator;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Specific == 0 || Vk == VK_SHIFT || Vk == VK_CONTROL || Vk == VK_MENU);

    /* A lock key toggles its keyboard light when it goes down, injected keys included */
    Indicator = (Vk == VK_CAPITAL) ? KEYBOARD_CAPS_LOCK_ON : (Vk == VK_NUMLOCK) ? KEYBOARD_NUM_LOCK_ON :
                (Vk == VK_SCROLL) ? KEYBOARD_SCROLL_LOCK_ON : 0;
    if (Down && Indicator != 0 && !(W32kAsyncKeyState[Vk] & W32K_KEY_DOWN))
        W32kSetKeyboardIndicators(W32kKeyboardIndicators ^ Indicator);
    if (Down)
    {
        W32kAsyncKeyState[Vk] |= W32K_KEY_PRESSED;
        if (Specific != 0)
            W32kAsyncKeyState[Specific] |= W32K_KEY_PRESSED;
    }
    W32kUpdateKeyPair(W32kAsyncKeyState, Vk, Specific, Down, W32K_KEY_LOCKED);
}

BOOLEAN
NTAPI
W32kIsAsyncKeyLocked(
    _In_ UCHAR Vk)
{
    ASSERT(W32kIsUserLocked());

    return (W32kAsyncKeyState[Vk] & W32K_KEY_LOCKED) != 0;
}

/* The key of an input mode that ends is up and no longer locked, however often it went down */
VOID
NTAPI
W32kEndKeyMode(
    _Inout_opt_ PW32K_INPUT_QUEUE Queue,
    _In_ UCHAR Vk)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Queue != NULL)
        Queue->KeyState[Vk] = 0;
    else
        W32kAsyncKeyState[Vk] &= ~(W32K_KEY_DOWN | W32K_KEY_LOCKED);
    W32kKeyStateChanged();
}

/* The Caps Lock, Num Lock and Scroll Lock state of the session, as KEYBOARD_*_LOCK_ON flags */
USHORT
NTAPI
W32kGetKeyboardIndicators(VOID)
{
    ASSERT(W32kIsUserLocked());

    return W32kKeyboardIndicators;
}

VOID
NTAPI
W32kSetKeyboardIndicators(
    _In_ USHORT Indicators)
{
    ASSERT(W32kIsUserLockedExclusive());

    Indicators &= W32K_LOCK_INDICATORS;
    if (Indicators == W32kKeyboardIndicators)
        return;
    W32kKeyboardIndicators = Indicators;
    W32kKeyStateChanged();
    if (W32kFullCallbacks.KeyboardIndicatorsChanged != NULL)
        W32kFullCallbacks.KeyboardIndicatorsChanged(Indicators);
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

/* The keys that changed since the last look, for a queue that got no message about them */
VOID
NTAPI
W32kSyncKeyState(
    _Inout_ PW32K_INPUT_QUEUE Queue)
{
    LONG Generation = W32kGetKeyStateGeneration();
    BOOLEAN Toggled;
    ULONG Vk;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Threads > 0);

    if (Generation != 0 && Queue->KeyStateSyncGeneration == Generation)
        return;
    Queue->KeyStateSyncGeneration = Generation;
    for (Vk = 0; Vk < RTL_NUMBER_OF(Queue->KeyState); Vk++)
    {
        if (((W32kAsyncKeyState[Vk] ^ Queue->KeyStateSync[Vk]) & (W32K_KEY_DOWN | W32K_KEY_LOCKED)) == 0)
            continue;
        Queue->KeyStateSync[Vk] = W32kAsyncKeyState[Vk];
        Toggled = (Vk == VK_CAPITAL) ? (W32kKeyboardIndicators & KEYBOARD_CAPS_LOCK_ON) != 0 :
                  (Vk == VK_NUMLOCK) ? (W32kKeyboardIndicators & KEYBOARD_NUM_LOCK_ON) != 0 :
                  (Vk == VK_SCROLL) ? (W32kKeyboardIndicators & KEYBOARD_SCROLL_LOCK_ON) != 0 :
                  (W32kAsyncKeyState[Vk] & W32K_KEY_LOCKED) != 0;
        Queue->KeyState[Vk] = (W32kAsyncKeyState[Vk] & W32K_KEY_DOWN) | (Toggled ? W32K_KEY_TOGGLED : 0);
    }
}

VOID
NTAPI
W32kSetKeyStates(
    _Inout_ PW32K_INPUT_QUEUE Queue,
    _In_reads_(256) const UCHAR *State)
{
    ASSERT(W32kIsUserLockedExclusive());

    RtlCopyMemory(Queue->KeyState, State, sizeof(Queue->KeyState));
    RtlCopyMemory(Queue->KeyStateSync, W32kAsyncKeyState, sizeof(Queue->KeyStateSync));
    W32kKeyStateChanged();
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
W32kGetKeyChange(
    _In_ UCHAR Vk,
    _In_ UCHAR Specific,
    _Out_ PW32K_KEY_CHANGE Change)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Specific == 0 || Specific != Vk);

    Change->Keys[0] = Vk;
    Change->Keys[1] = Specific;
    Change->States[0] = W32kAsyncKeyState[Vk];
    Change->States[1] = W32kAsyncKeyState[Specific];
}

VOID
NTAPI
W32kUpdateKeyStateForMessage(
    _Inout_ PW32K_INPUT_QUEUE Queue,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ UCHAR Specific,
    _In_ const W32K_KEY_CHANGE *Change)
{
    UCHAR Vk = (UCHAR)WParam;
    BOOLEAN Down;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Queue != NULL);
    ASSERT(Queue->Threads > 0);

    /* The queue has followed the keyboard up to this event: W32kSyncKeyState only takes what comes after it */
    for (Index = 0; Index < RTL_NUMBER_OF(Change->Keys); Index++)
    {
        if (Change->Keys[Index] != 0)
            Queue->KeyStateSync[Change->Keys[Index]] = Change->States[Index];
    }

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
    W32kUpdateKeyPair(Queue->KeyState, Vk, Specific, Down, W32K_KEY_TOGGLED);
}

/* FIXME: which callers may switch the session to OneCore input transforms, and what the mode changes, are not measured */
NTSTATUS
APIENTRY
NtEnableOneCoreTransformMode(VOID)
{
    PAGED_CODE();

    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return STATUS_ACCESS_DENIED;
    W32kEnterUserExclusive();
    W32kInputSessionOf()->W32kOneCoreTransformMode = TRUE;
    W32kLeaveUser();
    return STATUS_SUCCESS;
}

/* The answer is the mode itself: TRUE once the session takes OneCore input transforms */
NTSTATUS
APIENTRY
NtIsOneCoreTransformMode(VOID)
{
    BOOLEAN Enabled;

    PAGED_CODE();

    W32kEnterUserShared();
    Enabled = W32kInputSessionOf()->W32kOneCoreTransformMode;
    W32kLeaveUser();
    return (NTSTATUS)Enabled;
}
