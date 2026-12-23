/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcalpha and _ismbcalpha_l
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcalpha_l)(unsigned int, _locale_t);
static PFN_ismbcalpha_l p_ismbcalpha_l;
static int TestCase;

static void
Check(unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_ismbcalpha_l(Ch, Locale);
    trace("case %d ch %x result %d\n", CaseNo, Ch, Result);
    ok(Result == Expected, "case %d ch %x result %d, expected %d\n", CaseNo, Ch, Result, Expected);
}

static void
TestAscii(_locale_t Locale)
{
    Check(0x00, Locale, 0);
    Check('A', Locale, 1);
    Check('Z', Locale, 1);
    Check('a', Locale, 1);
    Check('z', Locale, 1);
    Check('0', Locale, 0);
    Check('9', Locale, 0);
    Check(' ', Locale, 0);
    Check('_', Locale, 0);
    Check('@', Locale, 0);
    Check('[', Locale, 0);
    Check('`', Locale, 0);
    Check('{', Locale, 0);
    Check(0x7f, Locale, 0);
}

static void
TestCBytes(_locale_t Locale)
{
    Check(0x80, Locale, 0);
    Check(0xa1, Locale, 0);
    Check(0xff, Locale, 0);
    Check(0x8260, Locale, 0);
    Check(0x8281, Locale, 0);
    Check(0x82a0, Locale, 0);
    Check(0x8340, Locale, 0);
    Check(0x83bf, Locale, 0);
}

static void
TestJapanese(_locale_t Locale)
{
    Check(0x80, Locale, 0);
    Check(0xa1, Locale, 0);
    Check(0xb1, Locale, 1);
    Check(0xdf, Locale, 1);
    Check(0xe0, Locale, 0);
    Check(0xff, Locale, 0);
    Check(0x8140, Locale, 0);
    Check(0x8143, Locale, 0);
    Check(0x824f, Locale, 0);
    Check(0x8260, Locale, 1);
    Check(0x8281, Locale, 1);
    Check(0x82a0, Locale, 1);
    Check(0x8340, Locale, 1);
    Check(0x839f, Locale, 1);
    Check(0x83bf, Locale, 1);
    Check(0x8241, Locale, 0);
    Check(0x8200, Locale, 0);
    Check(0x82, Locale, 0);
}

START_TEST(_ismbcalpha)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_ismbcalpha_l = (PFN_ismbcalpha_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_ismbcalpha_l");
    ok(p_ismbcalpha_l != NULL, "_ismbcalpha_l is not exported\n");
    if (!p_ismbcalpha_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestAscii(CLocale);
    TestCBytes(CLocale);
    TestAscii(JapaneseLocale);
    TestJapanese(JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestAscii(NULL);
    TestCBytes(NULL);
    ok(_ismbcalpha('A') != 0, "_ismbcalpha wrapper failed\n");
    ok(_ismbcalpha('0') == 0, "_ismbcalpha wrapper digit failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
