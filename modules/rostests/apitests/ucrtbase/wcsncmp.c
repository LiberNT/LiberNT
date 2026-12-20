/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test bounded wide string comparisons
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsncmp)
{
    static const wchar_t AfterNullHigh[] = { L'A', 0, 0x8000, 0 };
    static const wchar_t AfterNullLow[] = { L'A', 0, 0x7fff, 0 };
    static const wchar_t ByteLow[] = { 0x00ff, 0 };
    static const wchar_t ByteHigh[] = { 0x0100, 0 };
    static const wchar_t WordLow[] = { 0x7fff, 0 };
    static const wchar_t WordHigh[] = { 0x8000, 0 };
    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
        size_t Count;
        int Sign;
    } Cases[] =
    {
        { L"a", L"b", 0, 0 },
        { L"a", L"ab", 1, 0 },
        { L"a", L"ab", 2, -1 },
        { L"ab", L"a", 2, 1 },
        { AfterNullHigh, AfterNullLow, 4, 0 },
        { ByteLow, ByteHigh, 1, -1 },
        { WordLow, WordHigh, 1, -1 },
        { WordHigh, WordLow, 1, 1 },
    };
    typedef int (__cdecl *CompareFn)(const wchar_t *, const wchar_t *, size_t);
    CompareFn Compare = (CompareFn)GetProcAddress(GetModuleHandleW(L"ucrtbase.dll"), "wcsncmp");

    ok(Compare != NULL, "wcsncmp export is missing\n");
    if (!Compare)
        return;

    for (unsigned int Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        int Result = Compare(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count);
        int Sign = (Result > 0) - (Result < 0);
        ok(Sign == Cases[Index].Sign, "Case %u returned %d, expected sign %d\n",
           Index, Result, Cases[Index].Sign);
    }
}
