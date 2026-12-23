/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ultoa and _ultow
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_ULTOA)(unsigned long, char *, int);
typedef wchar_t *(__cdecl *PFN_ULTOW)(unsigned long, wchar_t *, int);

typedef struct _ULTOA_CASE {
    unsigned long Value;
    int Radix;
    const char *Expected;
} ULTOA_CASE;

static const ULTOA_CASE Cases[] =
{
    { 0, 10, "0" },
    { 1, 2, "1" },
    { 10, 10, "10" },
    { 123456789, 36, "21i3v9" },
    { 0x12345678UL, 16, "12345678" },
    { 4294967295UL, 10, "4294967295" },
    { 4294967295UL, 16, "ffffffff" },
    { 4294967295UL, 36, "1z141z3" },
    { 4294967295UL, 2, "11111111111111111111111111111111" },
};

START_TEST(_ultoa)
{
    HMODULE Msvcrt = GetModuleHandleA(TEST_DLL_NAME);
    PFN_ULTOA p_ultoa = (PFN_ULTOA)GetProcAddress(Msvcrt, "_ultoa");
    PFN_ULTOW p_ultow = (PFN_ULTOW)GetProcAddress(Msvcrt, "_ultow");

    ok(p_ultoa != NULL, "_ultoa is not exported\n");
    ok(p_ultow != NULL, "_ultow is not exported\n");
    if (!p_ultoa || !p_ultow)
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

        NarrowResult = p_ultoa(Cases[i].Value, Narrow, Cases[i].Radix);
        ok(NarrowResult == Narrow && strcmp(Narrow, Cases[i].Expected) == 0,
           "case %u narrow result <%s>, expected <%s>\n",
           i + 1, NarrowResult ? Narrow : "<null>", Cases[i].Expected);

        WideResult = p_ultow(Cases[i].Value, Wide, Cases[i].Radix);
        ok(WideResult == Wide && wcscmp(Wide, ExpectedWide) == 0,
           "case %u wide mismatch\n", i + 1);
    }
}
