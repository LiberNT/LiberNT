/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Verify exclusive ownership before the dispatcher starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _MI_BOOT_LOCK
{
    volatile LONG Owner;
} MI_BOOT_LOCK, *PMI_BOOT_LOCK;

FORCEINLINE
VOID
MiBootLockInitialize(PMI_BOOT_LOCK Lock)
{
    ASSERT(Lock != NULL);
    Lock->Owner = 0;
}

FORCEINLINE
BOOLEAN
MiBootLockTryAcquire(PMI_BOOT_LOCK Lock)
{
    LONG Owner = (LONG)MI_CURRENT_CPU() + 1;
    LONG Previous;

    ASSERT(Lock != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Owner > 0);
    Previous = MI_ATOMIC_CAS32(&Lock->Owner, Owner, 0);
    return Previous == 0;
}

FORCEINLINE
VOID
MiBootLockAcquire(PMI_BOOT_LOCK Lock)
{
    BOOLEAN Acquired = MiBootLockTryAcquire(Lock);

    ASSERT(Acquired);
    if (!Acquired)
        __builtin_trap();
}

FORCEINLINE
VOID
MiBootLockRelease(PMI_BOOT_LOCK Lock)
{
    LONG Owner = (LONG)MI_CURRENT_CPU() + 1;
    LONG Previous;

    ASSERT(Lock != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Owner > 0);
    Previous = MI_ATOMIC_CAS32(&Lock->Owner, 0, Owner);
    ASSERT(Previous == Owner);
    if (Previous != Owner)
        __builtin_trap();
}
