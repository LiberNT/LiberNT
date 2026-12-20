/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cache-aware push locks
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define EXP_CACHE_AWARE_TAG 'LpaC'
#define EXP_CACHE_AWARE_VALID_FLAGS 0x7

C_ASSERT(sizeof(EX_PUSH_LOCK_CACHE_AWARE_PADDED) == EX_CACHE_LINE_SIZE);

BOOLEAN
FASTCALL
ExfTryAcquirePushLockShared(
    _Inout_ PEX_PUSH_LOCK PushLock);

static
VOID
ExpCheckCacheAwareFlags(
    _In_ PVOID Lock,
    _In_ ULONG Flags)
{
    if (Flags & ~EXP_CACHE_AWARE_VALID_FLAGS)
        KeBugCheckEx(INVALID_PUSH_LOCK_FLAGS, Flags, (ULONG_PTR)Lock, 0, 0);
}

static
PEX_PUSH_LOCK
ExpLocalCacheAwareLock(
    _In_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock)
{
    return CacheAwarePushLock->Locks[KeGetCurrentProcessorNumberEx(NULL) % EX_PUSH_LOCK_FANNED_COUNT];
}

PEX_PUSH_LOCK_CACHE_AWARE_LEGACY
NTAPI
ExAllocateCacheAwarePushLock(
    _In_ ULONG Flags)
{
    POOL_FLAGS PoolFlags = (Flags & 1) ? POOL_FLAG_NON_PAGED : POOL_FLAG_PAGED;
    PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock;
    PEX_PUSH_LOCK_CACHE_AWARE_PADDED Padded;
    ULONG Index;

    PAGED_CODE();

    CacheAwarePushLock = ExAllocatePool2(PoolFlags, sizeof(*CacheAwarePushLock), EXP_CACHE_AWARE_TAG);
    if (CacheAwarePushLock == NULL)
        return NULL;

    /* Every lock gets a cache line of its own, all of them in one block */
    Padded = ExAllocatePool2(PoolFlags, EX_PUSH_LOCK_FANNED_COUNT * sizeof(*Padded), EXP_CACHE_AWARE_TAG);
    if (Padded == NULL)
    {
        ExFreePoolWithTag(CacheAwarePushLock, EXP_CACHE_AWARE_TAG);
        return NULL;
    }

    for (Index = 0; Index < EX_PUSH_LOCK_FANNED_COUNT; Index++)
    {
        ExInitializePushLock(&Padded[Index].Lock);
        Padded[Index].Single = TRUE;
        Padded[Index].ParentLock = CacheAwarePushLock;
        CacheAwarePushLock->Locks[Index] = &Padded[Index].Lock;
    }

    return CacheAwarePushLock;
}

VOID
NTAPI
ExFreeCacheAwarePushLock(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY PushLock)
{
    ULONG Index;

    PAGED_CODE();

    for (Index = 0; Index < EX_PUSH_LOCK_FANNED_COUNT; Index++)
        ASSERT(PushLock->Locks[Index]->Value == 0);

    ExFreePoolWithTag(PushLock->Locks[0], EXP_CACHE_AWARE_TAG);
    ExFreePoolWithTag(PushLock, EXP_CACHE_AWARE_TAG);
}

VOID
FASTCALL
ExAcquireCacheAwarePushLockExclusiveEx(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock,
    _In_ ULONG Flags)
{
    ULONG Index;

    ExpCheckCacheAwareFlags(CacheAwarePushLock, Flags);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    /* Always in the same order, so two exclusive owners cannot deadlock on each other */
    for (Index = 0; Index < EX_PUSH_LOCK_FANNED_COUNT; Index++)
        ExAcquirePushLockExclusive(CacheAwarePushLock->Locks[Index]);
}

VOID
FASTCALL
ExReleaseCacheAwarePushLockExclusiveEx(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock,
    _In_ ULONG Flags)
{
    ULONG Index;

    ExpCheckCacheAwareFlags(CacheAwarePushLock, Flags);

    for (Index = EX_PUSH_LOCK_FANNED_COUNT; Index > 0; Index--)
    {
        ASSERT(CacheAwarePushLock->Locks[Index - 1]->Locked);
        ExReleasePushLockExclusive(CacheAwarePushLock->Locks[Index - 1]);
    }
}

VOID
NTAPI
ExAcquireCacheAwarePushLockExclusive(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock)
{
    ExAcquireCacheAwarePushLockExclusiveEx(CacheAwarePushLock, 0);
}

VOID
NTAPI
ExReleaseCacheAwarePushLockExclusive(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock)
{
    ExReleaseCacheAwarePushLockExclusiveEx(CacheAwarePushLock, 0);
}

PEX_PUSH_LOCK
FASTCALL
ExAcquireCacheAwarePushLockSharedEx(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock,
    _In_ ULONG Flags)
{
    PEX_PUSH_LOCK PushLock;

    ExpCheckCacheAwareFlags(CacheAwarePushLock, Flags);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    /* The lock is picked once; releasing goes through the one returned, wherever the caller runs by then */
    PushLock = ExpLocalCacheAwareLock(CacheAwarePushLock);
    ExAcquirePushLockShared(PushLock);
    return PushLock;
}

VOID
FASTCALL
ExReleaseCacheAwarePushLockSharedEx(
    _Inout_ PEX_PUSH_LOCK PushLock,
    _In_ ULONG Flags)
{
    ExpCheckCacheAwareFlags(PushLock, Flags);
    ASSERT(PushLock->Locked);

    ExReleasePushLockShared(PushLock);
}

BOOLEAN
FASTCALL
ExTryAcquireCacheAwarePushLockExclusiveEx(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock,
    _In_ ULONG Flags)
{
    ULONG Index;

    ExpCheckCacheAwareFlags(CacheAwarePushLock, Flags);

    for (Index = 0; Index < EX_PUSH_LOCK_FANNED_COUNT; Index++)
    {
        if (!ExTryToAcquirePushLockExclusive(CacheAwarePushLock->Locks[Index]))
        {
            while (Index > 0)
            {
                Index--;
                ExReleasePushLockExclusive(CacheAwarePushLock->Locks[Index]);
            }
            return FALSE;
        }
    }

    return TRUE;
}

PVOID
FASTCALL
ExTryAcquireCacheAwarePushLockSharedEx(
    _Inout_ PEX_PUSH_LOCK_CACHE_AWARE_LEGACY CacheAwarePushLock,
    _In_ ULONG Flags)
{
    PEX_PUSH_LOCK PushLock;

    ExpCheckCacheAwareFlags(CacheAwarePushLock, Flags);

    PushLock = ExpLocalCacheAwareLock(CacheAwarePushLock);
    return ExfTryAcquirePushLockShared(PushLock) ? PushLock : NULL;
}
