/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies inside a window procedure frees the buffer and the placed data of the call when it is cleaned up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/callback.c"
#include <hostrt.h>
#include <setjmp.h>
#include <stdlib.h>

static LONG LockDepth;
static LONG References;
static ULONG CallbackFrees;
static ULONG Callbacks;
static ULONG PlacedFrees;
static PVOID PlacedBase;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_QUEUE Queue;
static W32K_THREAD Thread;
static W32K_WINDOW Window;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return NULL; }
ULONG W32kWindowDpiContext(PW32K_WINDOW Target) { (VOID)Target; return 0; }
BOOLEAN NTAPI PsIsSystemThread(PETHREAD Target) { (VOID)Target; return FALSE; }

ULONG NTAPI W32kLeaveUserForCallout(VOID)
{
    ULONG Depth = (ULONG)LockDepth;

    LockDepth = 0;
    return Depth;
}

VOID NTAPI W32kEnterUserAfterCallout(ULONG Depth) { LockDepth = (LONG)Depth; }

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
    if (Tag == W32K_TAG_CALLBACK)
        CallbackFrees++;
    ExFreePool(P);
}

NTSTATUS
NTAPI
ZwAllocateVirtualMemory(HANDLE Process, PVOID *Base, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type, ULONG Protect)
{
    HOST_CHECK(Process == NtCurrentProcess());
    HOST_CHECK(*Base == NULL && ZeroBits == 0);
    HOST_CHECK(Type == (MEM_COMMIT | MEM_RESERVE) && Protect == PAGE_READWRITE);
    HOST_CHECK_MSG(PlacedBase == NULL, "a second block is placed in the process");
    PlacedBase = malloc(*Size);
    HOST_CHECK(PlacedBase != NULL);
    *Base = PlacedBase;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ZwFreeVirtualMemory(HANDLE Process, PVOID *Base, PSIZE_T Size, ULONG Type)
{
    HOST_CHECK(Process == NtCurrentProcess());
    HOST_CHECK(*Size == 0 && Type == MEM_RELEASE);
    HOST_CHECK_MSG(*Base == PlacedBase && PlacedBase != NULL, "a block that was not placed is freed");
    free(PlacedBase);
    PlacedBase = NULL;
    PlacedFrees++;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KeUserModeCallback(ULONG FunctionID, PVOID InputBuffer, ULONG InputLength, PVOID *OutputBuffer, PULONG OutputLength)
{
    HOST_CHECK(FunctionID == W32kCallbackWinProc);
    HOST_CHECK(InputBuffer != NULL && InputLength >= sizeof(W32K_WIN_PROC_PARAMS));
    HOST_CHECK_MSG(LockDepth == 0, "the window procedure is called with the user lock held");
    Callbacks++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        longjmp(ThreadDeath, 1);
    }
    *OutputBuffer = NULL;
    *OutputLength = 0;
    return STATUS_SUCCESS;
}

static VOID Setup(VOID)
{
    Thread.FullState = &Queue;
    Window.Header.Handle = (HANDLE)(ULONG_PTR)0x10020;
    Window.Thread = &Thread;
    Window.ProcIndex = W32K_NO_CLIENT_PROC;
    Window.WindowProc = 0x1000;
    Window.Flags = W32K_WINDOW_UNICODE;
}

static VOID TestReturningCall(VOID)
{
    CallbackFrees = 0;
    W32kEnterUserExclusive();
    W32kCallWindowProc(&Window, WM_USER, 1, 2, FALSE, FALSE, 0);
    W32kLeaveUser();
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK_MSG(CallbackFrees == 1, "a returning window procedure call frees %lu buffers", (unsigned long)CallbackFrees);
    HOST_CHECK(Thread.ThreadLocks == NULL);
    HOST_CHECK(References == 0);
    HOST_CHECK(Queue.RecursionCount == 0);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID CallBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kCallWindowProc(&Window, WM_USER, 3, 4, FALSE, FALSE, 0);
    HOST_CHECK_MSG(FALSE, "the window procedure call returned from a dead thread");
}

static VOID TestThreadDeathInCallback(VOID)
{
    CallbackFrees = 0;
    Callbacks = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        CallBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK_MSG(CallbackFrees == 0, "the buffer of the dead call is freed before the thread cleanup");

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL, "the thread cleanup leaves thread locks behind");
    HOST_CHECK_MSG(References == 0, "a thread that dies in its window procedure keeps %ld window references",
                   (long)References);
    HOST_CHECK_MSG(CallbackFrees == 1, "a thread that dies in its window procedure leaks the buffer of the call");
}

static UCHAR CopyBytes[W32K_INLINE_COPYDATA + 64];

static DECLSPEC_NOINLINE VOID CopyDataBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];
    COPYDATASTRUCT CopyData;

    Pad[0] = 0;
    CopyData.dwData = 7;
    CopyData.cbData = sizeof(CopyBytes);
    CopyData.lpData = CopyBytes;
    W32kCallWindowProc(&Window, WM_COPYDATA, 0, (LPARAM)&CopyData, FALSE, TRUE, 0);
    HOST_CHECK_MSG(FALSE, "the WM_COPYDATA call returned from a dead thread");
}

static VOID TestThreadDeathInCopyData(VOID)
{
    CallbackFrees = 0;
    Callbacks = 0;
    PlacedFrees = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        CopyDataBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK_MSG(PlacedBase != NULL, "WM_COPYDATA above the inline size placed nothing in the process");
    HOST_CHECK(PlacedFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.PoolLocks == NULL, "the thread cleanup leaves pool locks behind");
    HOST_CHECK(CallbackFrees == 1);
    HOST_CHECK_MSG(PlacedFrees == 1, "a thread that dies in its window procedure leaves the WM_COPYDATA data in the process");
    HOST_CHECK(References == 0);
}

int main(void)
{
    Setup();
    TestReturningCall();
    TestThreadDeathInCallback();
    TestThreadDeathInCopyData();
    HOST_CHECK(LockDepth == 0);
    return HOST_CHECK_DONE();
}
