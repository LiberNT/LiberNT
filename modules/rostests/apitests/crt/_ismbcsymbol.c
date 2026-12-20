/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcsymbol and _ismbcsymbol_l
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcsymbol_l)(unsigned int, _locale_t);
static PFN_ismbcsymbol_l p_ismbcsymbol_l;
static int TestCase;

typedef struct _SYMBOL_CASE {
    unsigned int Ch;
    int Expected;
} SYMBOL_CASE;

static void
Check(unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_ismbcsymbol_l(Ch, Locale);
    trace("case %d ch %x result %d\n", CaseNo, Ch, Result);
    ok(Result == Expected, "case %d ch %x result %d, expected %d\n", CaseNo, Ch, Result, Expected);
}

static void
RunCases(const SYMBOL_CASE *Cases, unsigned int Count, _locale_t Locale)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check(Cases[i].Ch, Locale, Cases[i].Expected);
}

static const SYMBOL_CASE CommonCases[] =
{
    { 0x00, 0 },
    { 'A', 0 },
    { 'a', 0 },
    { '0', 0 },
    { '9', 0 },
    { ' ', 0 },
    { '_', 0 },
    { '@', 0 },
    { '!', 0 },
    { '~', 0 },
    { '+', 0 },
    { '=', 0 },
    { '<', 0 },
    { '>', 0 },
    { '$', 0 },
    { '%', 0 },
    { '&', 0 },
    { '*', 0 },
    { '^', 0 },
    { '|', 0 },
    { '/', 0 },
    { '\\', 0 },
    { '?', 0 },
    { '\t', 0 },
    { 0x7f, 0 },
};

static const SYMBOL_CASE CByteCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 0 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
    { 0x8181, 0 },
    { 0x8190, 0 },
    { 0x8141, 0 },
    { 0x817f, 0 },
    { 0x81ac, 0 },
};

static const SYMBOL_CASE NullCByteCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 0 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
    { 0x8181, 0 },
    { 0x8190, 0 },
    { 0x8141, 0 },
    { 0x817f, 0 },
    { 0x81ac, 0 },
};

static const SYMBOL_CASE JapaneseCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 0 },
    { 0xb1, 0 },
    { 0xdf, 0 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x8141, 1 },
    { 0x8143, 1 },
    { 0x8149, 1 },
    { 0x8168, 1 },
    { 0x8194, 1 },
    { 0x8190, 1 },
    { 0x8191, 1 },
    { 0x8192, 1 },
    { 0x8193, 1 },
    { 0x8195, 1 },
    { 0x8166, 1 },
    { 0x8169, 1 },
    { 0x816a, 1 },
    { 0x8196, 1 },
    { 0x817b, 1 },
    { 0x817c, 1 },
    { 0x8144, 1 },
    { 0x815e, 1 },
    { 0x8183, 1 },
    { 0x8181, 1 },
    { 0x8184, 1 },
    { 0x8148, 1 },
    { 0x8197, 1 },
    { 0x816d, 1 },
    { 0x818f, 1 },
    { 0x816e, 1 },
    { 0x814f, 1 },
    { 0x8151, 1 },
    { 0x8160, 1 },
    { 0x817e, 1 },
    { 0x817f, 0 },
    { 0x8180, 1 },
    { 0x81a0, 1 },
    { 0x81ab, 1 },
    { 0x81ac, 1 },
    { 0x81ad, 0 },
    { 0x813f, 0 },
    { 0x81ff, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
    { 0x8279, 0 },
    { 0x8281, 0 },
    { 0x82a0, 0 },
    { 0x8340, 0 },
    { 0x839f, 0 },
    { 0x83bf, 0 },
    { 0x8100, 0 },
    { 0x81, 0 },
};

START_TEST(_ismbcsymbol)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_ismbcsymbol_l = (PFN_ismbcsymbol_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_ismbcsymbol_l");
    ok(p_ismbcsymbol_l != NULL, "_ismbcsymbol_l is not exported\n");
    if (!p_ismbcsymbol_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    RunCases(CommonCases, ARRAY_SIZE(CommonCases), CLocale);
    RunCases(CByteCases, ARRAY_SIZE(CByteCases), CLocale);
    RunCases(CommonCases, ARRAY_SIZE(CommonCases), JapaneseLocale);
    RunCases(JapaneseCases, ARRAY_SIZE(JapaneseCases), JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    RunCases(CommonCases, ARRAY_SIZE(CommonCases), NULL);
    RunCases(NullCByteCases, ARRAY_SIZE(NullCByteCases), NULL);
    ok(_ismbcsymbol(0x8143) == 0, "_ismbcsymbol wrapper default-codepage packed failed\n");
    ok(_ismbcsymbol('$') == 0, "_ismbcsymbol wrapper ASCII dollar failed\n");
    ok(_ismbcsymbol(' ') == 0, "_ismbcsymbol wrapper space failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
