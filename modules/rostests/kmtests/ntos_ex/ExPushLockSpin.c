/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a thread waits for a push lock that is released soon
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define ROUNDS 200
#define TEST_PRIORITY 15
#define RELEASED_SOON 2
#define RELEASED_LATE 500
#define WAITER_READY 1
#define WAITER_MISPLACED 2

typedef struct _SPIN_CASE
{
    ULONG_PTR Lock;
    BOOLEAN WaiterShared;
    volatile LONG State;
    volatile LONG Held;
    volatile LONG Trying;
    volatile LONG Done;
    ULONG Switches;
} SPIN_CASE, *PSPIN_CASE;

static
VOID
WaitForRound(
    _In_ volatile LONG *Value,
    _In_ LONG Round)
{
    while (ReadAcquire(Value) != Round)
        YieldProcessor();
}

static
VOID
Acquire(
    _Inout_ PULONG_PTR Lock,
    _In_ BOOLEAN Shared)
{
    if (Shared)
        ExAcquirePushLockSharedEx(Lock, 0);
    else
        ExAcquirePushLockExclusiveEx(Lock, 0);
}

static
VOID
Release(
    _Inout_ PULONG_PTR Lock,
    _In_ BOOLEAN Shared)
{
    if (Shared)
        ExReleasePushLockSharedEx(Lock, 0);
    else
        ExReleasePushLockExclusiveEx(Lock, 0);
}

static
VOID
NTAPI
Waiter(
    _In_ PVOID Context)
{
    PSPIN_CASE Case = Context;
    ULONG Before;
    LONG Round;

    KeSetSystemAffinityThread(2);
    if (KeGetCurrentProcessorNumberEx(NULL) != 1)
    {
        WriteRelease(&Case->State, WAITER_MISPLACED);
        return;
    }
    KeSetPriorityThread(KeGetCurrentThread(), TEST_PRIORITY);
    WriteRelease(&Case->State, WAITER_READY);
    KeEnterCriticalRegion();

    for (Round = 1; Round <= ROUNDS; Round++)
    {
        WaitForRound(&Case->Held, Round);
        Before = KeGetCurrentThread()->ContextSwitches;
        WriteRelease(&Case->Trying, Round);
        Acquire(&Case->Lock, Case->WaiterShared);
        Case->Switches += KeGetCurrentThread()->ContextSwitches - Before;
        Release(&Case->Lock, Case->WaiterShared);
        WriteRelease(&Case->Done, Round);
    }

    KeLeaveCriticalRegion();
}

static
VOID
RunCase(
    _In_ BOOLEAN OwnerShared,
    _In_ BOOLEAN WaiterShared,
    _In_ ULONG HoldTime,
    _In_ BOOLEAN Spins)
{
    PSPIN_CASE Case;
    PKTHREAD Thread;
    LONG Round;

    Case = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Case), 'nipS');
    if (skip(Case != NULL, "No memory\n"))
        return;

    Case->WaiterShared = WaiterShared;
    Thread = KmtStartThread(Waiter, Case);
    if (Thread == NULL)
    {
        ExFreePoolWithTag(Case, 'nipS');
        return;
    }
    while (ReadAcquire(&Case->State) == 0)
        YieldProcessor();
    ok_eq_long(Case->State, WAITER_READY);
    if (Case->State != WAITER_READY)
    {
        KmtFinishThread(Thread, NULL);
        ExFreePoolWithTag(Case, 'nipS');
        return;
    }

    KeEnterCriticalRegion();
    for (Round = 1; Round <= ROUNDS; Round++)
    {
        Acquire(&Case->Lock, OwnerShared);
        WriteRelease(&Case->Held, Round);
        WaitForRound(&Case->Trying, Round);
        KeStallExecutionProcessor(HoldTime);
        Release(&Case->Lock, OwnerShared);
        WaitForRound(&Case->Done, Round);
    }
    KeLeaveCriticalRegion();

    KmtFinishThread(Thread, NULL);
    ok((Case->Switches < ROUNDS / 2) == Spins,
       "%s owner, %s waiter, held %lu us: %lu context switches in %d rounds\n",
       OwnerShared ? "shared" : "exclusive",
       WaiterShared ? "shared" : "exclusive",
       HoldTime,
       Case->Switches,
       ROUNDS);

    ExFreePoolWithTag(Case, 'nipS');
}

START_TEST(ExPushLockSpin)
{
    KPRIORITY Priority;

    if (skip(KeQueryActiveProcessorCount(NULL) > 1, "One processor\n"))
        return;

    KeSetSystemAffinityThread(1);
    ok_eq_ulong(KeGetCurrentProcessorNumberEx(NULL), 0UL);
    if (KeGetCurrentProcessorNumberEx(NULL) != 0)
    {
        KeRevertToUserAffinityThread();
        return;
    }
    Priority = KeSetPriorityThread(KeGetCurrentThread(), TEST_PRIORITY);

    RunCase(FALSE, FALSE, RELEASED_SOON, TRUE);
    RunCase(FALSE, TRUE, RELEASED_SOON, TRUE);
    RunCase(TRUE, FALSE, RELEASED_SOON, TRUE);
    RunCase(FALSE, FALSE, RELEASED_LATE, FALSE);
    RunCase(FALSE, TRUE, RELEASED_LATE, FALSE);
    RunCase(TRUE, FALSE, RELEASED_LATE, FALSE);

    KeSetPriorityThread(KeGetCurrentThread(), Priority);
    KeRevertToUserAffinityThread();
}
