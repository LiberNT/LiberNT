/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcpunct and _ismbcpunct_l
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcpunct_l)(unsigned int, _locale_t);
static PFN_ismbcpunct_l p_ismbcpunct_l;
static int TestCase;

typedef struct _PUNCT_CASE {
    unsigned int Ch;
    int Expected;
} PUNCT_CASE;

static void
Check(unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_ismbcpunct_l(Ch, Locale);
    trace("case %d ch %x result %d\n", CaseNo, Ch, Result);
    ok(Result == Expected, "case %d ch %x result %d, expected %d\n", CaseNo, Ch, Result, Expected);
}

static void
RunCases(const PUNCT_CASE *Cases, unsigned int Count, _locale_t Locale)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check(Cases[i].Ch, Locale, Cases[i].Expected);
}

static const PUNCT_CASE CommonCases[] =
{
    { 0x00, 0 },
    { 'A', 0 },
    { 'a', 0 },
    { '0', 0 },
    { '9', 0 },
    { ' ', 0 },
    { '_', 1 },
    { '@', 1 },
    { '!', 1 },
    { '~', 1 },
    { '\t', 0 },
    { 0x7f, 0 },
};

static const PUNCT_CASE CByteCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 0 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
};

static const PUNCT_CASE NullCByteCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 1 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
};

static const PUNCT_CASE JapaneseCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 1 },
    { 0xb1, 0 },
    { 0xdf, 0 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x8141, 1 },
    { 0x8143, 1 },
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

START_TEST(_ismbcpunct)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int Codepage;

    p_ismbcpunct_l = (PFN_ismbcpunct_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_ismbcpunct_l");
    ok(p_ismbcpunct_l != NULL, "_ismbcpunct_l is not exported\n");
    if (!p_ismbcpunct_l)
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
    Codepage = _getmbcp();
    ok(_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    RunCases(JapaneseCases, ARRAY_SIZE(JapaneseCases), NULL);
    _setmbcp(Codepage);
    ok(_ismbcpunct('_') != 0, "_ismbcpunct wrapper punctuation failed\n");
    ok(_ismbcpunct(' ') == 0, "_ismbcpunct wrapper space failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
