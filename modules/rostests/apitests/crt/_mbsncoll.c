#include <apitest.h>
#include <limits.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
Check(const unsigned char *S1, const unsigned char *S2, size_t Count,
      int Expected, int ExpectedI, int ExpectedErrno)
{
    int Result;

    errno = 0;
    Result = _mbsncoll(S1, S2, Count);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);
    errno = 0;
    Result = _mbsnicoll(S1, S2, Count);
    ok_int(Result, ExpectedI);
    ok_int(errno, ExpectedErrno);
}

static void
CheckValidated(const unsigned char *S1, const unsigned char *S2, size_t Count,
               int Expected, int ExpectedErrno)
{
    int Result;

    errno = 0;
    Result = 0;
    StartSeh()
        Result = _mbsncoll(S1, S2, Count);
    EndSeh(STATUS_SUCCESS);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);

    errno = 0;
    Result = 0;
    StartSeh()
        Result = _mbsnicoll(S1, S2, Count);
    EndSeh(STATUS_SUCCESS);
    ok_int(Result, Expected);
    ok_int(errno, ExpectedErrno);
}

static void
TestValidation(void)
{
    static const unsigned char A[] = "a";

    CheckValidated(NULL, A, 1, _NLSCMPERROR, EINVAL);
    CheckValidated(A, NULL, 1, _NLSCMPERROR, EINVAL);
    CheckValidated(NULL, NULL, 0, 0, 0);
    CheckValidated(A, A, (size_t)INT_MAX + 1, _NLSCMPERROR, EINVAL);
}

static void
TestJapanese(void)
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

    Check(ABC, ABD, 2, 0, 0, 0);
    Check(ABC, ABD, 3, -1, -1, 0);
    Check(PairX, PairY, 1, 0, 0, 0);
    Check(PairX, PairY, 2, -1, -1, 0);
    Check(A, AA, 1, -1, 0, 0);
    Check(Hyphen, AB, 3, -1, -1, 0);
    Check(Invalid, Invalid, 1, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    Check(Invalid, A, 1, _NLSCMPERROR, _NLSCMPERROR, EINVAL);
    Check(Dangling, A, 2, 0, 0, 0);
    Check(FullUpper, FullLower, 1, 1, 0, 0);
}

static void
TestC(void)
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

    Check(ABC, ABD, 2, 0, 0, 0);
    Check(ABC, ABD, 3, -1, -1, 0);
    Check(PairX, PairY, 1, 0, 0, 0);
    Check(PairX, PairY, 2, 0, 0, 0);
#ifdef _M_IX86
    Check(A, AA, 1, 'a' - 'A', 0, 0);
    Check(Hyphen, AB, 3, -53, -1, 0);
    Check(Invalid, Invalid, 1, 0, 0, 0);
    Check(Invalid, A, 1, 33, 1, 0);
    Check(Dangling, A, 2, 130, 1, 0);
#else
    Check(A, AA, 1, 1, 0, 0);
    Check(Hyphen, AB, 3, -1, -53, 0);
    Check(Invalid, Invalid, 1, 0, 0, 0);
    Check(Invalid, A, 1, 1, 33, 0);
    Check(Dangling, A, 2, 1, 130, 0);
#endif
    Check(FullUpper, FullLower, 1, 0, 0, 0);
}

START_TEST(_mbsncoll)
{
    int OriginalCodePage;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    OriginalCodePage = _getmbcp();
    ok_int(_setmbcp(932), 0);

    TestValidation();
    TestJapanese();

    _setmbcp(OriginalCodePage);
    ok(setlocale(LC_CTYPE, "C") != NULL, "setlocale failed\n");
    TestC();
}
