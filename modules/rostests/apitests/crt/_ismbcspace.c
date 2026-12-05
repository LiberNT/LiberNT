/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcspace and _ismbcspace_l
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcspace_l)(unsigned int, _locale_t);
static PFN_ismbcspace_l p_ismbcspace_l;
static int TestCase;

static void
Check(unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_ismbcspace_l(Ch, Locale);
    trace("case %d ch %x result %d\n", CaseNo, Ch, Result);
    ok(Result == Expected, "case %d ch %x result %d, expected %d\n", CaseNo, Ch, Result, Expected);
}

static void
TestCommon(_locale_t Locale)
{
    Check(0x00, Locale, 0);
    Check(' ', Locale, 8);
    Check('\t', Locale, 8);
    Check('\n', Locale, 8);
    Check('\r', Locale, 8);
    Check(0x0b, Locale, 8);
    Check(0x0c, Locale, 8);
    Check('0', Locale, 0);
    Check('A', Locale, 0);
    Check('a', Locale, 0);
    Check('_', Locale, 0);
    Check('@', Locale, 0);
    Check(0x7f, Locale, 0);
}

static void
TestCBytes(_locale_t Locale, int NbspExpected)
{
    Check(0x80, Locale, 0);
    Check(0xa0, Locale, NbspExpected);
    Check(0xa1, Locale, 0);
    Check(0xff, Locale, 0);
    Check(0x8140, Locale, 0);
    Check(0x824f, Locale, 0);
}

static void
TestJapanese(_locale_t Locale)
{
    Check(0x80, Locale, 0);
    Check(0xa0, Locale, 0);
    Check(0xa1, Locale, 0);
    Check(0xb1, Locale, 0);
    Check(0xff, Locale, 0);
    Check(0x8140, Locale, 1);
    Check(0x8141, Locale, 0);
    Check(0x824f, Locale, 0);
    Check(0x8260, Locale, 0);
    Check(0x82a0, Locale, 0);
    Check(0x8100, Locale, 0);
    Check(0x81, Locale, 0);
}

START_TEST(_ismbcspace)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_ismbcspace_l = (PFN_ismbcspace_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_ismbcspace_l");
    ok(p_ismbcspace_l != NULL, "_ismbcspace_l is not exported\n");
    if (!p_ismbcspace_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestCommon(CLocale);
    TestCBytes(CLocale, 0);
    TestCommon(JapaneseLocale);
    TestJapanese(JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestCommon(NULL);
    TestCBytes(NULL, 0);
    ok(_ismbcspace(' ') != 0, "_ismbcspace wrapper space failed\n");
    ok(_ismbcspace('A') == 0, "_ismbcspace wrapper letter failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
