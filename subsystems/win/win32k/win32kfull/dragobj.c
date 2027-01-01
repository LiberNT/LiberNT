/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The object drag loop of DragObject
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* TODO: a 32-bit receiver of the drag messages gets the 64-bit DROPSTRUCT layout */

static
BOOLEAN
W32kDragQueryTarget(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDROPSTRUCT Drop)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Child;
    POINT Screen;
    POINT Point;
    HWND Handle;
    BOOLEAN Result;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Drop != NULL);

    if (!W32kWindowAlive(Window) || (Window->Style & WS_DISABLED))
        return FALSE;

    Screen = Drop->ptDrop;
    Point = Screen;
    W32kScreenToClientPoint(Window, &Point);
    Handle = W32kChildWindowFromPointLocked(Window, Point, CWP_SKIPINVISIBLE, FALSE);
    if (Handle == NULL)
        return FALSE;
    Child = W32kValidateWindow(Handle);
    if (Child == NULL)
        return FALSE;

    W32kThreadLock(Window, &Lock);
    if (Child != Window)
    {
        if (W32kDragQueryTarget(Child, Drop))
        {
            W32kThreadUnlock(&Lock);
            return TRUE;
        }
        ASSERT(Drop->ptDrop.x == Screen.x);
        ASSERT(Drop->ptDrop.y == Screen.y);
    }
    if (!W32kWindowAlive(Window))
    {
        W32kThreadUnlock(&Lock);
        return FALSE;
    }

    /* The target is asked with the point in its client coordinates, which the hit test kept inside its client area; a refusal puts the screen point back */
    Drop->ptDrop = Point;
    Drop->hwndSink = W32kWindowHandle(Window);
    Result = W32kSendMessage(Window, W32K_WM_QUERYDROPOBJECT, FALSE, (LPARAM)Drop, TRUE) != 0;
    if (!Result)
        Drop->ptDrop = Screen;
    W32kThreadUnlock(&Lock);
    return Result;
}

typedef struct _W32K_DRAG_STATE
{
    PW32K_QUEUE Queue;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Window;
    PW32K_USER_OBJECT Previous;
} W32K_DRAG_STATE, *PW32K_DRAG_STATE;

/* A queue the thread left while a message was sent belongs to the threads still on it */
static
VOID
NTAPI
W32kEndDrag(
    _In_ PVOID Object)
{
    PW32K_DRAG_STATE State = Object;
    PW32K_INPUT_QUEUE Input = State->Input;
    PW32K_USER_OBJECT Previous = State->Previous;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Input != NULL);

    W32kAddCursorLevel(State->Queue, -1);
    if (Input->Threads > 0)
    {
        if ((PW32K_WINDOW)Input->Capture == State->Window)
        {
            /* A dying thread gives up the capture without calling user mode */
            if (PsIsThreadTerminating(PsGetCurrentThread()))
                W32kSetQueueWindow(&Input->Capture, NULL);
            else
                W32kSetCaptureLocked(Input, NULL);
        }
        W32kSetCursorObjectLocked(Input, Previous != NULL && !(Previous->Flags & W32K_USER_OBJECT_DESTROYED) ? Previous : NULL);
    }
    if (Previous != NULL)
        W32kDereferenceUserObject(Previous);
}

static
VOID
W32kDragSetTarget(
    _Inout_ PW32K_WINDOW *Target,
    _Inout_ PW32K_THREAD_LOCK TargetLock,
    _In_opt_ PW32K_WINDOW Sink)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (*Target != NULL)
        W32kThreadUnlock(TargetLock);
    *Target = Sink;
    if (Sink != NULL)
        W32kThreadLock(Sink, TargetLock);
}

DWORD
APIENTRY
NtUserDragObject(
    _In_ HWND Parent,
    _In_ HWND Handle,
    _In_ UINT Format,
    _In_ ULONG_PTR Data,
    _In_opt_ HCURSOR Cursor)
{
    W32K_POOL_LOCK InputLock;
    W32K_POOL_LOCK DragLock;
    W32K_DRAG_STATE DragState;
    W32K_THREAD_LOCK ScopeLock;
    W32K_THREAD_LOCK WindowLock;
    W32K_THREAD_LOCK TargetLock;
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Scope;
    PW32K_WINDOW Window;
    PW32K_WINDOW Target = NULL;
    PW32K_WINDOW Sink;
    PW32K_USER_OBJECT Previous;
    PVOID Current;
    DROPSTRUCT Drop;
    DROPSTRUCT Last;
    BOOLEAN Droppable = FALSE;
    BOOLEAN Released = FALSE;
    DWORD Result = 0;
    MSG Message;

    PAGED_CODE();

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Input = W32kThreadInput(W32Thread);
    Scope = W32kValidateWindow(Parent);
    Window = W32kValidateWindow(Handle);
    if (Scope == NULL || Window == NULL || Input == NULL)
    {
        W32kLeaveUser();
        if (Scope == NULL || Window == NULL)
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    if (W32kGetSystemCursor(W32kSystemCursorNo) == NULL || W32kWindowInput(Window) != Input)
    {
        W32kLeaveUser();
        return 0;
    }

    RtlZeroMemory(&Drop, sizeof(Drop));
    Drop.hwndSource = Handle;
    Drop.wFmt = Format;
    Drop.dwData = Data;

    W32kLockInputQueue(Input, &InputLock);
    W32kThreadLock(Scope, &ScopeLock);
    W32kThreadLock(Window, &WindowLock);
    Previous = Input->Cursor;
    if (Previous != NULL)
        W32kReferenceUserObject(Previous);
    Current = W32kValidateUserHandle(Cursor, W32kUserCursor);
    if (Current != NULL)
        W32kSetCursorObjectLocked(Input, Current);
    W32kSetCaptureLocked(Input, Window);
    DragState.Queue = W32kThreadQueue(W32Thread);
    W32kAddCursorLevel(DragState.Queue, 1);
    DragState.Input = Input;
    DragState.Window = Window;
    DragState.Previous = Previous;
    W32kPushReleaseLock(&DragState, W32kEndDrag, &DragLock);

    while (W32kWindowAlive(Window) && W32kWindowAlive(Scope))
    {
        if (W32kGetLoopMessage(W32Thread, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE, TRUE, &Message) <= 0)
            break;
        if (!W32kWindowAlive(Window) || !W32kWindowAlive(Scope) || W32kThreadInput(W32Thread) != Input)
            break;

        Last = Drop;
        Drop.ptDrop = Message.pt;
        Droppable = W32kDragQueryTarget(Scope, &Drop);
        if (!Droppable)
            Drop.hwndSink = NULL;
        Current = Droppable ? W32kValidateUserHandle(Cursor, W32kUserCursor) : W32kGetSystemCursor(W32kSystemCursorNo);
        if (Current != NULL)
            W32kSetCursorObjectLocked(Input, Current);
        if (!W32kWindowAlive(Window) || W32kThreadInput(W32Thread) != Input)
            break;
        W32kSendMessage(Window, W32K_WM_DRAGLOOP, Droppable, (LPARAM)&Drop, TRUE);

        Sink = W32kValidateWindow(Drop.hwndSink);
        if (Target != Sink)
        {
            if (W32kWindowAlive(Target))
                W32kSendMessage(Target, W32K_WM_DRAGSELECT, FALSE, (LPARAM)&Last, TRUE);
            Sink = W32kValidateWindow(Drop.hwndSink);
            W32kDragSetTarget(&Target, &TargetLock, Sink);
            if (Target != NULL)
                W32kSendMessage(Target, W32K_WM_DRAGSELECT, TRUE, (LPARAM)&Drop, TRUE);
        }
        else if (W32kWindowAlive(Target))
        {
            W32kSendMessage(Target, W32K_WM_DRAGMOVE, 0, (LPARAM)&Drop, TRUE);
        }

        if (Message.message == WM_LBUTTONUP || Message.message == WM_NCLBUTTONUP)
        {
            Released = TRUE;
            break;
        }
    }

    W32kPopAndFreePoolLock(&DragLock);

    /* The object is dropped only on a target that accepted it when the button went up */
    if (Released && Droppable)
    {
        Sink = W32kValidateWindow(Drop.hwndSink);
        if (Sink != Target)
            W32kDragSetTarget(&Target, &TargetLock, Sink);
        if (Target != NULL)
            Result = (DWORD)W32kSendMessage(Target, W32K_WM_DROPOBJECT, (WPARAM)Handle, (LPARAM)&Drop, TRUE);
    }

    if (Target != NULL)
        W32kThreadUnlock(&TargetLock);
    W32kThreadUnlock(&WindowLock);
    W32kThreadUnlock(&ScopeLock);
    W32kUnlockInputQueue(&InputLock);
    W32kLeaveUser();
    return Result;
}
