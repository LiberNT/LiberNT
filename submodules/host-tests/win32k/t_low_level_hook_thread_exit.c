/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies in the next hook of an unanswered low-level hook releases the low-level hook
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/hook.c"
#include <hostrt.h>
#include "session.h"
#include <setjmp.h>

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kHookSessionPart };

static LONG LockDepth;
static LONG RemoteReferences;
static LONG LocalReferences;
static ULONG Requests;
static ULONG Callbacks;
static jmp_buf ThreadDeath;

static W32K_QUEUE Queue;
static W32K_QUEUE OtherQueue;
static W32K_THREAD Thread;
static W32K_THREAD OtherThread;
static W32K_HOOK RemoteHook;
static W32K_HOOK LocalHook;

#define TEST_DESKTOP ((PW32K_DESKTOP)(ULONG_PTR)0x10010)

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
ULONG NTAPI W32kGetLowLevelHooksTimeout(VOID) { return 300; }
HANDLE NTAPI PsGetThreadId(PETHREAD Target) { (VOID)Target; return (HANDLE)(ULONG_PTR)0x44; }
HANDLE NTAPI PsGetThreadProcessId(PETHREAD Target) { (VOID)Target; return (HANDLE)(ULONG_PTR)0x40; }

static LONG *ReferencesOf(PVOID Object)
{
    if (Object == &RemoteHook)
        return &RemoteReferences;
    HOST_CHECK_MSG(Object == &LocalHook, "an unexpected object is referenced");
    return &LocalReferences;
}

VOID NTAPI W32kReferenceUserObject(PVOID Object) { (*ReferencesOf(Object))++; }

VOID NTAPI W32kDereferenceUserObject(PVOID Object)
{
    LONG *Count = ReferencesOf(Object);

    HOST_CHECK_MSG(*Count > 0, "a hook is dereferenced below zero");
    (*Count)--;
}

NTSTATUS
W32kSendHookRequest(PW32K_QUEUE Receiver, PVOID Hook, INT Code, WPARAM WParam, LPARAM LParam, PVOID Data, ULONG Size,
                    ULONG Timeout, LRESULT *Result)
{
    (VOID)Code; (VOID)WParam; (VOID)LParam; (VOID)Data; (VOID)Size; (VOID)Timeout;
    HOST_CHECK(Receiver == &OtherQueue && Hook == &RemoteHook);
    Requests++;
    *Result = 0;
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS
W32kCallClient(W32K_CALLBACK Callback, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    PW32K_HOOK_PARAMS Params = Arguments;

    (VOID)Result; (VOID)ResultLength;
    HOST_CHECK(Callback == W32kCallbackWindowsHook);
    HOST_CHECK(Params != NULL && Length >= sizeof(W32K_HOOK_PARAMS));
    HOST_CHECK(Params->Handle == LocalHook.Header.Handle);
    Callbacks++;
    longjmp(ThreadDeath, 1);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID CallBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];
    MSLLHOOKSTRUCT Mouse;

    Pad[0] = 0;
    RtlZeroMemory(&Mouse, sizeof(Mouse));
    W32kCallHooks(WH_MOUSE_LL, HC_ACTION, WM_MOUSEMOVE, 0, &Mouse, sizeof(Mouse), NULL, 0);
    HOST_CHECK_MSG(FALSE, "the hook call returned from a dead thread");
}

static VOID InitHook(PW32K_HOOK Hook, ULONG_PTR Handle, PW32K_THREAD Owner)
{
    Hook->Header.Handle = (HANDLE)Handle;
    Hook->Id = WH_MOUSE_LL;
    Hook->Proc = 0x1000;
    Hook->Global = TRUE;
    Hook->Desktop = TEST_DESKTOP;
    Hook->Thread = Owner;
    InsertTailList(W32K_HOOK_LIST(WH_MOUSE_LL), &Hook->Link);
}

int main(void)
{
    ULONG Index;

    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    for (Index = 0; Index < W32K_HOOK_COUNT; Index++)
        InitializeListHead(&W32kHookLists[Index]);
    InitializeListHead(&W32kEndedTargetHooks);
    Thread.FullState = &Queue;
    Thread.Desktop = TEST_DESKTOP;
    OtherThread.FullState = &OtherQueue;
    OtherThread.Desktop = TEST_DESKTOP;
    InitHook(&RemoteHook, 0x10030, &OtherThread);
    InitHook(&LocalHook, 0x10034, &Thread);

    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        CallBelowPad();
    HOST_CHECK(Requests == 1);
    HOST_CHECK(Callbacks == 1);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.ThreadLocks == NULL && Thread.PoolLocks == NULL, "the thread cleanup leaves locks behind");
    HOST_CHECK_MSG(RemoteReferences == 0, "a thread that dies in the hook after an unanswered low-level hook keeps %ld references to it",
                   (long)RemoteReferences);
    HOST_CHECK(LocalReferences == 0);
    HOST_CHECK(LocalHook.Calls == 0);
    return HOST_CHECK_DONE();
}
