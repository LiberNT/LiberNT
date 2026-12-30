/*
 * PROJECT:     LiberNT Cache Manager
 * FILE:        ntoskrnl/cc/env/km/cckm.h
 * PURPOSE:     Kernel environment for the cache manager
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <ntoskrnl.h>

#define CC_ENGINE_TAG                   'gnEC'

typedef KSPIN_LOCK CC_LOCK, *PCC_LOCK;
typedef ERESOURCE CC_RESOURCE;

FORCEINLINE
BOOLEAN
CcResourceInitialize(_Out_ CC_RESOURCE *Resource)
{
    return (BOOLEAN)NT_SUCCESS(ExInitializeResourceLite(Resource));
}

FORCEINLINE
VOID
CcResourceDelete(_Inout_ CC_RESOURCE *Resource)
{
    ExDeleteResourceLite(Resource);
}

FORCEINLINE
VOID
CcResourceAcquireShared(_Inout_ CC_RESOURCE *Resource)
{
    KeEnterCriticalRegion();
    NT_VERIFY(ExAcquireResourceSharedLite(Resource, TRUE));
}

FORCEINLINE
VOID
CcResourceAcquireExclusive(_Inout_ CC_RESOURCE *Resource)
{
    KeEnterCriticalRegion();
    NT_VERIFY(ExAcquireResourceExclusiveLite(Resource, TRUE));
}

FORCEINLINE
VOID
CcResourceRelease(_Inout_ CC_RESOURCE *Resource)
{
    ExReleaseResourceLite(Resource);
    KeLeaveCriticalRegion();
}

FORCEINLINE
VOID
CcResourceReuse(_Inout_ CC_RESOURCE *Resource)
{
    ASSERT(ExGetExclusiveWaiterCount(Resource) == 0);
    ASSERT(ExGetSharedWaiterCount(Resource) == 0);
    ASSERT(ReadNoFence16(&Resource->ActiveCount) == 0);
    UNREFERENCED_PARAMETER(Resource);
}

FORCEINLINE
VOID
CcWaitBriefly(VOID)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = -10 * 1000;
    KeDelayExecutionThread(KernelMode, FALSE, &Interval);
}

#define CC_CACHE_ALIGNED                DECLSPEC_CACHEALIGN
#define CC_CURRENT_PROCESSOR()          KeGetCurrentProcessorNumber()
#define CC_CURRENT_THREAD()             ((PVOID)KeGetCurrentThread())
#define CC_WAIT_BRIEFLY()               CcWaitBriefly()
#define CC_LOCK_INIT(l)                 KeInitializeSpinLock(l)
#define CC_LOCK_ACQUIRE(l, i)           KeAcquireSpinLock((l), (i))
#define CC_LOCK_RELEASE(l, i)           KeReleaseSpinLock((l), (i))
#define CC_RESOURCE_INIT(r)             CcResourceInitialize(r)
#define CC_RESOURCE_DELETE(r)           CcResourceDelete(r)
#define CC_RESOURCE_ACQUIRE_SHARED(r)   CcResourceAcquireShared(r)
#define CC_RESOURCE_ACQUIRE_EXCLUSIVE(r) CcResourceAcquireExclusive(r)
#define CC_RESOURCE_RELEASE(r)          CcResourceRelease(r)
#define CC_RESOURCE_REUSE(r)            CcResourceReuse(r)
#define CC_ALLOCATE(b)                  ExAllocatePoolWithTag(NonPagedPool, (b), CC_ENGINE_TAG)
#define CC_FREE(p)                      ExFreePoolWithTag((p), CC_ENGINE_TAG)
#define CC_ATOMIC_ADD32(v, d)           InterlockedExchangeAdd((v), (d))
#define CC_ATOMIC_CAS32(v, n, c)        InterlockedCompareExchange((v), (n), (c))
#define CC_ATOMIC_ADD64(v, d)           InterlockedExchangeAdd64((v), (d))
#define CC_ATOMIC_READ32(v)             (*(volatile LONG *)(v))
#define CC_ATOMIC_WRITE32(v, n)         InterlockedExchange((volatile LONG *)(v), (LONG)(n))
#define CC_ATOMIC_READ64(v)             (*(volatile LONG64 *)(v))
#define CC_ATOMIC_WRITE64(v, n)         InterlockedExchange64((volatile LONG64 *)(v), (LONG64)(n))
#if defined(_MSC_VER) && !defined(__clang__)
FORCEINLINE
ULONG
CcPopCount64(ULONG64 Value)
{
    Value = Value - ((Value >> 1) & 0x5555555555555555ULL);
    Value = (Value & 0x3333333333333333ULL) + ((Value >> 2) & 0x3333333333333333ULL);
    Value = (Value + (Value >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return (ULONG)((Value * 0x0101010101010101ULL) >> 56);
}
#define CC_POPCOUNT64(x)                CcPopCount64(x)
#else
#define CC_POPCOUNT64(x)                ((ULONG)__builtin_popcountll(x))
#endif
#define CC_ASSERT(e)                    ASSERT(e)
