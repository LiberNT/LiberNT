/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies inside a WinEvent procedure ends the call when it is cleaned up
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/winevent.c"
#include <hostrt.h>
#include "session.h"
#include <setjmp.h>

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kWinEventSessionPart };

static LONG LockDepth;
static LONG References;
static ULONG HookFrees;
static ULONG Callbacks;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_DESKTOP Desktop;
static W32K_PROCESS Process;
static W32K_THREAD Thread;
static W32K_WIN_EVENT_HOOK Hook;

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
ULONG W32kGetTickCount(VOID) { return 1000; }
DWORD W32kThreadId(PW32K_THREAD Target) { HOST_CHECK(Target == &Thread); return 0x44; }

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
    HOST_CHECK(Callback == W32kCallbackWinEventHook);
    HOST_CHECK(Arguments != NULL && Length > FIELD_OFFSET(W32K_WIN_EVENT_PARAMS, Module));
    Callbacks++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        W32kUnlinkWinEventHook(&Hook);
        longjmp(ThreadDeath, 1);
    }
    if (Result != NULL)
        *Result = NULL;
    if (ResultLength != NULL)
        *ResultLength = 0;
    return STATUS_SUCCESS;
}

static VOID LinkHook(VOID)
{
    InitializeListHead(&W32kWinEventHooks);
    RtlZeroMemory(&Hook, sizeof(Hook));
    Hook.Header.Handle = (HANDLE)(ULONG_PTR)0x10040;
    Hook.EventMin = EVENT_SYSTEM_FOREGROUND;
    Hook.EventMax = EVENT_SYSTEM_FOREGROUND;
    Hook.Flags = WINEVENT_INCONTEXT;
    Hook.Proc = 0x2000;
    Hook.Thread = &Thread;
    Hook.Desktop = &Desktop;
    InsertTailList(&W32kWinEventHooks, &Hook.Link);
}

static VOID Setup(VOID)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    Thread.Process = &Process;
    Thread.Desktop = &Desktop;
}

static VOID TestReturningCall(VOID)
{
    LinkHook();
    HookFrees = 0;
    Callbacks = 0;
    W32kEnterUserExclusive();
    W32kNotifyWinEvent(EVENT_SYSTEM_FOREGROUND, NULL, OBJID_WINDOW, CHILDID_SELF);
    W32kLeaveUser();
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK(HookFrees == 1);
    HOST_CHECK(Thread.PoolLocks == NULL);
    HOST_CHECK(Hook.Calls == 0);
    HOST_CHECK(References == 0);
}

static VOID CleanupDeadThread(VOID)
{
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK_MSG(HookFrees == 0, "the parameters of the dead call are freed before the thread cleanup");

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK_MSG(Thread.PoolLocks == NULL, "the thread cleanup leaves pool locks behind");
    HOST_CHECK(HookFrees == 1);
    HOST_CHECK_MSG(Hook.Calls == 0, "a thread that dies in a WinEvent procedure leaves the hook in %ld calls", (long)Hook.Calls);
    HOST_CHECK_MSG(References == 0, "a thread that dies in a WinEvent procedure keeps %ld hook references", (long)References);
    HOST_CHECK_MSG(IsListEmpty(&W32kWinEventHooks), "a hook unhooked during the dead call stays in the WinEvent chain");
    HOST_CHECK(IsListEmpty(&Hook.Link));
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID NotifyBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kNotifyWinEvent(EVENT_SYSTEM_FOREGROUND, NULL, OBJID_WINDOW, CHILDID_SELF);
    HOST_CHECK_MSG(FALSE, "the WinEvent call returned from a dead thread");
}

static VOID TestThreadDeathInContext(VOID)
{
    LinkHook();
    HookFrees = 0;
    Callbacks = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        NotifyBelowPad();
    CleanupDeadThread();
}

static DECLSPEC_NOINLINE VOID RunRequestBelowPad(W32K_WIN_EVENT_RECORD *Record)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kRunWinEventRequest(&Hook, Record, sizeof(*Record));
    HOST_CHECK_MSG(FALSE, "the WinEvent request returned from a dead thread");
}

static VOID TestThreadDeathInRequest(VOID)
{
    W32K_WIN_EVENT_RECORD Record;

    LinkHook();
    Hook.Flags = 0;
    RtlZeroMemory(&Record, sizeof(Record));
    Record.Event = EVENT_SYSTEM_FOREGROUND;
    Record.ObjectId = OBJID_WINDOW;
    Record.ChildId = CHILDID_SELF;
    HookFrees = 0;
    Callbacks = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        RunRequestBelowPad(&Record);
    CleanupDeadThread();
}

int main(void)
{
    Setup();
    TestReturningCall();
    TestThreadDeathInContext();
    TestThreadDeathInRequest();
    return HOST_CHECK_DONE();
}
