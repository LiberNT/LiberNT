/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies in the HCBT_CREATEWND hook of a window it creates frees the packed CREATESTRUCT
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/window.c"
#include <hostrt.h>
#include "unscaled.h"
#include <setjmp.h>

static LONG LockDepth;
static ULONG BufferFrees;
static ULONG HookCalls;
static BOOLEAN DieInHook;
static jmp_buf ThreadDeath;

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
BOOLEAN W32kIsHooked(INT Id) { return Id == WH_CBT; }

SIZE_T W32kPackedSize(UINT Message, WPARAM WParam, LPARAM LParam, PSIZE_T ReplySize)
{
    (VOID)WParam; (VOID)LParam;
    HOST_CHECK(Message == WM_CREATE);
    *ReplySize = sizeof(CREATESTRUCTW);
    return sizeof(CREATESTRUCTW) + 64;
}

VOID W32kPack(PUCHAR Buffer, SIZE_T Size, UINT Message, WPARAM WParam, LPARAM LParam)
{
    (VOID)WParam;
    HOST_CHECK(Message == WM_CREATE && Size >= sizeof(CREATESTRUCTW));
    RtlCopyMemory(Buffer, (PVOID)LParam, sizeof(CREATESTRUCTW));
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_HOOK)
        BufferFrees++;
    ExFreePool(P);
}

LRESULT W32kCallHooks(INT Id, INT Code, WPARAM WParam, LPARAM LParam, PVOID Data, ULONG Size, PVOID Reply, ULONG ReplySize)
{
    CREATESTRUCTW *Answer = Reply;

    (VOID)LParam;
    HOST_CHECK(Id == WH_CBT && Code == HCBT_CREATEWND && WParam == (WPARAM)Window.Header.Handle);
    HOST_CHECK(Data != NULL && Size == sizeof(CREATESTRUCTW) + 64);
    HOST_CHECK(Answer != NULL && ReplySize == sizeof(CREATESTRUCTW));
    HookCalls++;
    if (DieInHook)
    {
        DieInHook = FALSE;
        longjmp(ThreadDeath, 1);
    }
    Answer->cx = 150;
    return 0;
}

static VOID TestReturningHook(VOID)
{
    CREATESTRUCTW Create;

    RtlZeroMemory(&Create, sizeof(Create));
    Create.cx = 100;
    W32kEnterUserExclusive();
    HOST_CHECK(W32kCbtCreateAllowed(&Window, &Create));
    W32kLeaveUser();
    HOST_CHECK(Create.cx == 150);
    HOST_CHECK(HookCalls == 1);
    HOST_CHECK(BufferFrees == 1);
    HOST_CHECK(Thread.PoolLocks == NULL);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID CreateBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];
    CREATESTRUCTW Create;

    Pad[0] = 0;
    RtlZeroMemory(&Create, sizeof(Create));
    W32kCbtCreateAllowed(&Window, &Create);
    HOST_CHECK_MSG(FALSE, "the CBT hook returned from a dead thread");
}

static VOID TestThreadDeathInHook(VOID)
{
    HookCalls = 0;
    BufferFrees = 0;
    DieInHook = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        CreateBelowPad();
    HOST_CHECK(!DieInHook);
    HOST_CHECK(HookCalls == 1);
    HOST_CHECK(BufferFrees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(BufferFrees == 1, "a thread that dies in the HCBT_CREATEWND hook leaks the packed CREATESTRUCT");
}

int main(void)
{
    Window.Header.Handle = (HANDLE)(ULONG_PTR)0x10020;
    Window.Thread = &Thread;

    TestReturningHook();
    TestThreadDeathInHook();
    return HOST_CHECK_DONE();
}
