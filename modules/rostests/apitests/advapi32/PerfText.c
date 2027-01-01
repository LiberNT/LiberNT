/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the names and explanations of the performance counters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const DWORD ObjectIndexes[] = { 2, 4, 230, 232, 234, 236, 238 };

static BOOL FindText(const WCHAR *Table, DWORD Index)
{
    while (*Table)
    {
        DWORD Current = wcstoul(Table, NULL, 10);

        Table += wcslen(Table) + 1;
        if (Current == Index)
            return *Table != 0;
        Table += wcslen(Table) + 1;
    }
    return FALSE;
}

static void CheckTable(HKEY Key, const WCHAR *Name, DWORD Offset)
{
    DWORD Size = 0, Full, Type = 0xdead, Small = 10, i;
    BYTE Guard[16];
    WCHAR *Table;
    LONG Err;

    Err = RegQueryValueExW(Key, Name, NULL, &Type, NULL, &Size);
    ok(Err == ERROR_SUCCESS, "%p %S: error %ld\n", Key, Name, Err);
    ok(Type == REG_MULTI_SZ, "%p %S: type %lu\n", Key, Name, Type);
    ok(Size > 1000, "%p %S: size %lu\n", Key, Name, Size);
    if (Err != ERROR_SUCCESS || Type != REG_MULTI_SZ)
        return;

    memset(Guard, 0x55, sizeof(Guard));
    Type = 0xdead;
    Err = RegQueryValueExW(Key, Name, NULL, &Type, Guard, &Small);
    ok(Err == ERROR_MORE_DATA, "%p %S: error %ld\n", Key, Name, Err);
    ok(Type == REG_MULTI_SZ, "%p %S: type %lu\n", Key, Name, Type);
    ok(Small == Size, "%p %S: size %lu instead of %lu\n", Key, Name, Small, Size);
    ok(Guard[10] == 0x55, "%p %S: written behind the buffer\n", Key, Name);

    Table = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + 2 * sizeof(WCHAR));
    if (!Table)
    {
        skip("no memory\n");
        return;
    }
    Full = Size;
    Err = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)Table, &Full);
    ok(Err == ERROR_SUCCESS, "%p %S: error %ld\n", Key, Name, Err);
    ok(Full == Size, "%p %S: size %lu instead of %lu\n", Key, Name, Full, Size);
    for (i = 0; i < ARRAYSIZE(ObjectIndexes); i++)
        ok(FindText(Table, ObjectIndexes[i] + Offset), "%p %S: no text %lu\n", Key, Name, ObjectIndexes[i] + Offset);
    ok(FindText(Table, 2) == !Offset, "%p %S: wrong table\n", Key, Name);
    HeapFree(GetProcessHeap(), 0, Table);
}

START_TEST(PerfText)
{
    static const WCHAR *const Names[] = { L"Counter 009", L"counter 009", L"Counter 9", L"Counter" };
    static const WCHAR *const Explanations[] =
    {
        L"Explain 009", L"EXPLAIN 009", L"Explain 9", L"Explain", L"Explain009", L"ExplainX", L"Explain 009 x",
        L"Explain  009", L"Help 009", L"Help"
    };
    static const WCHAR *const Missing[] = { L"Counter 409", L"Counter 00C", L"Explain 409", L"Explain 1033", L"Explain 00C" };
    static HKEY const TextKeys[] = { HKEY_PERFORMANCE_TEXT, HKEY_PERFORMANCE_NLSTEXT };
    DWORD i, Size, Type;
    BYTE Buffer[64];
    LONG Err;

    for (i = 0; i < ARRAYSIZE(Names); i++)
        CheckTable(HKEY_PERFORMANCE_DATA, Names[i], 0);
    for (i = 0; i < ARRAYSIZE(Explanations); i++)
        CheckTable(HKEY_PERFORMANCE_DATA, Explanations[i], 1);
    for (i = 0; i < ARRAYSIZE(TextKeys); i++)
    {
        CheckTable(TextKeys[i], L"Counter", 0);
        CheckTable(TextKeys[i], L"Explain", 1);
        CheckTable(TextKeys[i], L"Explain 009", 1);
        CheckTable(TextKeys[i], L"Help", 1);
    }

    for (i = 0; i < ARRAYSIZE(Missing); i++)
    {
        Size = 0;
        Type = 0xdead;
        Err = RegQueryValueExW(HKEY_PERFORMANCE_DATA, Missing[i], NULL, &Type, NULL, &Size);
        ok(Err == ERROR_FILE_NOT_FOUND, "%S: error %ld\n", Missing[i], Err);
        ok(Type == REG_MULTI_SZ, "%S: type %lu\n", Missing[i], Type);
        ok(Size == 0, "%S: size %lu\n", Missing[i], Size);

        Size = sizeof(Buffer);
        Type = 0xdead;
        Err = RegQueryValueExW(HKEY_PERFORMANCE_DATA, Missing[i], NULL, &Type, Buffer, &Size);
        ok(Err == ERROR_FILE_NOT_FOUND, "%S: error %ld\n", Missing[i], Err);
        ok(Type == REG_MULTI_SZ, "%S: type %lu\n", Missing[i], Type);
        ok(Size == sizeof(Buffer), "%S: size %lu\n", Missing[i], Size);
    }

    Size = 0;
    Type = 0xdead;
    Err = RegQueryValueExW(HKEY_PERFORMANCE_DATA, L"Explai", NULL, &Type, NULL, &Size);
    ok(Err == ERROR_MORE_DATA, "error %ld\n", Err);
    ok(Type == REG_BINARY, "type %lu\n", Type);
    RegCloseKey(HKEY_PERFORMANCE_DATA);
}
