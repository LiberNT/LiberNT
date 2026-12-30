/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Auto-expand push lock behavior
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct _TEST_AUTO_EXPAND_LOCK
{
    ULONG_PTR LocalLock;
    ULONG State;
    ULONG Stats;
} TEST_AUTO_EXPAND_LOCK, *PTEST_AUTO_EXPAND_LOCK;

typedef SIZE_T (NTAPI *PSIZE_OF)(VOID);
typedef VOID (NTAPI *PLOCK_FLAGS)(PTEST_AUTO_EXPAND_LOCK, ULONG);
typedef PVOID (NTAPI *PACQUIRE_SHARED)(PTEST_AUTO_EXPAND_LOCK, ULONG);
typedef VOID (NTAPI *PRELEASE_SHARED)(PVOID, ULONG);
typedef BOOLEAN (NTAPI *PTRY_EXCLUSIVE)(PTEST_AUTO_EXPAND_LOCK, ULONG);
typedef PTEST_AUTO_EXPAND_LOCK (NTAPI *PALLOCATE)(ULONG);
typedef VOID (NTAPI *PLOCK)(PTEST_AUTO_EXPAND_LOCK);

static SHORT ApcDisableDelta(SHORT Baseline)
{
    return (SHORT)(KeGetCurrentThread()->KernelApcDisable - Baseline);
}

static PVOID Routine(PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

START_TEST(ExAutoExpandPushLock)
{
    PSIZE_OF SizeOf = Routine(L"ExSizeOfAutoExpandPushLock");
    PLOCK_FLAGS Initialize = Routine(L"ExInitializeAutoExpandPushLock");
    PLOCK_FLAGS AcquireExclusive = Routine(L"ExAcquireAutoExpandPushLockExclusive");
    PLOCK_FLAGS ReleaseExclusive = Routine(L"ExReleaseAutoExpandPushLockExclusive");
    PACQUIRE_SHARED AcquireShared = Routine(L"ExAcquireAutoExpandPushLockShared");
    PRELEASE_SHARED ReleaseShared = Routine(L"ExReleaseAutoExpandPushLockShared");
    PTRY_EXCLUSIVE TryExclusive = Routine(L"ExTryAcquireAutoExpandPushLockExclusive");
    PACQUIRE_SHARED TryShared = Routine(L"ExTryAcquireAutoExpandPushLockShared");
    PALLOCATE Allocate = Routine(L"ExAllocateAutoExpandPushLock");
    PLOCK Free = Routine(L"ExFreeAutoExpandPushLock");
    PLOCK Cleanup = Routine(L"ExCleanupAutoExpandPushLock");
    TEST_AUTO_EXPAND_LOCK Lock;
    PTEST_AUTO_EXPAND_LOCK Allocated;
    PVOID Token, Token2;
    SHORT Baseline = KeGetCurrentThread()->KernelApcDisable;

    if (!SizeOf || !Initialize || !AcquireExclusive || !ReleaseExclusive || !AcquireShared || !ReleaseShared ||
        !TryExclusive || !TryShared || !Allocate || !Free || !Cleanup)
    {
        skip(FALSE, "auto-expand push lock exports missing\n");
        return;
    }
    ok_eq_size(SizeOf(), sizeof(TEST_AUTO_EXPAND_LOCK));

    RtlFillMemory(&Lock, sizeof(Lock), 0xcc);
    Initialize(&Lock, 0);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_ulong(Lock.State, 4UL);
    ok_eq_ulong(Lock.Stats, 0UL);
    RtlFillMemory(&Lock, sizeof(Lock), 0xcc);
    Initialize(&Lock, 1);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_ulong(Lock.State, 0UL);
    ok_eq_ulong(Lock.Stats, 0UL);

    Initialize(&Lock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    Token = AcquireShared(&Lock, 0);
    ok_eq_pointer(Token, (PVOID)((ULONG_PTR)&Lock | 3));
    ok_eq_ulongptr(Lock.LocalLock, 0x11);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    Token2 = AcquireShared(&Lock, 0);
    ok_eq_pointer(Token2, (PVOID)((ULONG_PTR)&Lock | 3));
    ok_eq_ulongptr(Lock.LocalLock, 0x21);
    ok_eq_bool(TryExclusive(&Lock, 0), FALSE);
    ReleaseShared(Token2, 0);
    ok_eq_ulongptr(Lock.LocalLock, 0x11);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    ReleaseShared(Token, 0);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), 0);

    KeEnterCriticalRegion();
    Token = AcquireShared(&Lock, 2);
    ok_eq_pointer(Token, (PVOID)((ULONG_PTR)&Lock | 1));
    ok_eq_ulongptr(Lock.LocalLock, 0x11);
    ReleaseShared(Token, 0);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), -1);
    KeLeaveCriticalRegion();
    ok_eq_int(ApcDisableDelta(Baseline), 0);

    AcquireExclusive(&Lock, 0);
    ok_eq_ulongptr(Lock.LocalLock, 1);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    ok_eq_pointer(TryShared(&Lock, 0), NULL);
    ok_eq_bool(TryExclusive(&Lock, 0), FALSE);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    ReleaseExclusive(&Lock, 0);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), 0);

    KeEnterCriticalRegion();
    AcquireExclusive(&Lock, 2);
    ok_eq_ulongptr(Lock.LocalLock, 1);
    ReleaseExclusive(&Lock, 2);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), -1);
    KeLeaveCriticalRegion();

    ok_eq_bool(TryExclusive(&Lock, 0), TRUE);
    ok_eq_ulongptr(Lock.LocalLock, 1);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    ReleaseExclusive(&Lock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    Token = TryShared(&Lock, 0);
    ok_eq_pointer(Token, (PVOID)((ULONG_PTR)&Lock | 3));
    ok_eq_ulongptr(Lock.LocalLock, 0x11);
    ok_eq_pointer(TryShared(&Lock, 2), (PVOID)((ULONG_PTR)&Lock | 1));
    ok_eq_ulongptr(Lock.LocalLock, 0x21);
    ReleaseShared((PVOID)((ULONG_PTR)&Lock | 1), 2);
    ReleaseShared(Token, 0);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_int(ApcDisableDelta(Baseline), 0);
    Cleanup(&Lock);
    ok_eq_ulongptr(Lock.LocalLock, 0);
    ok_eq_ulong(Lock.State, 4UL);

    Allocated = Allocate(0);
    ok(Allocated != NULL, "paged allocation failed\n");
    if (Allocated)
    {
        ok_eq_ulongptr(Allocated->LocalLock, 0);
        ok_eq_ulong(Allocated->State, 4UL);
        ok_eq_ulong(Allocated->Stats, 0UL);
        Free(Allocated);
    }
    Allocated = Allocate(1);
    ok(Allocated != NULL, "nonpaged allocation failed\n");
    if (Allocated)
    {
        ok_eq_ulong(Allocated->State, 0UL);
        Token = AcquireShared(Allocated, 0);
        ReleaseShared(Token, 0);
        Free(Allocated);
    }
}
