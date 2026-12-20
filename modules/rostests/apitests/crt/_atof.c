/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for atof and _wtof
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef double (__cdecl *PFN_ATOF)(const char *);
typedef double (__cdecl *PFN_WTOF)(const wchar_t *);

typedef struct _ATOF_CASE {
    const char *Narrow;
    const wchar_t *Wide;
    double Expected;
} ATOF_CASE;

static const ATOF_CASE Cases[] =
{
    { "0", L"0", 0.0 },
    { "-0", L"-0", -0.0 },
    { "123.5", L"123.5", 123.5 },
    { "+1.25", L"+1.25", 1.25 },
    { " \t\r\n42.5", L" \t\r\n42.5", 42.5 },
    { " -42.25x", L" -42.25x", -42.25 },
    { "abc", L"abc", 0.0 },
    { "+", L"+", 0.0 },
    { "-", L"-", 0.0 },
    { ".5", L".5", 0.5 },
    { "5.", L"5.", 5.0 },
    { "1e3", L"1e3", 1000.0 },
    { "1E-3", L"1E-3", 0.001 },
    { "12 34", L"12 34", 12.0 },
    { "0001.5", L"0001.5", 1.5 },
};

static unsigned long long DoubleBits(double Value)
{
    unsigned long long Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

START_TEST(_atof)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ATOF p_atof = (PFN_ATOF)GetProcAddress(Msvcrt, "atof");
    PFN_WTOF p_wtof = (PFN_WTOF)GetProcAddress(Msvcrt, "_wtof");

    ok(p_atof != NULL, "atof is not exported\n");
    ok(p_wtof != NULL, "_wtof is not exported\n");
    if (!p_atof || !p_wtof)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        double NarrowResult = p_atof(Cases[i].Narrow);
        double WideResult = p_wtof(Cases[i].Wide);

        ok(DoubleBits(NarrowResult) == DoubleBits(Cases[i].Expected),
           "case %u atof bits %I64x, expected %I64x\n",
           i + 1, DoubleBits(NarrowResult), DoubleBits(Cases[i].Expected));
        ok(DoubleBits(WideResult) == DoubleBits(Cases[i].Expected),
           "case %u _wtof bits %I64x, expected %I64x\n",
           i + 1, DoubleBits(WideResult), DoubleBits(Cases[i].Expected));
    }
}
