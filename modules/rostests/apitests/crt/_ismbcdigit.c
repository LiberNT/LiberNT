/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ismbcdigit and _ismbcdigit_l
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef int (__cdecl *PFN_ismbcdigit_l)(unsigned int, _locale_t);
static PFN_ismbcdigit_l p_ismbcdigit_l;
static int TestCase;

static void
Check(unsigned int Ch, _locale_t Locale, int Expected)
{
    int Result;
    int CaseNo = ++TestCase;

    Result = p_ismbcdigit_l(Ch, Locale);
    trace("case %d ch %x result %d\n", CaseNo, Ch, Result);
    ok(Result == Expected, "case %d ch %x result %d, expected %d\n", CaseNo, Ch, Result, Expected);
}

static void
TestCommon(_locale_t Locale)
{
    Check(0x00, Locale, 0);
    Check('0', Locale, 4);
    Check('5', Locale, 4);
    Check('9', Locale, 4);
    Check('A', Locale, 0);
    Check('z', Locale, 0);
    Check(' ', Locale, 0);
    Check('_', Locale, 0);
    Check('@', Locale, 0);
    Check('/', Locale, 0);
    Check(':', Locale, 0);
    Check(0x7f, Locale, 0);
}

static void
TestCBytes(_locale_t Locale)
{
    Check(0x80, Locale, 0);
    Check(0xa1, Locale, 0);
    Check(0xff, Locale, 0);
    Check(0x824f, Locale, 0);
    Check(0x8258, Locale, 0);
    Check(0x8260, Locale, 0);
}

static void
TestJapanese(_locale_t Locale)
{
    Check(0x80, Locale, 0);
    Check(0xa1, Locale, 0);
    Check(0xb1, Locale, 0);
    Check(0xff, Locale, 0);
    Check(0x824e, Locale, 0);
    Check(0x824f, Locale, 1);
    Check(0x8250, Locale, 1);
    Check(0x8258, Locale, 1);
    Check(0x8259, Locale, 0);
    Check(0x8260, Locale, 0);
    Check(0x82a0, Locale, 0);
    Check(0x8200, Locale, 0);
    Check(0x82, Locale, 0);
}

START_TEST(_ismbcdigit)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_ismbcdigit_l = (PFN_ismbcdigit_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_ismbcdigit_l");
    ok(p_ismbcdigit_l != NULL, "_ismbcdigit_l is not exported\n");
    if (!p_ismbcdigit_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestCommon(CLocale);
    TestCBytes(CLocale);
    TestCommon(JapaneseLocale);
    TestJapanese(JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestCommon(NULL);
    TestCBytes(NULL);
    ok(_ismbcdigit('7') != 0, "_ismbcdigit wrapper failed\n");
    ok(_ismbcdigit('A') == 0, "_ismbcdigit wrapper letter failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
