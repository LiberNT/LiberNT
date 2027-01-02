/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window event taken from the sent messages of a thread leaves the queue once and is freed once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/message.c"
#include <hostrt.h>
#include <setjmp.h>

static LONG LockDepth;
static LONG HookReferences;
static ULONG Frees;
static ULONG Calls;
static BOOLEAN DieInEvent;
static jmp_buf ThreadDeath;

static W32K_THREAD Thread;
static W32K_QUEUE Queue;
static ULONG Hook;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &Thread; }

VOID W32kReleaseHookRequest(PVOID Object)
{
    HOST_CHECK(Object == &Hook);
    HOST_CHECK_MSG(HookReferences > 0, "the hook is released more often than it was taken");
    HookReferences--;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == W32K_TAG_MESSAGE)
        Frees++;
    ExFreePool(P);
}

VOID W32kRunWinEventRequest(PVOID Object, PVOID Data, ULONG Size)
{
    HOST_CHECK(Object == &Hook);
    HOST_CHECK(Size == sizeof(ULONG) && *(ULONG *)Data == 0x8000 + Calls);
    HOST_CHECK_MSG(IsListEmpty(&Queue.Receiving), "a window event counts as a message the thread is receiving");
    HOST_CHECK_MSG(Frees == 2 * Calls, "a window event is freed while its procedure runs");
    Calls++;
    if (DieInEvent)
    {
        DieInEvent = FALSE;
        longjmp(ThreadDeath, 1);
    }
}

static VOID QueueEvent(ULONG Event)
{
    PW32K_SENT_MESSAGE Sent = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Sent), W32K_TAG_MESSAGE);

    Sent->Copy = ExAllocatePoolWithTag(PagedPool, sizeof(Event), W32K_TAG_MESSAGE);
    *(ULONG *)Sent->Copy = Event;
    Sent->CopySize = sizeof(Event);
    InitializeListHead(&Sent->SenderLink);
    Sent->Kind = W32kSentWinEvent;
    Sent->State = W32kSentQueued;
    Sent->References = 1;
    Sent->Receiver = &Queue;
    Sent->Hook = &Hook;
    HookReferences++;
    InsertTailList(&Queue.WinEvents, &Sent->Link);
}

static VOID TestDelivery(VOID)
{
    W32kEnterUserExclusive();
    QueueEvent(0x8000);
    QueueEvent(0x8001);
    HOST_CHECK(!W32kDispatchOneSentMessage(&Queue));
    HOST_CHECK(Calls == 0 && Frees == 0 && HookReferences == 2);
    W32kDispatchWinEvents(&Queue);
    HOST_CHECK(Calls == 2 && Frees == 4 && HookReferences == 0);
    HOST_CHECK(IsListEmpty(&Queue.WinEvents) && IsListEmpty(&Queue.Sent) && IsListEmpty(&Queue.Receiving) && IsListEmpty(&Queue.Results));
    HOST_CHECK(Thread.PoolLocks == NULL);
    W32kLeaveUser();
}

/* The pad keeps the frames of the dead call below the stack the cleanup runs on, as a dead kernel stack stays */
static DECLSPEC_NOINLINE VOID DispatchBelowPad(VOID)
{
    volatile UCHAR Pad[64 * 1024];

    Pad[0] = 0;
    W32kDispatchWinEvents(&Queue);
    HOST_CHECK_MSG(FALSE, "the event returned from a dead thread");
}

static VOID TestThreadDeathInEvent(VOID)
{
    Calls = 0;
    Frees = 0;
    DieInEvent = TRUE;
    W32kEnterUserExclusive();
    QueueEvent(0x8000);
    if (!setjmp(ThreadDeath))
        DispatchBelowPad();
    HOST_CHECK(Calls == 1 && Frees == 0);

    LockDepth = 0;
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(&Thread);
    W32kLeaveUser();
    HOST_CHECK(Thread.PoolLocks == NULL);
    HOST_CHECK_MSG(Frees == 2 && HookReferences == 0, "a thread that dies in a window event procedure leaks the event");
}

int main(void)
{
    InitializeListHead(&Queue.Sent);
    InitializeListHead(&Queue.WinEvents);
    InitializeListHead(&Queue.Receiving);
    InitializeListHead(&Queue.Results);
    Queue.Thread = &Thread;

    TestDelivery();
    TestThreadDeathInEvent();
    return HOST_CHECK_DONE();
}
