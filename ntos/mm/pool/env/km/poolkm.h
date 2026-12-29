/*
 * PROJECT:     LiberNT Pool Allocator
 * FILE:        ntoskrnl/nvs/pool/env/km/poolkm.h
 * PURPOSE:     Kernel environment for the pool allocator
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <ntoskrnl.h>

#ifdef MM_EARLY_BOOT
typedef KSPIN_LOCK POOL_LOCK, *PPOOL_LOCK;

FORCEINLINE
VOID
PoolLockInitialize(PPOOL_LOCK Lock, BOOLEAN Paged)
{
    ASSERT(!Paged);
    UNREFERENCED_PARAMETER(Paged);
    KeInitializeSpinLock(Lock);
}

#define PoolLockAcquire(Lock, OldIrql) KeAcquireSpinLock((Lock), (OldIrql))
#define PoolLockRelease(Lock, OldIrql) KeReleaseSpinLock((Lock), (OldIrql))
#else
typedef struct _POOL_LOCK
{
    KSPIN_LOCK Spin;
    KGUARDED_MUTEX Mutex;
    BOOLEAN Paged;
} POOL_LOCK, *PPOOL_LOCK;

FORCEINLINE
VOID
PoolLockInitialize(PPOOL_LOCK Lock, BOOLEAN Paged)
{
    Lock->Paged = Paged;
    KeInitializeSpinLock(&Lock->Spin);
    KeInitializeGuardedMutex(&Lock->Mutex);
}

FORCEINLINE
VOID
PoolLockAcquire(PPOOL_LOCK Lock, PKIRQL OldIrql)
{
    if (Lock->Paged)
    {
        *OldIrql = PASSIVE_LEVEL;
        KeAcquireGuardedMutex(&Lock->Mutex);
    }
    else
    {
        KeAcquireSpinLock(&Lock->Spin, OldIrql);
    }
}

FORCEINLINE
VOID
PoolLockRelease(PPOOL_LOCK Lock, KIRQL OldIrql)
{
    if (Lock->Paged)
        KeReleaseGuardedMutex(&Lock->Mutex);
    else
        KeReleaseSpinLock(&Lock->Spin, OldIrql);
}

#endif

FORCEINLINE
ULONG
PoolCountTrailingZeros64(ULONG64 Value)
{
#if defined(_MSC_VER) && !defined(__clang__)
    ULONG Index;

    if (_BitScanForward(&Index, (ULONG)Value))
        return Index;
    _BitScanForward(&Index, (ULONG)(Value >> 32));
    return Index + 32;
#else
    return (ULONG)__builtin_ctzll(Value);
#endif
}

#define POOL_CACHE_ALIGNED              DECLSPEC_CACHEALIGN
#define POOL_CURRENT_PROCESSOR()        KeGetCurrentProcessorNumber()
#define POOL_LOCK_INIT(l, p)            PoolLockInitialize((l), (p))
#define POOL_LOCK_ACQUIRE(l, i)         PoolLockAcquire((l), (i))
#define POOL_LOCK_RELEASE(l, i)         PoolLockRelease((l), (i))
#define POOL_ATOMIC_ADD64(v, d)         InterlockedExchangeAdd64((v), (d))
#define POOL_ATOMIC_ADD32(v, d)         InterlockedExchangeAdd((v), (d))
#define POOL_ATOMIC_CAS32(v, n, o)      InterlockedCompareExchange((v), (n), (o))
#define POOL_ATOMIC_READ32(v)           (*(volatile LONG *)(v))
#define POOL_LOAD_ACQUIRE32(v)          ReadULongAcquire((const volatile ULONG *)(v))
#define POOL_STORE_RELEASE32(v, n)       WriteULongRelease((volatile ULONG *)(v), (ULONG)(n))
#define POOL_ATOMIC_READ64(v)           ((sizeof(PVOID) == sizeof(LONG64)) ? \
                                         ReadAcquire64((const volatile LONG64 *)(v)) : \
                                         InterlockedCompareExchange64((volatile LONG64 *)(v), 0, 0))
#define POOL_ATOMIC_CAS64(v, n, o)      InterlockedCompareExchange64((v), (n), (o))
#define POOL_CTZ64(x)                   PoolCountTrailingZeros64(x)
#define POOL_ASSERT(e)                  ASSERT(e)
