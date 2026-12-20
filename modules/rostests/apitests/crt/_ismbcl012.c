/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcl0, _ismbcl1, _ismbcl2 and their locale-aware forms
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcl_l)(unsigned int, _locale_t);
static PFN_ismbcl_l p_ismbcl0_l;
static PFN_ismbcl_l p_ismbcl1_l;
static PFN_ismbcl_l p_ismbcl2_l;
static int TestCase;

typedef struct _LEVEL_CASE {
    unsigned int Ch;
    int Expected;
} LEVEL_CASE;

static void
Check(PFN_ismbcl_l Function, int Level, unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = Function(Ch, Locale);
    trace("case %d level %d ch %x result %d\n", CaseNo, Level, Ch, Result);
    ok(Result == Expected, "case %d level %d ch %x result %d, expected %d\n", CaseNo, Level, Ch, Result, Expected);
}

static void
RunCases(PFN_ismbcl_l Function, int Level, const LEVEL_CASE *Cases, unsigned int Count, _locale_t Locale, int UseCaseExpected)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check(Function, Level, Cases[i].Ch, Locale, UseCaseExpected ? Cases[i].Expected : 0);
}

static const LEVEL_CASE L0Cases[] =
{
    { 0x0, 0 },
    { 0x20, 0 },
    { 0xa1, 0 },
    { 0x813f, 0 },
    { 0x8140, 1 },
    { 0x8141, 1 },
    { 0x817e, 1 },
    { 0x817f, 0 },
    { 0x8180, 1 },
    { 0x81ff, 0 },
    { 0x8200, 0 },
    { 0x889d, 1 },
    { 0x889e, 1 },
    { 0x889f, 0 },
    { 0x8100, 0 },
    { 0x81, 0 },
};

static const LEVEL_CASE L1Cases[] =
{
    { 0x0, 0 },
    { 0x20, 0 },
    { 0xa1, 0 },
    { 0x889e, 0 },
    { 0x889f, 1 },
    { 0x88a0, 1 },
    { 0x88ff, 0 },
    { 0x8900, 0 },
    { 0x9871, 1 },
    { 0x9872, 1 },
    { 0x9873, 0 },
    { 0x98ff, 0 },
    { 0x8800, 0 },
    { 0x88, 0 },
};

static const LEVEL_CASE L2Cases[] =
{
    { 0x0, 0 },
    { 0x20, 0 },
    { 0xa1, 0 },
    { 0x989e, 0 },
    { 0x989f, 1 },
    { 0x98a0, 1 },
    { 0x98ff, 0 },
    { 0x9900, 0 },
    { 0xea9d, 1 },
    { 0xea9e, 1 },
    { 0xea9f, 1 },
    { 0xeaa4, 1 },
    { 0xeaa5, 0 },
    { 0x9800, 0 },
    { 0x98, 0 },
};

START_TEST(_ismbcl012)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");

    p_ismbcl0_l = (PFN_ismbcl_l)GetProcAddress(Msvcrt, "_ismbcl0_l");
    p_ismbcl1_l = (PFN_ismbcl_l)GetProcAddress(Msvcrt, "_ismbcl1_l");
    p_ismbcl2_l = (PFN_ismbcl_l)GetProcAddress(Msvcrt, "_ismbcl2_l");
    ok(p_ismbcl0_l != NULL, "_ismbcl0_l is not exported\n");
    ok(p_ismbcl1_l != NULL, "_ismbcl1_l is not exported\n");
    ok(p_ismbcl2_l != NULL, "_ismbcl2_l is not exported\n");
    if (!p_ismbcl0_l || !p_ismbcl1_l || !p_ismbcl2_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    RunCases(p_ismbcl0_l, 0, L0Cases, ARRAY_SIZE(L0Cases), CLocale, 0);
    RunCases(p_ismbcl1_l, 1, L1Cases, ARRAY_SIZE(L1Cases), CLocale, 0);
    RunCases(p_ismbcl2_l, 2, L2Cases, ARRAY_SIZE(L2Cases), CLocale, 0);
    RunCases(p_ismbcl0_l, 0, L0Cases, ARRAY_SIZE(L0Cases), JapaneseLocale, 1);
    RunCases(p_ismbcl1_l, 1, L1Cases, ARRAY_SIZE(L1Cases), JapaneseLocale, 1);
    RunCases(p_ismbcl2_l, 2, L2Cases, ARRAY_SIZE(L2Cases), JapaneseLocale, 1);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    RunCases(p_ismbcl0_l, 0, L0Cases, ARRAY_SIZE(L0Cases), NULL, 0);
    RunCases(p_ismbcl1_l, 1, L1Cases, ARRAY_SIZE(L1Cases), NULL, 0);
    RunCases(p_ismbcl2_l, 2, L2Cases, ARRAY_SIZE(L2Cases), NULL, 0);
    ok(_ismbcl0(0x8140) == 0, "_ismbcl0 wrapper default-codepage packed failed\n");
    ok(_ismbcl1(0x889f) == 0, "_ismbcl1 wrapper default-codepage packed failed\n");
    ok(_ismbcl2(0x989f) == 0, "_ismbcl2 wrapper default-codepage packed failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
