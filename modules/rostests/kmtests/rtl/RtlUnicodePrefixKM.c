/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unicode prefix tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

static UNICODE_PREFIX_TABLE Table;
static UNICODE_PREFIX_TABLE_ENTRY Entries[12];
static UNICODE_STRING Names[12];

static VOID
Insert(ULONG Index, PCWSTR Name, BOOLEAN Expected)
{
    BOOLEAN Inserted;

    RtlFillMemory(&Entries[Index], sizeof(Entries[Index]), 0xcc);
    RtlInitUnicodeString(&Names[Index], Name);
    Inserted = RtlInsertUnicodePrefix(&Table, &Names[Index], &Entries[Index]);
    ok(Inserted == Expected, "Insert %lu returned %u\n", Index, Inserted);
}

static LONG
Find(PCWSTR Name, ULONG CaseInsensitiveIndex)
{
    PUNICODE_PREFIX_TABLE_ENTRY Entry;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    Entry = RtlFindUnicodePrefix(&Table, &String, CaseInsensitiveIndex);
    return Entry ? (LONG)(Entry - Entries) : -1;
}

static VOID
CheckOrder(PCSTR What, const LONG *Expected, ULONG Count)
{
    PUNICODE_PREFIX_TABLE_ENTRY Entry = RtlNextUnicodePrefix(&Table, TRUE);
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        ok(Entry == &Entries[Expected[Index]], "%s: entry %lu is %ld, expected %ld\n",
           What, Index, Entry ? (LONG)(Entry - Entries) : -1, Expected[Index]);
        ok(Table.LastNextEntry == Entry, "%s: entry %lu is not the last one returned\n", What, Index);
        Entry = RtlNextUnicodePrefix(&Table, FALSE);
    }
    ok(Entry == NULL, "%s: the enumeration did not end\n", What);
}

static VOID
TestNodes(VOID)
{
    RtlFillMemory(&Table, sizeof(Table), 0xcc);
    RtlInitializeUnicodePrefix(&Table);
    ok_eq_hex((USHORT)Table.NodeTypeCode, 0x800);
    ok_eq_hex((USHORT)Table.NameLength, 0);
    ok_eq_pointer(Table.NextPrefixTree, (PUNICODE_PREFIX_TABLE_ENTRY)&Table);
    ok_eq_pointer(Table.LastNextEntry, NULL);
    ok_eq_long(Find(L"\\ab", 0), -1);

    Insert(0, L"\\ab", TRUE);
    ok_eq_hex((USHORT)Entries[0].NodeTypeCode, 0x801);
    ok_eq_hex((USHORT)Entries[0].NameLength, 2);
    ok_eq_pointer(Entries[0].NextPrefixTree, (PUNICODE_PREFIX_TABLE_ENTRY)&Table);
    ok_eq_pointer(Entries[0].CaseMatch, &Entries[0]);
    ok_eq_pointer(Entries[0].Links.Parent, &Entries[0].Links);
    ok_eq_pointer(Entries[0].Prefix, &Names[0]);

    Insert(1, L"\\AB", TRUE);
    ok_eq_hex((USHORT)Entries[1].NodeTypeCode, 0x803);
    ok_eq_pointer(Entries[1].NextPrefixTree, NULL);
    ok_eq_pointer(Entries[1].CaseMatch, &Entries[0]);
    ok_eq_pointer(Entries[0].CaseMatch, &Entries[1]);
    Insert(2, L"\\Ab", TRUE);
    ok_eq_pointer(Entries[0].CaseMatch, &Entries[2]);
    ok_eq_pointer(Entries[2].CaseMatch, &Entries[1]);

    Insert(3, L"\\x", TRUE);
    ok_eq_hex((USHORT)Entries[3].NodeTypeCode, 0x802);
    ok_eq_pointer(Entries[3].NextPrefixTree, NULL);
    Insert(4, L"\\AB", FALSE);
    Insert(5, L"\\a\\b\\c", TRUE);
    ok_eq_hex((USHORT)Entries[5].NameLength, 4);
    ok_eq_pointer(Table.NextPrefixTree, &Entries[5]);
    Insert(6, L"\\", TRUE);
    ok_eq_hex((USHORT)Entries[6].NameLength, 1);
    ok_eq_pointer(Entries[6].NextPrefixTree, (PUNICODE_PREFIX_TABLE_ENTRY)&Table);
}

static VOID
TestFind(VOID)
{
    static const struct
    {
        PCWSTR Name;
        ULONG CaseInsensitiveIndex;
        LONG Found;
    } Cases[] =
    {
        { L"\\ab", 0, 1 }, { L"\\AB", 0, 1 }, { L"\\aB\\q", 0, 1 }, { L"\\abc", 0, 0 }, { L"\\", 0, 0 },
        { L"\\AB\\CD\\e", 0, 4 }, { L"\\q\\r", 0, 0 }, { L"X\\y", 0, 5 }, { L"xy", 0, -1 }, { L"\\\u00c9", 0, 6 },
        { L"\\ab", 100, 1 }, { L"\\AB", 100, 2 }, { L"\\Ab\\q", 100, 3 }, { L"\\aB", 100, 0 }, { L"\\AB\\cd", 100, 2 },
        { L"\\ab\\cd", 100, 4 }, { L"X\\y", 100, -1 }, { L"x\\y", 100, 5 }, { L"\\\u00c9", 100, 0 },
        { L"\\aB", 2, 1 }, { L"\\AB\\cd", 2, 3 }, { L"\\ab\\CD", 2, 4 }, { L"\\ab\\CD", 4, 4 }, { L"\\ab\\CD", 5, 1 },
        { L"\\\u00c9", 1, 6 },
    };
    ULONG Index;
    LONG Found;

    RtlInitializeUnicodePrefix(&Table);
    Insert(0, L"\\", TRUE);
    Insert(1, L"\\ab", TRUE);
    Insert(2, L"\\AB", TRUE);
    Insert(3, L"\\Ab", TRUE);
    Insert(4, L"\\ab\\cd", TRUE);
    Insert(5, L"x", TRUE);
    Insert(6, L"\\\u00e9", TRUE);
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        Found = Find(Cases[Index].Name, Cases[Index].CaseInsensitiveIndex);
        ok(Found == Cases[Index].Found, "Case %lu: found %ld, expected %ld\n", Index, Found, Cases[Index].Found);
    }

    RtlInitializeUnicodePrefix(&Table);
    Insert(0, L"\\ab\\", TRUE);
    ok_eq_long(Find(L"\\ab\\", 0), 0);
    ok_eq_long(Find(L"\\ab\\q", 0), -1);
    ok_eq_long(Find(L"\\ab", 0), -1);
}

static VOID
TestEnumeration(VOID)
{
    static const LONG One[] = {0}, Three[] = {2, 0, 1}, Trees[] = {3, 2, 0, 1}, Variants[] = {3, 2, 0, 4, 1, 5}, Removed[] = {3, 2, 4, 1, 5};
    static const LONG Last[] = {2, 4, 5};

    RtlInitializeUnicodePrefix(&Table);
    Insert(0, L"\\a", TRUE);
    CheckOrder("One entry", One, RTL_NUMBER_OF(One));
    Insert(1, L"\\b", TRUE);
    Insert(2, L"\\0", TRUE);
    CheckOrder("One tree", Three, RTL_NUMBER_OF(Three));
    Insert(3, L"\\a\\b", TRUE);
    CheckOrder("Two trees", Trees, RTL_NUMBER_OF(Trees));
    Insert(4, L"\\A", TRUE);
    Insert(5, L"x", TRUE);
    CheckOrder("Case variant", Variants, RTL_NUMBER_OF(Variants));

    RtlRemoveUnicodePrefix(&Table, &Entries[0]);
    ok_eq_pointer(Table.LastNextEntry, NULL);
    CheckOrder("Entry with a variant removed", Removed, RTL_NUMBER_OF(Removed));
    ok_eq_long(Find(L"\\a", 0), 4);
    ok_eq_long(Find(L"\\a", 100), -1);
    ok_eq_long(Find(L"\\A", 100), 4);

    RtlRemoveUnicodePrefix(&Table, &Entries[3]);
    RtlRemoveUnicodePrefix(&Table, &Entries[1]);
    CheckOrder("Whole tree removed", Last, RTL_NUMBER_OF(Last));

    RtlRemoveUnicodePrefix(&Table, &Entries[2]);
    RtlRemoveUnicodePrefix(&Table, &Entries[4]);
    RtlRemoveUnicodePrefix(&Table, &Entries[5]);
    ok_eq_pointer(Table.NextPrefixTree, (PUNICODE_PREFIX_TABLE_ENTRY)&Table);
}

START_TEST(RtlUnicodePrefixKM)
{
    TestNodes();
    TestFind();
    TestEnumeration();
}
