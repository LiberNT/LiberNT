#include <apitest.h>
#include <limits.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckN(const unsigned char *S1, const unsigned char *S2, size_t Count,
       int Expected, int ExpectedErrno, _locale_t Locale)
{
    int Result;

    errno = 0;
    Result = _mbsnbcoll_l(S1, S2, Count, Locale);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);
}

static void
CheckFull(const unsigned char *S1, const unsigned char *S2,
          int Expected, int ExpectedErrno, _locale_t Locale)
{
    int Result;

    errno = 0;
    Result = _mbscoll_l(S1, S2, Locale);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);
}

static void
CheckValidatedN(const unsigned char *S1, const unsigned char *S2,
                int Expected, int ExpectedErrno, _locale_t Locale)
{
    int Result;

    errno = 0;
    Result = 0;
    StartSeh()
        Result = _mbsnbcoll_l(S1, S2, 1, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);
}

static void
CheckValidatedFull(const unsigned char *S1, const unsigned char *S2,
                   int Expected, int ExpectedErrno, _locale_t Locale)
{
    int Result;

    errno = 0;
    Result = 0;
    StartSeh()
        Result = _mbscoll_l(S1, S2, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);
}

static void
TestValidation(_locale_t JapaneseLocale)
{
    static const unsigned char A[] = "a";

    CheckValidatedN(NULL, A, _NLSCMPERROR, EINVAL, JapaneseLocale);
    CheckValidatedN(A, NULL, _NLSCMPERROR, EINVAL, JapaneseLocale);
    CheckN(NULL, NULL, 0, 0, 0, JapaneseLocale);
    {
        int Result;

        errno = 0;
        Result = 0;
        StartSeh()
            Result = _mbsnbcoll_l(A, A, (size_t)INT_MAX + 1, JapaneseLocale);
        EndSeh(STATUS_SUCCESS);
        ok_int(Result, _NLSCMPERROR);
        ok_int(errno, EINVAL);
    }
    CheckValidatedFull(NULL, A, _NLSCMPERROR, EINVAL, JapaneseLocale);
    CheckValidatedFull(A, NULL, _NLSCMPERROR, EINVAL, JapaneseLocale);
}

static void
TestByteCollation(_locale_t JapaneseLocale, _locale_t CLocale)
{
    static const unsigned char A[] = "a";
    static const unsigned char B[] = "b";
    static const unsigned char AA[] = "A";
    static const unsigned char ABC[] = "abc";
    static const unsigned char ABD[] = "abd";
    static const unsigned char AB[] = "ab";
    static const unsigned char Hyphen[] = "a-b";
    static const unsigned char EmbeddedX[] = { 'a', 0x00, 'x', 0x00 };
    static const unsigned char EmbeddedY[] = { 'a', 0x00, 'y', 0x00 };

    CheckN(A, B, 1, -1, 0, JapaneseLocale);
    CheckN(B, A, 1, 1, 0, JapaneseLocale);
    CheckN(A, A, 1, 0, 0, JapaneseLocale);
    CheckN(A, AA, 1, -1, 0, JapaneseLocale);
    CheckN(ABC, AB, 2, 0, 0, JapaneseLocale);
    CheckN(ABC, ABD, 2, 0, 0, JapaneseLocale);
    CheckN(ABC, ABD, 3, -1, 0, JapaneseLocale);
    CheckN(EmbeddedX, EmbeddedY, 3, 0, 0, JapaneseLocale);
    CheckN(EmbeddedX, EmbeddedY, 4, 0, 0, JapaneseLocale);
    CheckN(Hyphen, AB, 3, -1, 0, JapaneseLocale);
    CheckFull(Hyphen, AB, -1, 0, JapaneseLocale);

#ifdef _M_IX86
    CheckN(A, AA, 1, 'a' - 'A', 0, CLocale);
    CheckN(Hyphen, AB, 3, '-' - 'b', 0, CLocale);
#else
    CheckN(A, AA, 1, 1, 0, CLocale);
    CheckN(Hyphen, AB, 3, -1, 0, CLocale);
#endif
    CheckFull(A, AA, 1, 0, CLocale);
}

static void
TestMultibyteCollation(_locale_t JapaneseLocale, _locale_t CLocale)
{
    static const unsigned char A[] = "a";
    static const unsigned char Empty[] = "";
    static const unsigned char PairA[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char PairB[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char PairAscii[] = { 0x82, 0xa0, 'A', 0x00 };
    static const unsigned char Dangling[] = { 0x82, 0x00 };
    static const unsigned char InvalidTrail[] = { 0x82, 'A', 0x00 };

    CheckN(PairA, A, 2, 1, 0, JapaneseLocale);
    CheckN(PairA, PairB, 2, -1, 0, JapaneseLocale);
    CheckN(PairAscii, PairA, 3, 1, 0, JapaneseLocale);
    CheckFull(PairA, PairB, -1, 0, JapaneseLocale);

    CheckN(PairA, PairB, 1, _NLSCMPERROR, EINVAL, JapaneseLocale);
    CheckN(PairA, Dangling, 1, _NLSCMPERROR, EINVAL, JapaneseLocale);
    CheckN(PairA, InvalidTrail, 2, _NLSCMPERROR, EINVAL, JapaneseLocale);
    CheckFull(PairA, InvalidTrail, _NLSCMPERROR, EINVAL, JapaneseLocale);

    CheckN(Empty, PairA, 1, 0, 0, JapaneseLocale);
    CheckN(PairA, Empty, 1, 0, 0, JapaneseLocale);

    CheckN(PairA, PairB, 1, 0, 0, CLocale);
    CheckN(PairA, Dangling, 1, 0, 0, CLocale);
#ifdef _M_IX86
    CheckN(PairA, InvalidTrail, 2, 0xa0 - 'A', 0, CLocale);
#else
    CheckN(PairA, InvalidTrail, 2, 1, 0, CLocale);
#endif
}

START_TEST(_mbscoll)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    TestValidation(JapaneseLocale);
    TestByteCollation(JapaneseLocale, CLocale);
    TestMultibyteCollation(JapaneseLocale, CLocale);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
