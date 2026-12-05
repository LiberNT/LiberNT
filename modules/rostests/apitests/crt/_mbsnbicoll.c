/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsnbicoll and _mbsnbicoll_l
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef int (__cdecl *PFN_mbsnbicoll_l)(const unsigned char *, const unsigned char *, size_t, _locale_t);
static PFN_mbsnbicoll_l p_mbsnbicoll_l;
static int TestCase;

static void
CheckE(const unsigned char *S1, const unsigned char *S2, size_t Count,
       _locale_t Locale, int Expected, int ExpectedErrno)
{
    int Result = 0;
    int CaseNo = ++TestCase;

    errno = 0;
    StartSeh()
        Result = p_mbsnbicoll_l(S1, S2, Count, Locale);
    EndSeh(STATUS_SUCCESS);
    trace("case %d result %d errno %d\n", CaseNo, Result, errno);
    ok(Result == Expected, "case %d result %d, expected %d\n", CaseNo, Result, Expected);
    ok(errno == ExpectedErrno, "case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
}

#define Check(S1, S2, Count, Locale, Expected) CheckE(S1, S2, Count, Locale, Expected, 0)

static void
TestValidation(_locale_t Locale)
{
    static const unsigned char A[] = "a";

    CheckE(NULL, A, 1, Locale, _NLSCMPERROR, EINVAL);
    CheckE(A, NULL, 1, Locale, _NLSCMPERROR, EINVAL);
    Check(NULL, A, 0, Locale, 0);
    Check(A, NULL, 0, Locale, 0);
    Check(NULL, NULL, 0, Locale, 0);
}

static void
TestC(_locale_t Locale)
{
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char AA[] = "A";
    static const unsigned char EmbeddedA[] = { 'a', 0, 'x', 0 };
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char FullUpper[] = { 0x82, 0x60, 0x00 };
    static const unsigned char FullLower[] = { 0x82, 0x81, 0x00 };

    Check(ABC, ABD, 0, Locale, 0);
    Check(ABC, ABD, 2, Locale, 0);
    Check(ABC, ABD, 3, Locale, -1);
    Check(A, AA, 1, Locale, 0);
    Check(EmbeddedA, A, 3, Locale, 0);
    Check(PairX, PairY, 1, Locale, 0);
    Check(PairX, PairY, 3, Locale, -1);
    Check(FullUpper, FullLower, 2, Locale, -33);
}

static void
TestJapanese(_locale_t Locale)
{
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char AA[] = "A";
    static const unsigned char EmbeddedA[] = { 'a', 0, 'x', 0 };
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char Dangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char FullUpper[] = { 0x82, 0x60, 0x00 };
    static const unsigned char FullLower[] = { 0x82, 0x81, 0x00 };

    Check(ABC, ABD, 0, Locale, 0);
    Check(ABC, ABD, 2, Locale, 0);
    Check(ABC, ABD, 3, Locale, -1);
    Check(A, AA, 1, Locale, 0);
    Check(EmbeddedA, A, 3, Locale, 0);
    Check(PairX, PairY, 1, Locale, _NLSCMPERROR);
    Check(PairX, PairY, 2, Locale, 0);
    Check(PairX, PairY, 3, Locale, -1);
    Check(Invalid, Invalid, 2, Locale, _NLSCMPERROR);
    Check(Invalid, A, 2, Locale, _NLSCMPERROR);
    Check(Dangling, A, 2, Locale, _NLSCMPERROR);
    Check(FullUpper, FullLower, 2, Locale, 0);
}

START_TEST(_mbsnbicoll)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_mbsnbicoll_l = (PFN_mbsnbicoll_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbsnbicoll_l");
    ok(p_mbsnbicoll_l != NULL, "_mbsnbicoll_l is not exported\n");
    if (!p_mbsnbicoll_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestValidation(CLocale);
    TestValidation(JapaneseLocale);
    TestC(CLocale);
    TestJapanese(JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestC(NULL);
    ok(_mbsnbicoll((const unsigned char *)"a", (const unsigned char *)"A", 1) == 0,
       "_mbsnbicoll smoke failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
