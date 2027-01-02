/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A thread that dies inside a keyboard hook releases the input queue and the message it was hooking
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/message.c"
#include <hostrt.h>
#include "session.h"
#include <setjmp.h>

W32K_DECLARE_SESSION_PART(W32kInputSession);

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kInputSessionPart };

static LONG LockDepth;
static ULONG Callbacks;
static ULONG InputFrees;
static BOOLEAN DieInCallback;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_QUEUE Queue;
static PW32K_INPUT_QUEUE Input;
static W32K_INPUT_MESSAGE Entry;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }
BOOLEAN W32kIsHooked(INT Id) { return Id == WH_KEYBOARD; }

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    (VOID)Tag;
    if (P == Input)
        InputFrees++;
    ExFreePool(P);
}

LRESULT
W32kCallHooks(INT Id, INT Code, WPARAM WParam, LPARAM LParam, PVOID Data, ULONG Size, PVOID Reply, ULONG ReplySize)
{
    HOST_CHECK(Id == WH_KEYBOARD);
    HOST_CHECK(Code == HC_ACTION);
    HOST_CHECK(WParam == 'A');
    HOST_CHECK_MSG(Entry.Busy, "the hooked message is not busy during the hook call");
    HOST_CHECK_MSG(Input->Locks == 1, "the input queue is not locked during the hook call");
    Callbacks++;
    if (DieInCallback)
    {
        DieInCallback = FALSE;
        longjmp(ThreadDeath, 1);
    }
    return 0;
}

static VOID Setup(VOID)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    Input = ExAllocatePoolZero(PagedPool, sizeof(*Input), 'tsoH');
    HOST_CHECK(Input != NULL);
    Input->Threads = 1;
    InitializeListHead(&Input->Messages);
    Queue.Thread = &Thread;
    Queue.Input = Input;
    Entry.Thread = &Thread;
    Entry.Message.message = WM_KEYDOWN;
    Entry.Message.wParam = 'A';
    Entry.WakeBit = QS_KEY;
    Entry.Translated = TRUE;
    InsertTailList(&Input->Messages, &Entry.Link);
}

static VOID TestReturningHook(VOID)
{
    W32kEnterUserExclusive();
    HOST_CHECK(!W32kInputHookDiscards(&Queue, &Entry, PM_REMOVE));
    W32kLeaveUser();
    HOST_CHECK(Callbacks == 1);
    HOST_CHECK(!Entry.Busy);
    HOST_CHECK(Input->Locks == 0);
    HOST_CHECK(Thread.PoolLocks == NULL);
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID HookBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kInputHookDiscards(&Queue, &Entry, PM_REMOVE);
    HOST_CHECK_MSG(FALSE, "the keyboard hook returned from a dead thread");
}

static VOID TestThreadDeathInHook(VOID)
{
    Callbacks = 0;
    DieInCallback = TRUE;
    W32kEnterUserExclusive();
    if (!setjmp(ThreadDeath))
        HookBelowPad();
    HOST_CHECK(!DieInCallback);
    HOST_CHECK(Callbacks == 1);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    HOST_CHECK_MSG(Thread.PoolLocks == NULL, "the thread cleanup leaves pool locks behind");
    HOST_CHECK_MSG(!Entry.Busy, "a thread that dies in a keyboard hook leaves the message busy, so it is never freed");
    HOST_CHECK_MSG(Input->Locks == 0, "a thread that dies in a keyboard hook keeps %ld input queue locks", (long)Input->Locks);

    RemoveEntryList(&Entry.Link);
    W32kReleaseInputQueue(Input);
    W32kLeaveUser();
    HOST_CHECK_MSG(InputFrees == 1, "the input queue of the dead thread is freed %lu times", (unsigned long)InputFrees);
}

int main(void)
{
    Setup();
    TestReturningHook();
    TestThreadDeathInHook();
    return HOST_CHECK_DONE();
}
