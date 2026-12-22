/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cache-aware push lock behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define TEST_FANNED_COUNT (PAGE_SIZE / 128)

typedef struct _TEST_CACHE_AWARE
{
    PEX_PUSH_LOCK Locks[TEST_FANNED_COUNT];
} TEST_CACHE_AWARE, *PTEST_CACHE_AWARE;

typedef struct _TEST_PADDED
{
    EX_PUSH_LOCK Lock;
    union
    {
        UCHAR Pad[128 - sizeof(EX_PUSH_LOCK)];
        struct
        {
            BOOLEAN Single;
            PVOID ParentLock;
        };
    };
} TEST_PADDED, *PTEST_PADDED;

typedef PTEST_CACHE_AWARE (NTAPI *PALLOCATE)(ULONG);
typedef VOID (NTAPI *PLOCK)(PTEST_CACHE_AWARE);
typedef VOID (FASTCALL *PLOCK_EX)(PTEST_CACHE_AWARE, ULONG);
typedef PEX_PUSH_LOCK (FASTCALL *PSHARED_EX)(PTEST_CACHE_AWARE, ULONG);
typedef VOID (FASTCALL *PRELEASE_SHARED_EX)(PEX_PUSH_LOCK, ULONG);
typedef BOOLEAN (FASTCALL *PTRY_EXCLUSIVE)(PTEST_CACHE_AWARE, ULONG);
typedef PVOID (FASTCALL *PTRY_SHARED)(PTEST_CACHE_AWARE, ULONG);

static PVOID Lookup(PCWSTR Routine)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Routine);
    return MmGetSystemRoutineAddress(&Name);
}

START_TEST(ExCacheAwarePushLock)
{
    PALLOCATE pAllocate = Lookup(L"ExAllocateCacheAwarePushLock");
    PLOCK pFree = Lookup(L"ExFreeCacheAwarePushLock");
    PLOCK pAcquireExclusive = Lookup(L"ExAcquireCacheAwarePushLockExclusive");
    PLOCK pReleaseExclusive = Lookup(L"ExReleaseCacheAwarePushLockExclusive");
    PLOCK_EX pAcquireExclusiveEx = Lookup(L"ExAcquireCacheAwarePushLockExclusiveEx");
    PLOCK_EX pReleaseExclusiveEx = Lookup(L"ExReleaseCacheAwarePushLockExclusiveEx");
    PSHARED_EX pAcquireSharedEx = Lookup(L"ExAcquireCacheAwarePushLockSharedEx");
    PRELEASE_SHARED_EX pReleaseSharedEx = Lookup(L"ExReleaseCacheAwarePushLockSharedEx");
    PTRY_EXCLUSIVE pTryExclusive = Lookup(L"ExTryAcquireCacheAwarePushLockExclusiveEx");
    PTRY_SHARED pTryShared = Lookup(L"ExTryAcquireCacheAwarePushLockSharedEx");
    PTEST_CACHE_AWARE Lock;
    PEX_PUSH_LOCK Shared;
    SHORT Baseline;
    ULONG Distinct, Processor, i, j;
    PROCESSOR_NUMBER Number;
    GROUP_AFFINITY Affinity, OldAffinity;
    KIRQL OldIrql;

    PVOID Try;

    if (!pAllocate || !pFree || !pAcquireExclusive || !pReleaseExclusive || !pAcquireExclusiveEx ||
        !pReleaseExclusiveEx || !pAcquireSharedEx || !pReleaseSharedEx || !pTryExclusive || !pTryShared)
    {
        skip(FALSE, "cache-aware push lock routines missing\n");
        return;
    }

    for (j = 0; j < 2; j++)
    {
        Lock = pAllocate(j);
        ok(Lock != NULL, "allocation %lu failed\n", j);
        if (!Lock)
            continue;
        for (i = 0; i < TEST_FANNED_COUNT; i++)
        {
            PTEST_PADDED Padded = (PTEST_PADDED)Lock->Locks[i];

            if (Padded == NULL || Padded->Lock.Value != 0 || !Padded->Single || Padded->ParentLock != Lock ||
                (PUCHAR)Padded != (PUCHAR)Lock->Locks[0] + i * sizeof(TEST_PADDED))
            {
                break;
            }
        }
        ok_eq_ulong(i, (ULONG)TEST_FANNED_COUNT);

        Baseline = KeGetCurrentThread()->KernelApcDisable;
        Processor = KeGetCurrentProcessorNumberEx(&Number);
        RtlZeroMemory(&Affinity, sizeof(Affinity));
        Affinity.Group = Number.Group;
        Affinity.Mask = AFFINITY_MASK(Number.Number);
        KeSetSystemGroupAffinityThread(&Affinity, &OldAffinity);
        KeEnterCriticalRegion();
        Shared = pAcquireSharedEx(Lock, 0);
        ok_eq_pointer(Shared, Lock->Locks[Processor % TEST_FANNED_COUNT]);
        ok_eq_ulongptr(Shared->Value, 0x11);
        ok_eq_int(KeGetCurrentThread()->KernelApcDisable - Baseline, -1);
        ok_eq_uint(pTryExclusive(Lock, 0), FALSE);
        Try = pTryShared(Lock, 0);
        ok_eq_pointer(Try, Shared);
        if (Try)
            pReleaseSharedEx(Try, 0);
        pReleaseSharedEx(Shared, 0);
        KeLeaveCriticalRegion();

        if (j == 1)
        {
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            Try = pTryShared(Lock, 0);
            ok_eq_pointer(Try, Lock->Locks[Processor % TEST_FANNED_COUNT]);
            if (Try)
                pReleaseSharedEx(Try, 0);
            Distinct = pTryExclusive(Lock, 0);
            ok_eq_ulong(Distinct, (ULONG)TRUE);
            KeLowerIrql(OldIrql);
            if (Distinct)
            {
                KeEnterCriticalRegion();
                pReleaseExclusiveEx(Lock, 0);
                KeLeaveCriticalRegion();
            }
        }
        KeRevertToUserGroupAffinityThread(&OldAffinity);

        pAcquireExclusive(Lock);
        Distinct = 0;
        for (i = 0; i < TEST_FANNED_COUNT; i++)
            if (Lock->Locks[i]->Value & 1)
                Distinct++;
        ok_eq_ulong(Distinct, (ULONG)TEST_FANNED_COUNT);
        ok_eq_int(KeGetCurrentThread()->KernelApcDisable - Baseline, 0);
        ok_eq_pointer(pTryShared(Lock, 0), NULL);
        pReleaseExclusive(Lock);
        Distinct = 0;
        for (i = 0; i < TEST_FANNED_COUNT; i++)
            if (Lock->Locks[i]->Value != 0)
                Distinct++;
        ok_eq_ulong(Distinct, 0UL);
        ok_eq_int(KeGetCurrentThread()->KernelApcDisable - Baseline, 0);

        KeEnterCriticalRegion();
        pAcquireExclusiveEx(Lock, 0);
        pReleaseExclusiveEx(Lock, 0);
        Distinct = pTryExclusive(Lock, 0);
        ok_eq_ulong(Distinct, (ULONG)TRUE);
        if (Distinct)
            pReleaseExclusiveEx(Lock, 0);
        KeLeaveCriticalRegion();
        pFree(Lock);
    }
}
