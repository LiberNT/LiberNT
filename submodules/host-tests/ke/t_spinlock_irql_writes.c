/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Spin lock entry points write CR8 only when the IRQL changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

unsigned int IrqlWrites;

#undef KeRaiseIrql
#define KeRaiseIrql(New, Old) ((void)(IrqlWrites++, *(Old) = KfRaiseIrql(New)))
#define KeLowerIrql(New) (IrqlWrites++, (KeLowerIrql)(New))

#include "ntos/ke/spinlock.c"
#include <hostrt.h>

static KSPIN_LOCK Lock, NumberedLock;
static KLOCK_QUEUE_HANDLE Handle;

#define CHECK_PAIR(Base, Raised, Acquire, Release, Writes) \
    do \
    { \
        HostCr8 = (Base); \
        Old = 0xAA; \
        IrqlWrites = 0; \
        Acquire; \
        HOST_CHECK(KeGetCurrentIrql() == (Raised)); \
        HOST_CHECK(IrqlWrites == (Writes)); \
        IrqlWrites = 0; \
        Release; \
        HOST_CHECK(KeGetCurrentIrql() == (Base)); \
        HOST_CHECK(IrqlWrites == (Writes)); \
    } while (0)

static KIRQL Old;

static VOID CheckContendedDispatch(KIRQL Base, ULONG Writes)
{
    NumberedLock = 1;
    HostCr8 = Base;
    IrqlWrites = 0;
    Old = 0xAA;
    HOST_CHECK(!KeTryToAcquireQueuedSpinLock(LockQueuePfnLock, &Old));
    HOST_CHECK(KeGetCurrentIrql() == Base);
    HOST_CHECK(Old == 0xAA);
    HOST_CHECK(IrqlWrites == Writes);
    NumberedLock = 0;
}

static VOID CheckContendedSynch(KIRQL Base, ULONG Writes)
{
    NumberedLock = 1;
    HostCr8 = Base;
    IrqlWrites = 0;
    Old = 0xAA;
    HOST_CHECK(!KeTryToAcquireQueuedSpinLockRaiseToSynch(LockQueuePfnLock, &Old));
    HOST_CHECK(KeGetCurrentIrql() == SYNCH_LEVEL);
    HOST_CHECK(Old == Base);
    HOST_CHECK(IrqlWrites == Writes);
    NumberedLock = 0;
}

static VOID CheckLevel(KIRQL Base, KIRQL Raised, ULONG Writes)
{

    if (Raised == DISPATCH_LEVEL)
    {
        CHECK_PAIR(Base, Raised, Old = KeAcquireSpinLockRaiseToDpc(&Lock), KeReleaseSpinLock(&Lock, Old), Writes);
        CHECK_PAIR(Base, Raised, Old = KeAcquireQueuedSpinLock(LockQueuePfnLock),
                   KeReleaseQueuedSpinLock(LockQueuePfnLock, Old), Writes);
        CHECK_PAIR(Base, Raised, KeAcquireInStackQueuedSpinLock(&Lock, &Handle),
                   KeReleaseInStackQueuedSpinLock(&Handle), Writes);
        CHECK_PAIR(Base, Raised, HOST_CHECK(KeTryToAcquireQueuedSpinLock(LockQueuePfnLock, &Old)),
                   KeReleaseQueuedSpinLock(LockQueuePfnLock, Old), Writes);
    }
    else
    {
        CHECK_PAIR(Base, Raised, Old = KeAcquireSpinLockRaiseToSynch(&Lock), KeReleaseSpinLock(&Lock, Old), Writes);
        CHECK_PAIR(Base, Raised, Old = KeAcquireQueuedSpinLockRaiseToSynch(LockQueuePfnLock),
                   KeReleaseQueuedSpinLock(LockQueuePfnLock, Old), Writes);
        CHECK_PAIR(Base, Raised, KeAcquireInStackQueuedSpinLockRaiseToSynch(&Lock, &Handle),
                   KeReleaseInStackQueuedSpinLock(&Handle), Writes);
        CHECK_PAIR(Base, Raised, HOST_CHECK(KeTryToAcquireQueuedSpinLockRaiseToSynch(LockQueuePfnLock, &Old)),
                   KeReleaseQueuedSpinLock(LockQueuePfnLock, Old), Writes);
    }
}

int main(void)
{
    KeGetCurrentPrcb()->LockQueue[LockQueuePfnLock].Lock = &NumberedLock;

    CheckLevel(PASSIVE_LEVEL, DISPATCH_LEVEL, 1);
    CheckLevel(DISPATCH_LEVEL, DISPATCH_LEVEL, 0);
    CheckLevel(PASSIVE_LEVEL, SYNCH_LEVEL, 1);
    CheckLevel(SYNCH_LEVEL, SYNCH_LEVEL, 0);
    CheckLevel(APC_LEVEL, DISPATCH_LEVEL, 1);
    CheckLevel(DISPATCH_LEVEL, SYNCH_LEVEL, 1);
    CheckContendedDispatch(PASSIVE_LEVEL, 2);
    CheckContendedDispatch(DISPATCH_LEVEL, 0);
    CheckContendedSynch(PASSIVE_LEVEL, 1);
    CheckContendedSynch(DISPATCH_LEVEL, 1);
    CheckContendedSynch(SYNCH_LEVEL, 0);

    HostCr8 = APC_LEVEL;
    KxAcquireSpinLock(&Lock);
    IrqlWrites = 0;
    KeReleaseSpinLock(&Lock, APC_LEVEL);
    HOST_CHECK(KeGetCurrentIrql() == APC_LEVEL);
    HOST_CHECK(IrqlWrites == 1);

    return HOST_CHECK_DONE();
}
