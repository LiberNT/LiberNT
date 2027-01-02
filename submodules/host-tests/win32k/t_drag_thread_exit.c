/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies inside the DragObject loop gives back the capture, the cursor and its references
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/dragobj.c"
#include <hostrt.h>
#include "session.h"
#include <setjmp.h>

W32K_DECLARE_SESSION_PART(W32kInputSession);

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kInputSessionPart };

static LONG LockDepth;
static LONG References[4];
static ULONG Sends;
static ULONG CaptureSets;
static BOOLEAN Dying;
static jmp_buf ThreadDeath;
static LONG KeyStateChanges;

static W32K_THREAD Thread;
static W32K_INPUT_QUEUE Input;
static W32K_QUEUE Queue;
static W32K_WINDOW Scope;
static W32K_WINDOW Window;
static W32K_USER_OBJECT OldCursor;
static W32K_USER_OBJECT DragCursor;
static W32K_USER_OBJECT NoCursor;

#define SCOPE_HANDLE ((HWND)(ULONG_PTR)0x10020)
#define WINDOW_HANDLE ((HWND)(ULONG_PTR)0x10024)
#define CURSOR_HANDLE ((HCURSOR)(ULONG_PTR)0x10030)

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
PW32K_INPUT_QUEUE W32kThreadInput(PW32K_THREAD Target) { HOST_CHECK(Target == &Thread); return &Input; }
PW32K_INPUT_QUEUE W32kWindowInput(PW32K_WINDOW Target) { HOST_CHECK(Target == &Window); return &Input; }
BOOLEAN W32kWindowAlive(PW32K_WINDOW Target) { return Target == &Window || Target == &Scope; }
BOOLEAN NTAPI PsIsThreadTerminating(PETHREAD Target) { (VOID)Target; return Dying; }
VOID W32kScreenToClientPoint(PW32K_WINDOW Target, PPOINT Point) { (VOID)Target; (VOID)Point; }
HWND W32kChildWindowFromPointLocked(PW32K_WINDOW Parent, POINT Point, UINT Flags, BOOLEAN Real)
{
    (VOID)Parent; (VOID)Point; (VOID)Flags; (VOID)Real;
    return NULL;
}

PW32K_WINDOW W32kValidateWindow(HWND Handle)
{
    if (Handle == SCOPE_HANDLE)
        return &Scope;
    return Handle == WINDOW_HANDLE ? &Window : NULL;
}

PVOID NTAPI W32kValidateUserHandle(HANDLE Handle, W32K_USER_TYPE Type)
{
    return (Handle == (HANDLE)CURSOR_HANDLE && Type == W32kUserCursor) ? &DragCursor : NULL;
}

VOID W32kSetCursorObjectLocked(PW32K_INPUT_QUEUE Queue, PVOID Cursor)
{
    HOST_CHECK(Queue == &Input);
    Input.Cursor = Cursor;
}

LONG W32kAddCursorLevel(PW32K_QUEUE Target, LONG Change)
{
    HOST_CHECK(Target == &Queue && Queue.Input == &Input);
    return Input.CursorLevel += Change;
}

HWND W32kSetCaptureLocked(PW32K_INPUT_QUEUE Queue, PW32K_WINDOW Target)
{
    HOST_CHECK(Queue == &Input);
    HOST_CHECK_MSG(!Dying, "a dying thread gives up its capture through a call that notifies user mode");
    CaptureSets++;
    W32kSetQueueWindow(&Input.Capture, Target);
    return NULL;
}

INT W32kGetLoopMessage(PW32K_THREAD Target, UINT First, UINT Last, UINT Flags, BOOLEAN Wait, PMSG Message)
{
    HOST_CHECK(Target == &Thread && First == WM_MOUSEFIRST && Last == WM_MOUSELAST && Flags == PM_REMOVE && Wait);
    RtlZeroMemory(Message, sizeof(*Message));
    Message->message = WM_MOUSEMOVE;
    Message->pt.x = 10;
    Message->pt.y = 10;
    return 1;
}

static LONG *ReferencesOf(PVOID Object)
{
    if (Object == &Window)
        return &References[0];
    if (Object == &Scope)
        return &References[1];
    if (Object == &NoCursor)
        return &References[3];
    HOST_CHECK_MSG(Object == &OldCursor, "an unexpected object is referenced");
    return &References[2];
}

VOID NTAPI W32kKeyStateChanged(VOID) { KeyStateChanges++; }

VOID NTAPI W32kReferenceUserObject(PVOID Object) { (*ReferencesOf(Object))++; }

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    LONG *Count = ReferencesOf(Object);

    HOST_CHECK_MSG(*Count > 0, "an object is dereferenced below zero");
    (*Count)--;
}

LRESULT W32kSendMessage(PW32K_WINDOW Target, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam)
{
    (VOID)WParam; (VOID)LParam;
    HOST_CHECK(Target == &Window && Message == W32K_WM_DRAGLOOP && KernelLParam);
    HOST_CHECK_MSG(Input.Capture == (PW32K_USER_OBJECT)&Window, "the drag loop runs without the capture");
    HOST_CHECK(Input.CursorLevel == 1);
    Sends++;
    longjmp(ThreadDeath, 1);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID DragBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    NtUserDragObject(SCOPE_HANDLE, WINDOW_HANDLE, 1, 0, CURSOR_HANDLE);
    HOST_CHECK_MSG(FALSE, "the drag loop returned from a dead thread");
}

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    Input.Threads = 1;
    Queue.Input = &Input;
    Thread.FullState = &Queue;
    InitializeListHead(&Input.Messages);
    Input.Cursor = &OldCursor;
    Scope.Header.Handle = (HANDLE)SCOPE_HANDLE;
    Scope.Thread = &Thread;
    Window.Header.Handle = (HANDLE)WINDOW_HANDLE;
    Window.Thread = &Thread;

    W32kEnterUserExclusive();
    HOST_CHECK(W32kInstallSystemCursor(W32kSystemCursorNo, &NoCursor));
    W32kLeaveUser();

    if (!setjmp(ThreadDeath))
        DragBelowPad();
    HOST_CHECK(Sends == 1);
    HOST_CHECK(CaptureSets == 1);
    HOST_CHECK_MSG(KeyStateChanges != 0, "the threads keep cached key states over a change of the capture");

    Dying = TRUE;
    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(Input.Capture == NULL, "a thread that dies in the drag loop keeps the capture of its input queue");
    HOST_CHECK_MSG(Input.CursorLevel == 0, "a thread that dies in the drag loop leaves the cursor level at %ld", (long)Input.CursorLevel);
    HOST_CHECK_MSG(Input.Cursor == &OldCursor, "a thread that dies in the drag loop leaves the drag cursor on its input queue");
    HOST_CHECK(Input.Locks == 0);
    HOST_CHECK_MSG(References[2] == 0, "a thread that dies in the drag loop keeps %ld references to the cursor it replaced",
                   (long)References[2]);
    HOST_CHECK(References[0] == 0 && References[1] == 0);
    HOST_CHECK_MSG(References[3] == 1, "the system keeps %ld references to its drag cursor", (long)References[3]);
    return HOST_CHECK_DONE();
}
