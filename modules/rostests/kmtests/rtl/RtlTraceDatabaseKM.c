/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the kernel's trace databases
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndk/rtlfuncs.h>

static
ULONG
NTAPI
FirstEntryHash(
    ULONG Count,
    PVOID *Trace)
{
    return Count ? PtrToUlong(Trace[0]) : 0;
}

static
VOID
FillTrace(
    PVOID *Trace,
    ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
        Trace[i] = UlongToPtr(0x100 * (i + 1));
}

static
VOID
TestTraces(
    ULONG Flags)
{
    PRTL_TRACE_BLOCK Block, Same;
    PRTL_TRACE_DATABASE Database;
    RTL_TRACE_ENUMERATE Enumerate = { 0 };
    static const ULONG Sizes[] = { 0, 2, 3, 1 };
    PVOID Trace[4];
    ULONG i;

    FillTrace(Trace, 4);
    Database = RtlTraceDatabaseCreate(17, 0x10000, Flags, 'crTK', FirstEntryHash);
    ok(Database != NULL, "no database\n");
    if (Database == NULL)
        return;

    ok_eq_ulong(Database->Magic, 0xABCDCCCCUL);
    ok_eq_ulong(Database->NoOfBuckets, 17UL);
    ok(Database->HashFunction == FirstEntryHash, "wrong hash function\n");

    Block = NULL;
    ok_eq_int(RtlTraceDatabaseAdd(Database, 3, Trace, &Block), TRUE);
    ok(Block != NULL, "no block\n");
    if (Block != NULL)
    {
        ok_eq_ulong(Block->Magic, 0xABCDAAAAUL);
        ok_eq_ulong(Block->Count, 1UL);
        ok_eq_ulong(Block->Size, 3UL);
        ok_eq_ulong((ULONG)Block->UserCount, 0UL);
        ok_eq_ulong((ULONG)Block->UserSize, 0UL);
        ok(Block->UserContext == NULL, "context set\n");
        ok(Block->Trace == (PVOID *)(Block + 1), "the trace does not follow its block\n");
        ok(RtlCompareMemory(Block->Trace, Trace, 3 * sizeof(PVOID)) == 3 * sizeof(PVOID), "wrong trace\n");
    }
    ok_eq_int(RtlTraceDatabaseAdd(Database, 3, Trace, &Same), TRUE);
    ok(Same == Block, "the same trace got a second block\n");
    if (Block != NULL)
        ok_eq_ulong(Block->Count, 2UL);
    ok_eq_int(RtlTraceDatabaseAdd(Database, 2, Trace, NULL), TRUE);
    ok_eq_int(RtlTraceDatabaseFind(Database, 3, Trace, &Same), TRUE);
    ok(Same == Block, "found another block\n");
    if (Block != NULL)
        ok_eq_ulong(Block->Count, 2UL);
    ok_eq_int(RtlTraceDatabaseFind(Database, 4, Trace, &Same), FALSE);
    ok(Same == NULL, "a failed find left a block\n");
    ok_eq_int(RtlTraceDatabaseAdd(Database, 1, Trace + 3, NULL), TRUE);
    ok_eq_int(RtlTraceDatabaseAdd(Database, 0, Trace, NULL), TRUE);
    ok_eq_ulong((ULONG)Database->NoOfTraces, 4UL);
    ok_eq_ulong((ULONG)Database->NoOfHits, 2UL);
    ok_eq_int(RtlTraceDatabaseValidate(Database), TRUE);

    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        Block = NULL;
        ok_eq_int(RtlTraceDatabaseEnumerate(Database, &Enumerate, &Block), TRUE);
        if (Block != NULL)
            ok_eq_ulong(Block->Size, Sizes[i]);
    }
    ok(Enumerate.Database == Database, "wrong database\n");
    ok_eq_int(RtlTraceDatabaseEnumerate(Database, &Enumerate, &Block), FALSE);
    ok(Block == NULL, "a block after the last one\n");
    ok_eq_int(RtlTraceDatabaseEnumerate(Database, &Enumerate, &Block), FALSE);
    ok_eq_int(RtlTraceDatabaseDestroy(Database), TRUE);
}

static
VOID
TestLimit(
    ULONG Flags,
    SIZE_T MaximumSize,
    SIZE_T LastSize)
{
    PRTL_TRACE_DATABASE Database;
    PRTL_TRACE_BLOCK Block = NULL;
    PVOID Trace[30] = { 0 };
    ULONG i;

    Database = RtlTraceDatabaseCreate(20, MaximumSize, Flags, 'crTK', NULL);
    ok(Database != NULL, "no database\n");
    if (Database == NULL)
        return;

    for (i = 1; i < 4000; i++)
    {
        Trace[0] = UlongToPtr(i);
        Block = UlongToPtr(1);
        if (!RtlTraceDatabaseAdd(Database, 30, Trace, &Block))
            break;
    }
    ok(i > 1 && i < 4000, "%lu traces fit\n", i);
    ok(Block == NULL, "a failed add left a block\n");
    ok_eq_ulong((ULONG)Database->CurrentSize, (ULONG)LastSize);
    Trace[0] = UlongToPtr(1);
    ok_eq_int(RtlTraceDatabaseAdd(Database, 30, Trace, &Block), TRUE);
    ok_eq_int(RtlTraceDatabaseDestroy(Database), TRUE);
}

static
VOID
TestLock(
    ULONG Flags,
    KIRQL LockedIrql)
{
    PRTL_TRACE_DATABASE Database;
    PVOID Owner, Trace = UlongToPtr(5);
    PRTL_TRACE_BLOCK Block;
    KIRQL Irql;

    Database = RtlTraceDatabaseCreate(20, 0, Flags, 'crTK', NULL);
    ok(Database != NULL, "no database\n");
    if (Database == NULL)
        return;

    ok_eq_ulong(Database->Flags, Flags | 2);
    ok_eq_ulong(Database->Tag, (ULONG)'crTK');
    RtlTraceDatabaseLock(Database);
    Irql = KeGetCurrentIrql();
    Owner = Database->Owner;
    RtlTraceDatabaseUnlock(Database);
    ok_eq_int(Irql, LockedIrql);
    ok(Owner == KeGetCurrentThread(), "the locking thread is not the owner\n");
    ok(Database->Owner == NULL, "an owner after the unlock\n");
    ok_eq_int(KeGetCurrentIrql(), PASSIVE_LEVEL);

    if (LockedIrql == DISPATCH_LEVEL)
    {
        BOOLEAN Added;

        KeRaiseIrql(DISPATCH_LEVEL, &Irql);
        Added = RtlTraceDatabaseAdd(Database, 1, &Trace, NULL);
        KeLowerIrql(Irql);
        ok_eq_int(Added, TRUE);
        ok_eq_int(RtlTraceDatabaseFind(Database, 1, &Trace, &Block), TRUE);
    }
    ok_eq_int(RtlTraceDatabaseDestroy(Database), TRUE);
}

START_TEST(RtlTraceDatabaseKM)
{
    TestLock(0, APC_LEVEL);
    TestLock(4, DISPATCH_LEVEL);
    TestLock(8, APC_LEVEL);
    TestTraces(0);
    TestTraces(4);
    TestLimit(0, 1, PAGE_SIZE);
    TestLimit(4, PAGE_SIZE, 2 * PAGE_SIZE);
}
