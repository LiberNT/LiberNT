/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _itoa and _itow
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_ITOA)(int, char *, int);
typedef wchar_t *(__cdecl *PFN_ITOW)(int, wchar_t *, int);

typedef struct _ITOA_CASE {
    int Value;
    int Radix;
    const char *Expected;
} ITOA_CASE;

static const ITOA_CASE Cases[] =
{
    { 0, 10, "0" },
    { 1, 2, "1" },
    { 123, 10, "123" },
    { -123, 10, "-123" },
    { 123456789, 36, "21i3v9" },
    { 255, 16, "ff" },
    { 255, 2, "11111111" },
    { -1, 16, "ffffffff" },
    { -2147483647 - 1, 10, "-2147483648" },
    { -2147483647 - 1, 16, "80000000" },
    { 2147483647, 10, "2147483647" },
};

START_TEST(_itoa)
{
    HMODULE Msvcrt = GetModuleHandleA(TEST_DLL_NAME);
    PFN_ITOA p_itoa = (PFN_ITOA)GetProcAddress(Msvcrt, "_itoa");
    PFN_ITOW p_itow = (PFN_ITOW)GetProcAddress(Msvcrt, "_itow");

    ok(p_itoa != NULL, "_itoa is not exported\n");
    ok(p_itow != NULL, "_itow is not exported\n");
    if (!p_itoa || !p_itow)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char Narrow[80];
        wchar_t Wide[80], ExpectedWide[80];
        char *NarrowResult;
        wchar_t *WideResult;

        memset(Narrow, 'X', sizeof(Narrow));
        memset(Wide, 'X', sizeof(Wide));
        for (unsigned int j = 0; j < strlen(Cases[i].Expected) + 1; j++)
            ExpectedWide[j] = Cases[i].Expected[j];

        NarrowResult = p_itoa(Cases[i].Value, Narrow, Cases[i].Radix);
        ok(NarrowResult == Narrow && strcmp(Narrow, Cases[i].Expected) == 0,
           "case %u narrow result <%s>, expected <%s>\n",
           i + 1, NarrowResult ? Narrow : "<null>", Cases[i].Expected);

        WideResult = p_itow(Cases[i].Value, Wide, Cases[i].Radix);
        ok(WideResult == Wide && wcscmp(Wide, ExpectedWide) == 0,
           "case %u wide mismatch\n", i + 1);
    }
}
