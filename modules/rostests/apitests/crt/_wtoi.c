/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _wtoi and _wtol
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef int (__cdecl *PFN_WTOI)(const wchar_t *);
typedef long (__cdecl *PFN_WTOL)(const wchar_t *);

typedef struct _WTOI_CASE {
    const wchar_t *Input;
    long Expected;
} WTOI_CASE;

static const WTOI_CASE Cases[] =
{
    { L"0", 0 },
    { L"123", 123 },
    { L"-123", -123 },
    { L"+123", 123 },
    { L" \t\r\n42", 42 },
    { L" -42x", -42 },
    { L"abc", 0 },
    { L"+", 0 },
    { L"-", 0 },
    { L"  +000123abc", 123 },
    { L"000", 0 },
    { L"12 34", 12 },
    { L"2147483647", 2147483647L },
    { L"-2147483648", -2147483647L - 1 },
};

START_TEST(_wtoi)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_WTOI p_wtoi = (PFN_WTOI)GetProcAddress(Msvcrt, "_wtoi");
    PFN_WTOL p_wtol = (PFN_WTOL)GetProcAddress(Msvcrt, "_wtol");

    ok(p_wtoi != NULL, "_wtoi is not exported\n");
    ok(p_wtol != NULL, "_wtol is not exported\n");
    if (!p_wtoi || !p_wtol)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        int IntResult = p_wtoi(Cases[i].Input);
        long LongResult = p_wtol(Cases[i].Input);

        ok(IntResult == (int)Cases[i].Expected,
           "case %u _wtoi result %d, expected %ld\n", i + 1, IntResult, Cases[i].Expected);
        ok(LongResult == Cases[i].Expected,
           "case %u _wtol result %ld, expected %ld\n", i + 1, LongResult, Cases[i].Expected);
    }
}
