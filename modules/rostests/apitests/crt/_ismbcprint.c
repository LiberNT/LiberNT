/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcprint and _ismbcprint_l
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcprint_l)(unsigned int, _locale_t);
static PFN_ismbcprint_l p_ismbcprint_l;
static int TestCase;

typedef struct _PRINT_CASE {
    unsigned int Ch;
    int Expected;
} PRINT_CASE;

static void
Check(unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_ismbcprint_l(Ch, Locale);
    trace("case %d ch %x result %d\n", CaseNo, Ch, Result);
    ok(Result == Expected, "case %d ch %x result %d, expected %d\n", CaseNo, Ch, Result, Expected);
}

static void
RunCases(const PRINT_CASE *Cases, unsigned int Count, _locale_t Locale, int TabExpected)
{
    unsigned int i;

    for (i = 0; i < Count; i++)
        Check(Cases[i].Ch, Locale, Cases[i].Ch == '\t' ? TabExpected : Cases[i].Expected);
}

static const PRINT_CASE CommonCases[] =
{
    { 0x00, 0 },
    { 'A', 1 },
    { 'a', 1 },
    { '0', 1 },
    { '9', 1 },
    { ' ', 1 },
    { '_', 1 },
    { '@', 1 },
    { '!', 1 },
    { '~', 1 },
    { '\t', 0 },
    { 0x7f, 0 },
};

static const PRINT_CASE CByteCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 0 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
};

static const PRINT_CASE NullCByteCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 1 },
    { 0xff, 0 },
    { 0x8140, 0 },
    { 0x824f, 0 },
    { 0x8260, 0 },
};

static const PRINT_CASE JapaneseCases[] =
{
    { 0x80, 0 },
    { 0xa0, 0 },
    { 0xa1, 1 },
    { 0xb1, 1 },
    { 0xdf, 1 },
    { 0xff, 0 },
    { 0x8140, 1 },
    { 0x8141, 1 },
    { 0x8143, 1 },
    { 0x824f, 1 },
    { 0x8260, 1 },
    { 0x8279, 1 },
    { 0x8281, 1 },
    { 0x82a0, 1 },
    { 0x8340, 1 },
    { 0x839f, 1 },
    { 0x83bf, 1 },
    { 0x8100, 0 },
    { 0x81, 0 },
};

START_TEST(_ismbcprint)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int Codepage;

    p_ismbcprint_l = (PFN_ismbcprint_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_ismbcprint_l");
    ok(p_ismbcprint_l != NULL, "_ismbcprint_l is not exported\n");
    if (!p_ismbcprint_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    RunCases(CommonCases, ARRAY_SIZE(CommonCases), CLocale, 0);
    RunCases(CByteCases, ARRAY_SIZE(CByteCases), CLocale, 0);
    RunCases(CommonCases, ARRAY_SIZE(CommonCases), JapaneseLocale, 1);
    RunCases(JapaneseCases, ARRAY_SIZE(JapaneseCases), JapaneseLocale, 0);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    RunCases(CommonCases, ARRAY_SIZE(CommonCases), NULL, 1);
    RunCases(NullCByteCases, ARRAY_SIZE(NullCByteCases), NULL, 0);
    Codepage = _getmbcp();
    ok(_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    RunCases(JapaneseCases, ARRAY_SIZE(JapaneseCases), NULL, 0);
    _setmbcp(Codepage);
    ok(_ismbcprint('A') != 0, "_ismbcprint wrapper letter failed\n");
    ok(_ismbcprint('\t') != 0, "_ismbcprint wrapper tab failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
