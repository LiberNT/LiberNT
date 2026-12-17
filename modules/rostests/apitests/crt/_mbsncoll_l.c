/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsncoll_l and _mbsnicoll_l
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef int (__cdecl *PFN_mbsncoll_l)(const unsigned char *, const unsigned char *, size_t, _locale_t);
static PFN_mbsncoll_l p_mbsncoll_l;
static PFN_mbsncoll_l p_mbsnicoll_l;
static int TestCase;

static void
CheckValidated(PFN_mbsncoll_l Function, const unsigned char *S1,
               const unsigned char *S2, size_t Count, _locale_t Locale,
               int Expected, int ExpectedErrno, int CaseNo)
{
    int Result;

    errno = 0;
    Result = 0;
    StartSeh()
        Result = Function(S1, S2, Count, Locale);
    EndSeh(STATUS_SUCCESS);
    ok(Result == Expected, "case %d result %d, expected %d\n", CaseNo, Result, Expected);
    ok(errno == ExpectedErrno, "case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
}

static void
CheckBoth(const unsigned char *S1, const unsigned char *S2, size_t Count,
          _locale_t Locale, int Expected, int ExpectedI, int ExpectedErrno)
{
    int CaseNo = ++TestCase;

    CheckValidated(p_mbsncoll_l, S1, S2, Count, Locale, Expected, ExpectedErrno, CaseNo);
    CheckValidated(p_mbsnicoll_l, S1, S2, Count, Locale, ExpectedI, ExpectedErrno, CaseNo);
}

static void
TestValidation(_locale_t Locale)
{
    static const unsigned char A[] = "a";

    CheckBoth(NULL, A, 1, Locale, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    CheckBoth(A, NULL, 1, Locale, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    CheckBoth(NULL, NULL, 0, Locale, 0, 0, 0);
    CheckBoth(A, A, (size_t)INT_MAX + 1, Locale, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
}

static void
TestC(_locale_t Locale, BOOL CCharacterType)
{
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char AA[] = "A";
    static const unsigned char Hyphen[] = "a-b";
    static const unsigned char AB[] = "ab";
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char Dangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char FullUpper[] = { 0x82, 0x60, 0x00 };
    static const unsigned char FullLower[] = { 0x82, 0x81, 0x00 };

    CheckBoth(ABC, ABD, 2, Locale, 0, 0, 0);
    CheckBoth(ABC, ABD, 3, Locale, -1, -1, 0);
    CheckBoth(PairX, PairY, 1, Locale, 0, 0, 0);
    CheckBoth(PairX, PairY, 2, Locale, 0, 0, 0);
#ifdef _M_IX86
    CheckBoth(A, AA, 1, Locale, 'a' - 'A', 0, 0);
    CheckBoth(Hyphen, AB, 3, Locale, -53, CCharacterType ? -1 : -53, 0);
    CheckBoth(Invalid, Invalid, 1, Locale, 0, 0, 0);
    CheckBoth(Invalid, A, 1, Locale, 33, CCharacterType ? 1 : 33, 0);
    CheckBoth(Dangling, A, 2, Locale, 130, CCharacterType ? 1 : 130, 0);
#else
    CheckBoth(A, AA, 1, Locale, 1, 0, 0);
    CheckBoth(Hyphen, AB, 3, Locale, -1, -53, 0);
    CheckBoth(Invalid, Invalid, 1, Locale, 0, 0, 0);
    CheckBoth(Invalid, A, 1, Locale, 1, 33, 0);
    CheckBoth(Dangling, A, 2, Locale, 1, 130, 0);
#endif
    CheckBoth(FullUpper, FullLower, 1, Locale, 0, 0, 0);
}

static void
TestJapanese(_locale_t Locale)
{
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char AA[] = "A";
    static const unsigned char Hyphen[] = "a-b";
    static const unsigned char AB[] = "ab";
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char Dangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char FullUpper[] = { 0x82, 0x60, 0x00 };
    static const unsigned char FullLower[] = { 0x82, 0x81, 0x00 };

    CheckBoth(ABC, ABD, 2, Locale, 0, 0, 0);
    CheckBoth(ABC, ABD, 3, Locale, -1, -1, 0);
    CheckBoth(PairX, PairY, 1, Locale, 0, 0, 0);
    CheckBoth(PairX, PairY, 2, Locale, -1, -1, 0);
    CheckBoth(A, AA, 1, Locale, -1, 0, 0);
    CheckBoth(Hyphen, AB, 3, Locale, -1, -1, 0);
    CheckBoth(Invalid, Invalid, 1, Locale, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    CheckBoth(Invalid, A, 1, Locale, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    CheckBoth(Dangling, A, 2, Locale, 0, 0, 0);
    CheckBoth(FullUpper, FullLower, 1, Locale, 1, 0, 0);
}

static void
TestCurrentCodePage(void)
{
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairY[] = { 0x82, 0xa0, 'y', 0x00 };
    static const unsigned char Invalid[] = { 0x82, 'A', 0x00 };
    static const unsigned char Dangling[] = { 'a', 0x82, 0x00 };

    CheckBoth(ABC, ABD, 3, NULL, -1, -1, 0);
    CheckBoth(PairX, PairY, 1, NULL, 0, 0, 0);
    CheckBoth(PairX, PairY, 2, NULL, -1, -1, 0);
    CheckBoth(Invalid, A, 1, NULL, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    CheckBoth(Dangling, A, 2, NULL, 0, 0, 0);
}

START_TEST(_mbsncoll_l)
{
    HMODULE Module;
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int Codepage;

    Module = GetModuleHandleA("msvcrt.dll");
    p_mbsncoll_l = (PFN_mbsncoll_l)GetProcAddress(Module, "_mbsncoll_l");
    p_mbsnicoll_l = (PFN_mbsncoll_l)GetProcAddress(Module, "_mbsnicoll_l");
    ok(p_mbsncoll_l != NULL, "_mbsncoll_l is not exported\n");
    ok(p_mbsnicoll_l != NULL, "_mbsnicoll_l is not exported\n");
    if (!p_mbsncoll_l || !p_mbsnicoll_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestValidation(JapaneseLocale);
    TestC(CLocale, TRUE);
    TestJapanese(JapaneseLocale);

    ok(setlocale(LC_CTYPE, "C") != NULL, "setlocale C failed\n");
    TestC(NULL, TRUE);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestC(NULL, FALSE);
    Codepage = _getmbcp();
    ok(_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    TestCurrentCodePage();
    _setmbcp(Codepage);

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
