/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the strong enumeration of dynamic hash tables exported by ntdll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ENTRY_COUNT 5

typedef BOOLEAN (NTAPI *PCREATE_HASH_TABLE)(PRTL_DYNAMIC_HASH_TABLE *, ULONG, ULONG);
typedef VOID (NTAPI *PDELETE_HASH_TABLE)(PRTL_DYNAMIC_HASH_TABLE);
typedef BOOLEAN (NTAPI *PINSERT_ENTRY_HASH_TABLE)(PRTL_DYNAMIC_HASH_TABLE, PRTL_DYNAMIC_HASH_TABLE_ENTRY, ULONG_PTR, PRTL_DYNAMIC_HASH_TABLE_CONTEXT);
typedef BOOLEAN (NTAPI *PREMOVE_ENTRY_HASH_TABLE)(PRTL_DYNAMIC_HASH_TABLE, PRTL_DYNAMIC_HASH_TABLE_ENTRY, PRTL_DYNAMIC_HASH_TABLE_CONTEXT);
typedef BOOLEAN (NTAPI *PINIT_STRONG_ENUMERATION)(PRTL_DYNAMIC_HASH_TABLE, PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR);
typedef PRTL_DYNAMIC_HASH_TABLE_ENTRY (NTAPI *PSTRONGLY_ENUMERATE_ENTRY)(PRTL_DYNAMIC_HASH_TABLE, PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR);
typedef VOID (NTAPI *PEND_STRONG_ENUMERATION)(PRTL_DYNAMIC_HASH_TABLE, PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR);

static PVOID
GetNtdllExport(
    _In_ PCSTR Name)
{
    PVOID Routine = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), Name);

    ok(Routine != NULL, "ntdll does not export %s\n", Name);
    return Routine;
}

START_TEST(RtlStrongEnumerationHashTable)
{
    PCREATE_HASH_TABLE CreateTable = (PCREATE_HASH_TABLE)GetNtdllExport("RtlCreateHashTable");
    PDELETE_HASH_TABLE DeleteTable = (PDELETE_HASH_TABLE)GetNtdllExport("RtlDeleteHashTable");
    PINSERT_ENTRY_HASH_TABLE InsertEntry = (PINSERT_ENTRY_HASH_TABLE)GetNtdllExport("RtlInsertEntryHashTable");
    PREMOVE_ENTRY_HASH_TABLE RemoveEntry = (PREMOVE_ENTRY_HASH_TABLE)GetNtdllExport("RtlRemoveEntryHashTable");
    PINIT_STRONG_ENUMERATION InitStrong = (PINIT_STRONG_ENUMERATION)GetNtdllExport("RtlInitStrongEnumerationHashTable");
    PSTRONGLY_ENUMERATE_ENTRY EnumerateStrong = (PSTRONGLY_ENUMERATE_ENTRY)GetNtdllExport("RtlStronglyEnumerateEntryHashTable");
    PEND_STRONG_ENUMERATION EndStrong = (PEND_STRONG_ENUMERATION)GetNtdllExport("RtlEndStrongEnumerationHashTable");
    RTL_DYNAMIC_HASH_TABLE_ENTRY Entries[ENTRY_COUNT];
    RTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator;
    PRTL_DYNAMIC_HASH_TABLE_ENTRY Entry;
    PRTL_DYNAMIC_HASH_TABLE Table = NULL;
    ULONG Seen[ENTRY_COUNT] = { 0 };
    ULONG Index, Returned = 0, Strays = 0;

    if (CreateTable == NULL || DeleteTable == NULL || InsertEntry == NULL || RemoveEntry == NULL ||
        InitStrong == NULL || EnumerateStrong == NULL || EndStrong == NULL)
    {
        return;
    }

    ok(CreateTable(&Table, 0, 0) != FALSE, "RtlCreateHashTable failed\n");
    if (Table == NULL)
        return;

    for (Index = 0; Index < ENTRY_COUNT; ++Index)
        ok(InsertEntry(Table, &Entries[Index], Index + 1, NULL) != FALSE, "Insert %lu failed\n", Index);
    ok_long(Table->NumEntries, ENTRY_COUNT);

    ok(InitStrong(Table, &Enumerator) != FALSE, "RtlInitStrongEnumerationHashTable failed\n");
    while ((Entry = EnumerateStrong(Table, &Enumerator)) != NULL)
    {
        ++Returned;
        if (Entry < &Entries[0] || Entry >= &Entries[ENTRY_COUNT])
        {
            ++Strays;
            continue;
        }
        Index = (ULONG)(Entry - &Entries[0]);
        ++Seen[Index];
        ok(Entry->Signature == Index + 1, "Entry %lu has signature %Iu\n", Index, (size_t)Entry->Signature);
        if (Returned > 2 * ENTRY_COUNT)
            break;
    }
    ok_long(Returned, ENTRY_COUNT);
    ok_long(Strays, 0);
    for (Index = 0; Index < ENTRY_COUNT; ++Index)
        ok(Seen[Index] == 1, "Entry %lu was returned %lu times\n", Index, Seen[Index]);
    ok(EnumerateStrong(Table, &Enumerator) == NULL, "The enumeration did not stay at its end\n");
    EndStrong(Table, &Enumerator);
    ok_long(Table->NumEntries, ENTRY_COUNT);

    for (Index = 0; Index < ENTRY_COUNT; ++Index)
        ok(RemoveEntry(Table, &Entries[Index], NULL) != FALSE, "Remove %lu failed\n", Index);
    ok_long(Table->NumEntries, 0);
    DeleteTable(Table);
}
