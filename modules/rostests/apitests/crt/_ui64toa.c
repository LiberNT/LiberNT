/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ui64toa and _ui64tow
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef char *(__cdecl *PFN_UI64TOA)(unsigned long long, char *, int);
typedef wchar_t *(__cdecl *PFN_UI64TOW)(unsigned long long, wchar_t *, int);

typedef struct _UI64TOA_CASE {
    unsigned long long Value;
    int Radix;
    const char *Expected;
} UI64TOA_CASE;

static const UI64TOA_CASE Cases[] =
{
    { 0, 10, "0" },
    { 1, 2, "1" },
    { 10, 10, "10" },
    { 123456789, 36, "21i3v9" },
    { 0x123456789abcdef0ULL, 16, "123456789abcdef0" },
    { 18446744073709551615ULL, 10, "18446744073709551615" },
    { 18446744073709551615ULL, 16, "ffffffffffffffff" },
    { 18446744073709551615ULL, 36, "3w5e11264sgsf" },
    { 18446744073709551615ULL, 2, "1111111111111111111111111111111111111111111111111111111111111111" },
};

START_TEST(_ui64toa)
{
    HMODULE Msvcrt = GetModuleHandleA(TEST_DLL_NAME);
    PFN_UI64TOA p_ui64toa = (PFN_UI64TOA)GetProcAddress(Msvcrt, "_ui64toa");
    PFN_UI64TOW p_ui64tow = (PFN_UI64TOW)GetProcAddress(Msvcrt, "_ui64tow");

    ok(p_ui64toa != NULL, "_ui64toa is not exported\n");
    ok(p_ui64tow != NULL, "_ui64tow is not exported\n");
    if (!p_ui64toa || !p_ui64tow)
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

        NarrowResult = p_ui64toa(Cases[i].Value, Narrow, Cases[i].Radix);
        ok(NarrowResult == Narrow && strcmp(Narrow, Cases[i].Expected) == 0,
           "case %u narrow result <%s>, expected <%s>\n",
           i + 1, NarrowResult ? Narrow : "<null>", Cases[i].Expected);

        WideResult = p_ui64tow(Cases[i].Value, Wide, Cases[i].Radix);
        ok(WideResult == Wide && wcscmp(Wide, ExpectedWide) == 0,
           "case %u wide mismatch\n", i + 1);
    }
}
