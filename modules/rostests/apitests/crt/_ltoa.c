/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ltoa and _ltow
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_LTOA)(long, char *, int);
typedef wchar_t *(__cdecl *PFN_LTOW)(long, wchar_t *, int);

typedef struct _LTOA_CASE {
    long Value;
    int Radix;
    const char *ExpectedNarrow;
    const wchar_t *ExpectedWide;
} LTOA_CASE;

static const LTOA_CASE Cases[] =
{
    { 0, 10, "0", L"0" },
    { 1, 10, "1", L"1" },
    { -1, 10, "-1", L"-1" },
    { 123, 10, "123", L"123" },
    { -123, 10, "-123", L"-123" },
    { 2147483647L, 10, "2147483647", L"2147483647" },
    { -2147483647L - 1, 10, "-2147483648", L"-2147483648" },
    { 255, 16, "ff", L"ff" },
    { -1, 16, "ffffffff", L"ffffffff" },
    { -2147483647L - 1, 16, "80000000", L"80000000" },
    { 5, 2, "101", L"101" },
    { -1, 2, "11111111111111111111111111111111", L"11111111111111111111111111111111" },
    { 64, 8, "100", L"100" },
    { 35, 36, "z", L"z" },
    { 36, 36, "10", L"10" },
    { 123, 7, "234", L"234" },
    { 5, 3, "12", L"12" },
};

START_TEST(_ltoa)
{
    HMODULE Msvcrt = GetModuleHandleA(TEST_DLL_NAME);
    PFN_LTOA p_ltoa = (PFN_LTOA)GetProcAddress(Msvcrt, "_ltoa");
    PFN_LTOW p_ltow = (PFN_LTOW)GetProcAddress(Msvcrt, "_ltow");

    ok(p_ltoa != NULL, "_ltoa is not exported\n");
    ok(p_ltow != NULL, "_ltow is not exported\n");
    if (!p_ltoa || !p_ltow)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char Narrow[80];
        wchar_t Wide[80];
        char *NarrowResult;
        wchar_t *WideResult;

        memset(Narrow, 0xa5, sizeof(Narrow));
        memset(Wide, 0xa5, sizeof(Wide));
        NarrowResult = p_ltoa(Cases[i].Value, Narrow, Cases[i].Radix);
        WideResult = p_ltow(Cases[i].Value, Wide, Cases[i].Radix);

        ok(NarrowResult == Narrow, "case %u _ltoa returned %p, expected %p\n",
           i + 1, NarrowResult, Narrow);
        ok(strcmp(Narrow, Cases[i].ExpectedNarrow) == 0,
           "case %u _ltoa produced %s, expected %s\n",
           i + 1, Narrow, Cases[i].ExpectedNarrow);
        ok(WideResult == Wide, "case %u _ltow returned %p, expected %p\n",
           i + 1, WideResult, Wide);
        ok(wcscmp(Wide, Cases[i].ExpectedWide) == 0,
           "case %u _ltow mismatch for value %ld radix %d\n",
           i + 1, Cases[i].Value, Cases[i].Radix);
    }
}
