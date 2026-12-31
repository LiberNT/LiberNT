/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies in a window procedure during a broadcast send frees the snapshot of the top-level windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/message.c"
#include <hostrt.h>
#include "unscaled.h"
#include <setjmp.h>

static LONG LockDepth;
static LONG References;
static ULONG SnapshotFrees;
static ULONG Calls;
static BOOLEAN DieInWindowProc;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_DESKTOP Desktop;
static W32K_WINDOW DesktopWindow;
static W32K_WINDOW Window;

#define WINDOW_HANDLE ((HWND)(ULONG_PTR)0x10020)

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
PW32K_WINDOW W32kGetDesktopWindow(PW32K_DESKTOP Target) { HOST_CHECK(Target == &Desktop); return &DesktopWindow; }
PW32K_WINDOW W32kValidateWindow(HWND Handle) { return Handle == WINDOW_HANDLE ? &Window : NULL; }
PVOID NTAPI PsGetCurrentThreadTeb(VOID) { return NULL; }
BOOLEAN W32kIsHooked(INT Id) { (VOID)Id; return FALSE; }

VOID W32kCallWndProcHooks(INT Id, PW32K_WINDOW Target, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN KernelLParam,
                          BOOLEAN OtherThread, LRESULT Result)
{
    (VOID)Id; (VOID)Target; (VOID)Message; (VOID)WParam; (VOID)LParam; (VOID)KernelLParam; (VOID)OtherThread; (VOID)Result;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Window);
    References++;
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Window);
    HOST_CHECK_MSG(References > 0, "the window is dereferenced below zero");
    References--;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_MESSAGE)
        SnapshotFrees++;
    ExFreePool(P);
}

LRESULT W32kCallWindowProc(PW32K_WINDOW Target, UINT Message, WPARAM WParam, LPARAM LParam, BOOLEAN Ansi, BOOLEAN KernelLParam,
                           ULONG Mapping)
{
    (VOID)WParam; (VOID)LParam; (VOID)Ansi; (VOID)Mapping;
    HOST_CHECK(Target == &Window && Message == WM_SETTINGCHANGE && KernelLParam);
    Calls++;
    if (DieInWindowProc)
    {
        DieInWindowProc = FALSE;
        longjmp(ThreadDeath, 1);
    }
    return 0;
}

static VOID Broadcast(VOID)
{
    W32K_SEND_REQUEST Request;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Kind = W32kSentSync;
    Request.KernelLParam = TRUE;
    W32kBroadcastSend(&Desktop, WM_SETTINGCHANGE, 0, 0, &Request);
}

static VOID TestReturningBroadcast(VOID)
{
    W32kEnterUserExclusive();
    Broadcast();
    W32kLeaveUser();
    HOST_CHECK(Calls == 1);
    HOST_CHECK(SnapshotFrees == 1);
    HOST_CHECK(References == 0);
    HOST_CHECK(Thread.PoolLocks == NULL);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID BroadcastBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    Broadcast();
    HOST_CHECK_MSG(FALSE, "the broadcast returned from a dead thread");
}

static VOID TestThreadDeathInBroadcast(VOID)
{
    Calls = 0;
    SnapshotFrees = 0;
    DieInWindowProc = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        BroadcastBelowPad();
    HOST_CHECK(!DieInWindowProc);
    HOST_CHECK(Calls == 1);
    HOST_CHECK(SnapshotFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(SnapshotFrees == 1, "a thread that dies in a window procedure during a broadcast leaks the window snapshot");
    HOST_CHECK(References == 0);
}

int main(void)
{
    Desktop.FullState = &Desktop;
    Thread.Desktop = &Desktop;
    InitializeListHead(&DesktopWindow.Children);
    Window.Header.Handle = (HANDLE)WINDOW_HANDLE;
    Window.Thread = &Thread;
    Window.Style = WS_POPUP;
    InsertTailList(&DesktopWindow.Children, &Window.SiblingLink);

    TestReturningBroadcast();
    TestThreadDeathInBroadcast();
    return HOST_CHECK_DONE();
}
