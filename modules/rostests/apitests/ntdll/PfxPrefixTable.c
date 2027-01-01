/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for PfxInitialize, PfxInsertPrefix, PfxRemovePrefix and PfxFindPrefix
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef VOID (NTAPI *FN_PfxInitialize)(PPREFIX_TABLE);
typedef BOOLEAN (NTAPI *FN_PfxInsertPrefix)(PPREFIX_TABLE, PSTRING, PPREFIX_TABLE_ENTRY);
typedef VOID (NTAPI *FN_PfxRemovePrefix)(PPREFIX_TABLE, PPREFIX_TABLE_ENTRY);
typedef PPREFIX_TABLE_ENTRY (NTAPI *FN_PfxFindPrefix)(PPREFIX_TABLE, PSTRING);

static FN_PfxInitialize pPfxInitialize;
static FN_PfxInsertPrefix pPfxInsertPrefix;
static FN_PfxRemovePrefix pPfxRemovePrefix;
static FN_PfxFindPrefix pPfxFindPrefix;

static
PPREFIX_TABLE_ENTRY
FindName(
    _In_ PPREFIX_TABLE Table,
    _In_ PCSTR Name)
{
    STRING FullName;

    RtlInitString(&FullName, Name);
    return pPfxFindPrefix(Table, &FullName);
}

static
VOID
TestBasicTable(VOID)
{
    PREFIX_TABLE Table;
    PREFIX_TABLE_ENTRY EntryA, EntryAB, EntryCDE, EntryDuplicate, EntryRoot;
    STRING NameA, NameAB, NameCDE, NameDuplicate, NameRoot;
    CHAR DuplicateBuffer[] = "\\a";

    RtlInitString(&NameA, "\\a");
    RtlInitString(&NameAB, "\\a\\b");
    RtlInitString(&NameCDE, "\\c\\d\\e");
    RtlInitString(&NameDuplicate, DuplicateBuffer);
    RtlInitString(&NameRoot, "\\");

    pPfxInitialize(&Table);
    ok(FindName(&Table, "\\a") == NULL, "Empty table returned an entry\n");
    ok(FindName(&Table, "\\") == NULL, "Empty table returned an entry for the root\n");

    ok(pPfxInsertPrefix(&Table, &NameA, &EntryA) == TRUE, "Insert \\a failed\n");
    ok(pPfxInsertPrefix(&Table, &NameAB, &EntryAB) == TRUE, "Insert \\a\\b failed\n");
    ok(pPfxInsertPrefix(&Table, &NameCDE, &EntryCDE) == TRUE, "Insert \\c\\d\\e failed\n");
    ok(pPfxInsertPrefix(&Table, &NameDuplicate, &EntryDuplicate) == FALSE, "Duplicate \\a was inserted\n");

    ok(FindName(&Table, "\\a") == &EntryA, "\\a did not find its own entry\n");
    ok(FindName(&Table, "\\a\\b") == &EntryAB, "\\a\\b did not find its own entry\n");
    ok(FindName(&Table, "\\a\\b\\c") == &EntryAB, "\\a\\b\\c did not find the longest prefix \\a\\b\n");
    ok(FindName(&Table, "\\a\\x") == &EntryA, "\\a\\x did not find the prefix \\a\n");
    ok(FindName(&Table, "\\a\\bc") == &EntryA, "\\a\\bc matched inside a name component\n");
    ok(FindName(&Table, "\\ab") == NULL, "\\ab matched inside a name component\n");
    ok(FindName(&Table, "\\c\\d") == NULL, "\\c\\d matched the longer prefix \\c\\d\\e\n");
    ok(FindName(&Table, "\\c\\d\\e\\f\\g") == &EntryCDE, "\\c\\d\\e\\f\\g did not find \\c\\d\\e\n");
    ok(FindName(&Table, "\\A") == NULL, "\\A matched \\a without case sensitivity\n");
    ok(FindName(&Table, "\\x") == NULL, "\\x matched an entry\n");
    ok(EntryA.Prefix == &NameA, "Entry prefix is %p, expected %p\n", EntryA.Prefix, &NameA);

    ok(pPfxInsertPrefix(&Table, &NameRoot, &EntryRoot) == TRUE, "Insert \\ failed\n");
    ok(FindName(&Table, "\\x\\y") == &EntryRoot, "\\x\\y did not find the root prefix\n");
    ok(FindName(&Table, "\\") == &EntryRoot, "\\ did not find its own entry\n");
    ok(FindName(&Table, "\\a\\b\\c") == &EntryAB, "Root prefix hid the longer prefix \\a\\b\n");

    pPfxRemovePrefix(&Table, &EntryAB);
    ok(FindName(&Table, "\\a\\b\\c") == &EntryA, "\\a\\b\\c did not fall back to \\a after removal\n");
    pPfxRemovePrefix(&Table, &EntryA);
    ok(FindName(&Table, "\\a\\b") == &EntryRoot, "\\a\\b did not fall back to the root after removal\n");
    ok(FindName(&Table, "\\c\\d\\e") == &EntryCDE, "Removal lost \\c\\d\\e\n");
    pPfxRemovePrefix(&Table, &EntryRoot);
    ok(FindName(&Table, "\\a") == NULL, "\\a found an entry in a table without a matching prefix\n");

    ok(pPfxInsertPrefix(&Table, &NameDuplicate, &EntryDuplicate) == TRUE, "Reinsert of \\a after removal failed\n");
    ok(FindName(&Table, "\\a\\b") == &EntryDuplicate, "Reinserted \\a not found\n");
    pPfxRemovePrefix(&Table, &EntryDuplicate);
    pPfxRemovePrefix(&Table, &EntryCDE);
    ok(FindName(&Table, "\\c\\d\\e") == NULL, "Emptied table returned an entry\n");
}

static
VOID
TestManyEntries(VOID)
{
    static const UCHAR Order[] = { 7, 3, 11, 1, 5, 9, 13, 0, 2, 4, 6, 8, 10, 12, 14, 15 };
    PREFIX_TABLE Table;
    PREFIX_TABLE_ENTRY Entries[16];
    STRING Names[16];
    CHAR Buffers[16][8];
    CHAR Lookup[16];
    ULONG Index;

    pPfxInitialize(&Table);
    for (Index = 0; Index < RTL_NUMBER_OF(Order); Index++)
    {
        StringCchPrintfA(Buffers[Order[Index]], sizeof(Buffers[0]), "\\d%02u", Order[Index]);
        RtlInitString(&Names[Order[Index]], Buffers[Order[Index]]);
        ok(pPfxInsertPrefix(&Table, &Names[Order[Index]], &Entries[Order[Index]]) == TRUE,
           "Insert %s failed\n", Buffers[Order[Index]]);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Entries); Index++)
    {
        StringCchPrintfA(Lookup, sizeof(Lookup), "\\d%02lu\\file", Index);
        ok(FindName(&Table, Lookup) == &Entries[Index], "%s did not find its prefix\n", Lookup);
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Entries); Index += 2)
        pPfxRemovePrefix(&Table, &Entries[Index]);

    for (Index = 0; Index < RTL_NUMBER_OF(Entries); Index++)
    {
        StringCchPrintfA(Lookup, sizeof(Lookup), "\\d%02lu", Index);
        if (Index % 2)
            ok(FindName(&Table, Lookup) == &Entries[Index], "%s lost after removing its neighbours\n", Lookup);
        else
            ok(FindName(&Table, Lookup) == NULL, "%s found after its removal\n", Lookup);
    }
}

static
VOID
TestTrailingSeparator(VOID)
{
    PREFIX_TABLE Table;
    PREFIX_TABLE_ENTRY Closed, Open;
    STRING ClosedName, OpenName;

    RtlInitString(&ClosedName, "\\ab\\");
    RtlInitString(&OpenName, "\\ab");
    pPfxInitialize(&Table);
    ok(pPfxInsertPrefix(&Table, &ClosedName, &Closed) == TRUE, "Insert \\ab\\ failed\n");
    ok(FindName(&Table, "\\ab\\") == &Closed, "\\ab\\ did not find its own entry\n");
    ok(FindName(&Table, "\\ab\\q") == NULL, "\\ab\\q matched an entry that ends in a separator\n");
    ok(FindName(&Table, "\\ab") == NULL, "\\ab matched the longer \\ab\\\n");
    ok(pPfxInsertPrefix(&Table, &OpenName, &Open) == TRUE, "Insert \\ab failed\n");
    ok(FindName(&Table, "\\ab") == &Open, "\\ab did not find its own entry\n");
    ok(FindName(&Table, "\\ab\\q\\r") == &Open, "\\ab\\q\\r did not find \\ab\n");
}

static
VOID
TestNodes(VOID)
{
    static const struct
    {
        PCSTR Name;
        CSHORT Components;
    } Cases[] =
    {
        { "\\", 1 }, { "\\a", 2 }, { "\\a\\b", 3 }, { "\\c\\d\\e", 4 }, { "a", 1 }, { "a\\b", 2 }, { "\\a\\", 2 },
    };
    PREFIX_TABLE Table;
    PREFIX_TABLE_ENTRY Entries[RTL_NUMBER_OF(Cases)], *Tree;
    STRING Names[RTL_NUMBER_OF(Cases)];
    ULONG Index, Trees = 0;
    CSHORT Last = MAXSHORT;

    FillMemory(&Table, sizeof(Table), 0xcc);
    pPfxInitialize(&Table);
    ok_hex(Table.NodeTypeCode, 0x200);
    ok_int(Table.NameLength, 0);
    ok_ptr(Table.NextPrefixTree, &Table);

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        PREFIX_TABLE Single;

        FillMemory(&Entries[Index], sizeof(Entries[Index]), 0xcc);
        RtlInitString(&Names[Index], Cases[Index].Name);
        pPfxInitialize(&Single);
        ok(pPfxInsertPrefix(&Single, &Names[Index], &Entries[Index]) == TRUE, "Insert %s failed\n", Cases[Index].Name);
        ok(Entries[Index].NameLength == Cases[Index].Components, "%s has length %d, expected %d\n",
           Cases[Index].Name, Entries[Index].NameLength, Cases[Index].Components);
        ok_hex(Entries[Index].NodeTypeCode, 0x201);
        ok_ptr(Entries[Index].NextPrefixTree, &Single);
        ok_ptr(Single.NextPrefixTree, &Entries[Index]);
    }

    for (Index = 0; Index < 6; ++Index)
        ok(pPfxInsertPrefix(&Table, &Names[Index], &Entries[Index]) == TRUE, "Insert %s failed\n", Cases[Index].Name);

    ok_hex(Entries[4].NodeTypeCode, 0x202);
    ok_ptr(Entries[4].NextPrefixTree, NULL);
    ok_hex(Entries[5].NodeTypeCode, 0x202);
    ok_ptr(Entries[5].NextPrefixTree, NULL);

    for (Tree = Table.NextPrefixTree; Tree != (PPREFIX_TABLE_ENTRY)&Table && Trees < 5; Tree = Tree->NextPrefixTree)
    {
        ok_hex(Tree->NodeTypeCode, 0x201);
        ok(Tree->NameLength < Last, "Tree %lu has length %d after %d\n", Trees, Tree->NameLength, Last);
        ok_ptr(Tree->Links.Parent, &Tree->Links);
        Last = Tree->NameLength;
        ++Trees;
    }
    ok_eq_ulong(Trees, 4);
}

START_TEST(PfxPrefixTable)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pPfxInitialize = (FN_PfxInitialize)GetProcAddress(Ntdll, "PfxInitialize");
    pPfxInsertPrefix = (FN_PfxInsertPrefix)GetProcAddress(Ntdll, "PfxInsertPrefix");
    pPfxRemovePrefix = (FN_PfxRemovePrefix)GetProcAddress(Ntdll, "PfxRemovePrefix");
    pPfxFindPrefix = (FN_PfxFindPrefix)GetProcAddress(Ntdll, "PfxFindPrefix");
    if (!pPfxInitialize || !pPfxInsertPrefix || !pPfxRemovePrefix || !pPfxFindPrefix)
    {
        skip("Pfx prefix table functions are not exported\n");
        return;
    }

    TestBasicTable();
    TestManyEntries();
    TestTrailingSeparator();
    TestNodes();
}
