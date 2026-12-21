/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies inside a WH_CALLWNDPROC hook frees the buffers and ends the hook call when it is cleaned up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/hook.c"
#include <hostrt.h>
#include "session.h"
#include <setjmp.h>

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kHookSessionPart };

static LONG LockDepth;
static LONG References;
static ULONG HookFrees;
static ULONG Callbacks;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_QUEUE Queue;
static W32K_THREAD Thread;
static W32K_WINDOW Window;
static W32K_HOOK Hook;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
NTSTATUS W32kEnsureThreadState(PW32K_THREAD Target) { HOST_CHECK(Target == &Thread); return STATUS_SUCCESS; }
VOID W32kFreePlacedData(PVOID Placed, PW32K_POOL_LOCK Lock) { (VOID)Lock; HOST_CHECK(Placed == NULL); }
HANDLE NTAPI PsGetThreadId(PETHREAD Target) { (VOID)Target; return (HANDLE)(ULONG_PTR)0x44; }
HANDLE NTAPI PsGetThreadProcessId(PETHREAD Target) { (VOID)Target; return (HANDLE)(ULONG_PTR)0x40; }

VOID NTAPI W32kReferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Hook);
    References++;
}

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    HOST_CHECK(Object == &Hook);
    HOST_CHECK_MSG(References > 0, "the hook is dereferenced below zero");
    References--;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_HOOK)
        HookFrees++;
    ExFreePool(P);
}

NTSTATUS
W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    HOST_CHECK(Callback == W32kCallbackWindowsHook);
    HOST_CHECK(Arguments != NULL && Length >= sizeof(W32K_HOOK_PARAMS));
    Callbacks++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        longjmp(ThreadDeath, 1);
    }
    if (Result != NULL)
        *Result = NULL;
    if (ResultLength != NULL)
        *ResultLength = 0;
    return STATUS_SUCCESS;
}

static VOID Setup(VOID)
{
    ULONG Index;

    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    for (Index = 0; Index < W32K_HOOK_COUNT; Index++)
        InitializeListHead(&W32kHookLists[Index]);
    InitializeListHead(&W32kEndedTargetHooks);
    Thread.FullState = &Queue;
    Window.Header.Handle = (HANDLE)(ULONG_PTR)0x10020;
    Window.Thread = &Thread;
    Hook.Header.Handle = (HANDLE)(ULONG_PTR)0x10030;
    Hook.Id = WH_CALLWNDPROC;
    Hook.Proc = 0x1000;
    Hook.Thread = &Thread;
    Hook.Target = &Thread;
    InsertTailList(W32K_HOOK_LIST(WH_CALLWNDPROC), &Hook.Link);
}

static VOID TestReturningHook(VOID)
{
    HookFrees = 0;
    W32kEnterUserExclusive();
    W32kCallWndProcHooks(WH_CALLWNDPROC, &Window, WM_USER, 1, 2, FALSE, FALSE, 0);
    W32kLeaveUser();
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK_MSG(HookFrees == 2, "a returning hook call frees %lu buffers", (unsigned long)HookFrees);
    HOST_CHECK(Thread.PoolLocks == NULL);
    HOST_CHECK(References == 0);
    HOST_CHECK(Hook.Calls == 0);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID CallBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kCallWndProcHooks(WH_CALLWNDPROC, &Window, WM_USER, 3, 4, FALSE, FALSE, 0);
    HOST_CHECK_MSG(FALSE, "the hook call returned from a dead thread");
}

static VOID TestThreadDeathInHook(VOID)
{
    HookFrees = 0;
    Callbacks = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        CallBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK_MSG(HookFrees == 0, "a buffer of the dead hook call is freed before the thread cleanup");

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.PoolLocks == NULL, "the thread cleanup leaves pool locks behind");
    HOST_CHECK_MSG(HookFrees == 2, "a thread that dies in a WH_CALLWNDPROC hook frees %lu of the 2 buffers of the call",
                   (unsigned long)HookFrees);
    HOST_CHECK_MSG(Hook.Calls == 0, "a thread that dies in a hook leaves the hook in %ld calls", (long)Hook.Calls);
    HOST_CHECK_MSG(References == 0, "a thread that dies in a hook keeps %ld hook references", (long)References);
}

int main(void)
{
    Setup();
    TestReturningHook();
    TestThreadDeathInHook();
    return HOST_CHECK_DONE();
}
