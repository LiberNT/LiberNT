/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbscmp and _mbscmp_l
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef int (__cdecl *PFN_mbscmp_l)(const unsigned char *, const unsigned char *, _locale_t);
static PFN_mbscmp_l p_mbscmp_l;
static int TestCase;

static void
CheckSeh(const unsigned char *S1, const unsigned char *S2, _locale_t Locale,
         int Expected, int ExpectedErrno, NTSTATUS ExpectedStatus)
{
    int Result = 0;
    int CaseNo = ++TestCase;

    errno = 0;
    StartSeh()
        Result = p_mbscmp_l(S1, S2, Locale);
    EndSeh(ExpectedStatus);
    trace("case %d result %d errno %d\n", CaseNo, Result, errno);
    if (ExpectedStatus == STATUS_SUCCESS)
    {
        ok(Result == Expected, "case %d result %d, expected %d\n", CaseNo, Result, Expected);
        ok(errno == ExpectedErrno, "case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
    }
}

#define Check(S1, S2, Locale, Expected) CheckSeh(S1, S2, Locale, Expected, 0, STATUS_SUCCESS)
#define CheckE(S1, S2, Locale, Expected, ExpectedErrno) CheckSeh(S1, S2, Locale, Expected, ExpectedErrno, STATUS_SUCCESS)
#define CheckCrash(S1, S2, Locale) CheckSeh(S1, S2, Locale, 0, 0, STATUS_ACCESS_VIOLATION)

static void
TestValidationC(_locale_t Locale)
{
    static const unsigned char A[] = "a";

    CheckE(NULL, A, Locale, _NLSCMPERROR, EINVAL);
    CheckE(A, NULL, Locale, _NLSCMPERROR, EINVAL);
    CheckE(NULL, NULL, Locale, _NLSCMPERROR, EINVAL);
}

static void
TestValidationJapanese(_locale_t Locale)
{
    static const unsigned char A[] = "a";

    CheckE(NULL, A, Locale, _NLSCMPERROR, EINVAL);
    CheckE(A, NULL, Locale, _NLSCMPERROR, EINVAL);
    CheckE(NULL, NULL, Locale, _NLSCMPERROR, EINVAL);
}

static void
TestAscii(_locale_t Locale)
{
    static const unsigned char Empty[] = "";
    static const unsigned char A[] = "a";
    static const unsigned char AA[] = "aa";
    static const unsigned char UpperA[] = "A";
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char High[] = { 0xff, 0x00 };

    Check(Empty, Empty, Locale, 0);
    Check(Empty, A, Locale, -1);
    Check(A, Empty, Locale, 1);
    Check(A, A, Locale, 0);
    Check(A, AA, Locale, -1);
    Check(AA, A, Locale, 1);
    Check(ABC, ABD, Locale, -1);
    Check(ABD, ABC, Locale, 1);
    Check(A, UpperA, Locale, 1);
    Check(High, A, Locale, 1);
}

static void
TestCBytes(_locale_t Locale)
{
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char FullUpper[] = { 0x82, 0x60, 0x00 };
    static const unsigned char FullLower[] = { 0x82, 0x81, 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char A[] = "a";

    Check(PairX, PairX, Locale, 0);
    Check(PairX, PairY, Locale, -1);
    Check(PairY, PairX, Locale, 1);
    Check(FullUpper, FullLower, Locale, -1);
    Check(FullLower, FullUpper, Locale, 1);
    Check(Invalid, A, Locale, 1);
}

static void
TestJapanese(_locale_t Locale)
{
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char FullUpper[] = { 0x82, 0x60, 0x00 };
    static const unsigned char FullLower[] = { 0x82, 0x81, 0x00 };
    static const unsigned char Halfwidth[] = { 0xa1, 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char Dangling[] = { 0x82, 0x00, 'x', 0x00 };
    static const unsigned char EmbeddedA[] = { 'a', 0, 'x', 0 };
    static const unsigned char ADangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char Empty[] = "";
    static const unsigned char A[] = "a";

    Check(Pair, Pair, Locale, 0);
    Check(PairX, PairY, Locale, -1);
    Check(PairY, PairX, Locale, 1);
    Check(Pair, PairX, Locale, -1);
    Check(PairX, Pair, Locale, 1);
    Check(FullUpper, FullLower, Locale, -1);
    Check(FullLower, FullUpper, Locale, 1);
    Check(Halfwidth, A, Locale, 1);
    Check(Invalid, A, Locale, 1);
    Check(Dangling, A, Locale, -1);
    Check(Dangling, Empty, Locale, 0);
    Check(Dangling, Dangling, Locale, 0);
    Check(ADangling, A, Locale, 0);
    Check(EmbeddedA, A, Locale, 0);
}

START_TEST(_mbscmp)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    p_mbscmp_l = (PFN_mbscmp_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbscmp_l");
    ok(p_mbscmp_l != NULL, "_mbscmp_l is not exported\n");
    if (!p_mbscmp_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestValidationC(CLocale);
    TestValidationJapanese(JapaneseLocale);
    TestAscii(CLocale);
    TestCBytes(CLocale);
    TestAscii(JapaneseLocale);
    TestJapanese(JapaneseLocale);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestAscii(NULL);
    TestCBytes(NULL);
    ok(_mbscmp((const unsigned char *)"a", (const unsigned char *)"a") == 0,
       "_mbscmp smoke failed\n");

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
