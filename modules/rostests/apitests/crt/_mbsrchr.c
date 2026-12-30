/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsrchr and _mbsrchr_l
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef unsigned char *(__cdecl *PFN_mbsrchr_l)(const unsigned char *, unsigned int, _locale_t);
static PFN_mbsrchr_l p_mbsrchr_l;
static int TestCase;

static void
Check(const unsigned char *Source, unsigned int Ch, size_t ExpectedOffset,
      int ExpectedNull, _locale_t Locale)
{
    const unsigned char *Result;
    size_t Offset = 9999;
    int CaseNo = ++TestCase;

    errno = 0xdead;
    Result = p_mbsrchr_l(Source, Ch, Locale);
    if (Result)
        Offset = (size_t)(Result - Source);
    trace("case %d result-null %d offset %ld errno %d\n", CaseNo, Result == NULL, (long)Offset, errno);
    ok((Result == NULL) == ExpectedNull,
       "case %d nullness %d, expected %d\n", CaseNo, Result == NULL, ExpectedNull);
    if (Result)
        ok(Offset == ExpectedOffset,
           "case %d offset %ld, expected %ld\n", CaseNo, (long)Offset, (long)ExpectedOffset);
    ok(errno == 0xdead, "case %d errno %d, expected preserved\n", CaseNo, errno);
}

static void
CheckValidation(const unsigned char *Source, _locale_t Locale)
{
    const unsigned char *Result = NULL;
    int CaseNo = ++TestCase;

    errno = 0xdead;
    StartSeh()
        Result = p_mbsrchr_l(Source, 'x', Locale);
    EndSeh(STATUS_SUCCESS);
    trace("case %d validation result %p errno %d\n", CaseNo, Result, errno);
    ok(Result == NULL, "case %d result %p, expected NULL\n", CaseNo, Result);
    ok(errno == EINVAL, "case %d errno %d, expected EINVAL\n", CaseNo, errno);
}

static void
TestC(_locale_t Locale)
{
    static const unsigned char Text[] = "abxcx";
    static const unsigned char Empty[] = "";

    CheckValidation(NULL, Locale);
    Check(Text, 'x', 4, 0, Locale);
    Check(Text, 'c', 3, 0, Locale);
    Check(Text, 'z', 0, 1, Locale);
    Check(Text, 0, 5, 0, Locale);
    Check(Empty, 0, 0, 0, Locale);
}

static void
TestJapanese(_locale_t Locale)
{
    static const unsigned char Text[] = { 'a', 0x82, 0xa0, 'x', 0x82, 0xa0, 'q', 0x00 };
    static const unsigned char Invalid[] = { 'a', 0x82, 'A', 'x', 0x82, 'A', 0x00 };

    CheckValidation(NULL, Locale);
    Check(Text, 'x', 3, 0, Locale);
    Check(Text, 'q', 6, 0, Locale);
    Check(Text, 0x82a0, 4, 0, Locale);
    Check(Text, 0x82, 0, 1, Locale);
    Check(Text, 0xa0, 0, 1, Locale);
    Check(Text, 0, 7, 0, Locale);
    Check(Invalid, 0x8241, 4, 0, Locale);
    Check(Invalid, 'A', 0, 1, Locale);
}

static void
TestJapaneseNullLocale(void)
{
    static const unsigned char Text[] = { 'a', 0x82, 0xa0, 'x', 0x82, 0xa0, 'q', 0x00 };

    CheckValidation(NULL, NULL);
    Check(Text, 'x', 3, 0, NULL);
    Check(Text, 'q', 6, 0, NULL);
    Check(Text, 0x82a0, 5, 0, NULL);
    Check(Text, 0x82, 4, 0, NULL);
    Check(Text, 0xa0, 5, 0, NULL);
    Check(Text, 0, 7, 0, NULL);
}

START_TEST(_mbsrchr)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_mbsrchr_l = (PFN_mbsrchr_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbsrchr_l");
    ok(p_mbsrchr_l != NULL, "_mbsrchr_l is not exported\n");
    if (!p_mbsrchr_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestC(CLocale);
    TestJapanese(JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestC(CLocale);
    TestJapaneseNullLocale();
    ok(_mbsrchr((const unsigned char *)"abc", 'c')[0] == 'c', "_mbsrchr smoke failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
