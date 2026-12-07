/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbspbrk and _mbspbrk_l
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

typedef unsigned char *(__cdecl *PFN_mbspbrk_l)(const unsigned char *, const unsigned char *, _locale_t);
static PFN_mbspbrk_l p_mbspbrk_l;
static int TestCase;

static void
CheckCase(int CaseNo, const unsigned char *Source, const unsigned char *Accept,
          size_t ExpectedOffset, int ExpectedNull, int ExpectedErrno,
          _locale_t Locale)
{
    unsigned char *Result;

    errno = 0xdead;
    Result = p_mbspbrk_l(Source, Accept, Locale);
    ok((Result == NULL) == ExpectedNull,
       "case %d nullness %d, expected %d\n", CaseNo, Result == NULL, ExpectedNull);
    if (Result)
    {
        size_t Offset = (size_t)(Result - Source);
        ok(Offset == ExpectedOffset,
           "case %d offset %ld, expected %ld\n", CaseNo, (long)Offset, (long)ExpectedOffset);
    }
    ok(errno == ExpectedErrno,
       "case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
}

static void
Check(const unsigned char *Source, const unsigned char *Accept,
      size_t ExpectedOffset, int ExpectedNull, _locale_t Locale)
{
    CheckCase(++TestCase, Source, Accept, ExpectedOffset, ExpectedNull, 0xdead, Locale);
}

static void
CheckValidated(const unsigned char *Source, const unsigned char *Accept,
               int ExpectedNull, int ExpectedErrno, _locale_t Locale)
{
    unsigned char *Result;
    int CaseNo = ++TestCase;

    errno = 0xdead;
    Result = (unsigned char *)1;
    StartSeh()
        Result = p_mbspbrk_l(Source, Accept, Locale);
    EndSeh(STATUS_SUCCESS);
    ok((Result == NULL) == ExpectedNull,
       "case %d nullness %d, expected %d\n", CaseNo, Result == NULL, ExpectedNull);
    ok(errno == ExpectedErrno,
       "case %d errno %d, expected %d\n", CaseNo, errno, ExpectedErrno);
}

static void
CheckCrash(const unsigned char *Source, const unsigned char *Accept, _locale_t Locale)
{
    StartSeh()
        p_mbspbrk_l(Source, Accept, Locale);
    EndSeh(STATUS_ACCESS_VIOLATION);
    TestCase++;
}

static void
TestValidationC(_locale_t Locale)
{
    static const unsigned char A[] = "a";

    CheckCrash(NULL, A, Locale);
    CheckCrash(A, NULL, Locale);
}

static void
TestValidationJapanese(_locale_t Locale)
{
    static const unsigned char A[] = "a";

    CheckValidated(NULL, A, 1, EINVAL, Locale);
    CheckValidated(A, NULL, 1, EINVAL, Locale);
}

static void
TestC(_locale_t Locale)
{
    static const unsigned char Text[] = "abcx";
    static const unsigned char Empty[] = "";
    static const unsigned char CX[] = "cx";
    static const unsigned char X[] = "x";
    static const unsigned char Z[] = "z";
    static const unsigned char PairX[] = { 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char PairAccept[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char LeadOnly[] = { 0x82, 0x00 };

    Check(Text, Empty, 0, 1, Locale);
    Check(Empty, X, 0, 1, Locale);
    Check(Text, X, 3, 0, Locale);
    Check(Text, CX, 2, 0, Locale);
    Check(Text, Z, 0, 1, Locale);
    Check(PairX, PairAccept, 0, 0, Locale);
    Check(PairX, LeadOnly, 0, 0, Locale);
    Check(PairX, X, 2, 0, Locale);
}

static void
TestJapanese(_locale_t Locale)
{
    static const unsigned char Text[] = { 'a', 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char Empty[] = "";
    static const unsigned char CX[] = "cx";
    static const unsigned char X[] = "x";
    static const unsigned char Z[] = "z";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char Pair2[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char TrailOnly[] = { 0xa0, 0x00 };
    static const unsigned char LeadOnly[] = { 0x82, 0x00 };
    static const unsigned char Mixed[] = { 'q', 0x82, 0xa0, 0x00 };
    static const unsigned char Dangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char ZText[] = { 'z', 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char Invalid[] = { 'a', 0x82, 'A', 'x', 0x00 };

    Check(Text, Empty, 0, 1, Locale);
    Check(Text, X, 3, 0, Locale);
    Check(Text, CX, 3, 0, Locale);
    Check(Text, Z, 0, 1, Locale);
    Check(Text, Pair, 1, 0, Locale);
    Check(Text, Pair2, 0, 1, Locale);
    Check(Text, TrailOnly, 0, 1, Locale);
    Check(Text, LeadOnly, 0, 0, Locale);
    Check(Text, Mixed, 1, 0, Locale);
    Check(Dangling, LeadOnly, 0, 0, Locale);
    Check(ZText, LeadOnly, 0, 0, Locale);
    Check(Invalid, X, 3, 0, Locale);
}

static void
TestJapaneseNullLocale(void)
{
    static const unsigned char Text[] = { 'a', 0x82, 0xa0, 'x', 0x00 };
    static const unsigned char Empty[] = "";
    static const unsigned char CX[] = "cx";
    static const unsigned char X[] = "x";
    static const unsigned char Z[] = "z";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char Pair2[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char TrailOnly[] = { 0xa0, 0x00 };
    static const unsigned char LeadOnly[] = { 0x82, 0x00 };
    static const unsigned char Mixed[] = { 'q', 0x82, 0xa0, 0x00 };
    static const unsigned char Dangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char Invalid[] = { 'a', 0x82, 'A', 'x', 0x00 };

    Check(Text, Empty, 0, 1, NULL);
    Check(Text, X, 3, 0, NULL);
    Check(Text, CX, 3, 0, NULL);
    Check(Text, Z, 0, 1, NULL);
    Check(Text, Pair, 1, 0, NULL);
    Check(Text, Pair2, 1, 0, NULL);
    Check(Text, TrailOnly, 2, 0, NULL);
    Check(Text, LeadOnly, 1, 0, NULL);
    Check(Text, Mixed, 1, 0, NULL);
    Check(Dangling, LeadOnly, 1, 0, NULL);
    Check(Invalid, X, 3, 0, NULL);
}

START_TEST(_mbspbrk)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int CodePage;

    p_mbspbrk_l = (PFN_mbspbrk_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbspbrk_l");
    ok(p_mbspbrk_l != NULL, "_mbspbrk_l is not exported\n");
    if (!p_mbspbrk_l)
        return;

    CLocale = _create_locale(LC_CTYPE, "C");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    ok(CLocale != NULL, "_create_locale failed for C\n");
    ok(JapaneseLocale != NULL, "_create_locale failed for Japanese\n");
    if (!CLocale || !JapaneseLocale)
        return;

    TestValidationC(CLocale);
    TestValidationJapanese(JapaneseLocale);
    TestC(CLocale);
    TestJapanese(JapaneseLocale);

    ok(setlocale(LC_CTYPE, "C") != NULL, "setlocale C failed\n");
    TestC(NULL);
    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale Japanese failed\n");
    TestJapaneseNullLocale();

    CodePage = _getmbcp();
    ok(_setmbcp(932) == 0, "_setmbcp(932) failed\n");
    TestJapanese(NULL);
    _setmbcp(CodePage);

    _free_locale(CLocale);
    _free_locale(JapaneseLocale);
    setlocale(LC_CTYPE, "C");
}
