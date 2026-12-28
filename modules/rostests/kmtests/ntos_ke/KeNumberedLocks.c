/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Numbered queued spin locks available to drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

VOID KmtCheckNumberedLocks(VOID);

VOID
KmtCheckNumberedLocks(VOID)
{
    static const KSPIN_LOCK_QUEUE_NUMBER Numbers[] =
    {
        LockQueueVacbLock, LockQueueMasterLock, LockQueueNonPagedPoolLock, LockQueueIoCancelLock,
        LockQueueIoVpbLock, LockQueueIoDatabaseLock, LockQueueIoCompletionLock, LockQueueNtfsStructLock,
        LockQueueAfdWorkQueueLock, LockQueueBcbLock
    };
    ULONG Index;
    KIRQL Level, Original, Previous, Held, Returned;
    KSPIN_LOCK_QUEUE_NUMBER Number;

    for (Index = 0; Index < RTL_NUMBER_OF(Numbers); Index++)
    {
        Number = Numbers[Index];
        for (Level = PASSIVE_LEVEL; Level <= DISPATCH_LEVEL; Level++)
        {
            KeRaiseIrql(Level, &Original);
            Previous = KeAcquireQueuedSpinLock(Number);
            Held = KeGetCurrentIrql();
            KeReleaseQueuedSpinLock(Number, Previous);
            Returned = KeGetCurrentIrql();
            KeLowerIrql(Original);
            ok_eq_uint(Previous, Level);
            ok_eq_uint(Held, DISPATCH_LEVEL);
            ok_eq_uint(Returned, Level);
        }
    }
}
