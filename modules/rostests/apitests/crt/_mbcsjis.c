#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
CheckForward(unsigned int Input, unsigned int Expected, int ExpectedErrno, _locale_t Locale)
{
    unsigned int Result;
    int ResultErrno;

    errno = 0;
    Result = _mbcjistojms_l(Input, Locale);
    ResultErrno = errno;
    ok_hex(Result, Expected);
    ok_dec(ResultErrno, ExpectedErrno);
}

static void
CheckReverse(unsigned int Input, unsigned int Expected, int ExpectedErrno, _locale_t Locale)
{
    unsigned int Result;
    int ResultErrno;

    errno = 0;
    Result = _mbcjmstojis_l(Input, Locale);
    ResultErrno = errno;
    ok_hex(Result, Expected);
    ok_dec(ResultErrno, ExpectedErrno);
}

static void
TestForward(_locale_t JapaneseLocale)
{
    CheckForward(0x2121, 0x8140, 0, JapaneseLocale);
    CheckForward(0x2122, 0x8141, 0, JapaneseLocale);
    CheckForward(0x217e, 0x819e, 0, JapaneseLocale);
    CheckForward(0x2221, 0x819f, 0, JapaneseLocale);
    CheckForward(0x2324, 0x8243, 0, JapaneseLocale);
    CheckForward(0x2421, 0x829f, 0, JapaneseLocale);
    CheckForward(0x247e, 0x82fc, 0, JapaneseLocale);
    CheckForward(0x7e7e, 0xeffc, 0, JapaneseLocale);

    CheckForward(0x0000, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x0020, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x0041, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x2020, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x2021, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x2120, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x217f, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x7e7f, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x7f21, 0, EILSEQ, JapaneseLocale);
    CheckForward(0xffff, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x8140, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x0082, 0, EILSEQ, JapaneseLocale);
    CheckForward(0x8200, 0, EILSEQ, JapaneseLocale);
}

static void
TestReverse(_locale_t JapaneseLocale)
{
    CheckReverse(0x8140, 0x2121, 0, JapaneseLocale);
    CheckReverse(0x817e, 0x215f, 0, JapaneseLocale);
    CheckReverse(0x8180, 0x2160, 0, JapaneseLocale);
    CheckReverse(0x81fc, 0x227e, 0, JapaneseLocale);
    CheckReverse(0x824f, 0x2330, 0, JapaneseLocale);
    CheckReverse(0x8260, 0x2341, 0, JapaneseLocale);
    CheckReverse(0x8281, 0x2361, 0, JapaneseLocale);
    CheckReverse(0x829f, 0x2421, 0, JapaneseLocale);
    CheckReverse(0x82a0, 0x2422, 0, JapaneseLocale);
    CheckReverse(0x82f1, 0x2473, 0, JapaneseLocale);
    CheckReverse(0x9f40, 0x5d21, 0, JapaneseLocale);
    CheckReverse(0x9ffc, 0x5e7e, 0, JapaneseLocale);
    CheckReverse(0xe040, 0x5f21, 0, JapaneseLocale);
    CheckReverse(0xeffc, 0x7e7e, 0, JapaneseLocale);

    CheckReverse(0x0000, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0x2121, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0x817f, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0x81fd, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0xa040, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0xdf40, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0xf040, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0xfcfc, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0x0082, 0, EILSEQ, JapaneseLocale);
    CheckReverse(0x8200, 0, EILSEQ, JapaneseLocale);
}

static void
TestByteOrientedLocale(_locale_t CLocale)
{
    static const unsigned int Inputs[] =
    {
        0x0000, 0x0020, 0x0041, 0x2021, 0x2121, 0x7e7e,
        0x8140, 0x82a0, 0xeffc, 0xffff
    };
    size_t i;

    for (i = 0; i < sizeof(Inputs) / sizeof(Inputs[0]); i++)
    {
        CheckForward(Inputs[i], Inputs[i], 0, CLocale);
        CheckReverse(Inputs[i], Inputs[i], 0, CLocale);
    }
}

static void
TestNullLocale(void)
{
    int OriginalCodePage;
    unsigned int Result;
    int ResultErrno;

    OriginalCodePage = _getmbcp();

    errno = 0;
    Result = _mbcjistojms_l(0x2421, NULL);
    ResultErrno = errno;
    ok_hex(Result, 0x2421);
    ok_dec(ResultErrno, 0);
    errno = 0;
    Result = _mbcjmstojis_l(0x2421, NULL);
    ResultErrno = errno;
    ok_hex(Result, 0x2421);
    ok_dec(ResultErrno, 0);

    ok_int(_setmbcp(932), 0);

    errno = 0;
    Result = _mbcjistojms(0x2421);
    ResultErrno = errno;
    ok_hex(Result, 0x829f);
    ok_dec(ResultErrno, 0);
    errno = 0;
    Result = _mbcjmstojis(0x2421);
    ResultErrno = errno;
    ok_hex(Result, 0);
    ok_dec(ResultErrno, EILSEQ);
    errno = 0;
    Result = _mbcjistojms(0x82a0);
    ResultErrno = errno;
    ok_hex(Result, 0);
    ok_dec(ResultErrno, EILSEQ);
    errno = 0;
    Result = _mbcjmstojis(0x82a0);
    ResultErrno = errno;
    ok_hex(Result, 0x2422);
    ok_dec(ResultErrno, 0);

    _setmbcp(OriginalCodePage);
}

START_TEST(_mbcsjis)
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

    TestForward(JapaneseLocale);
    TestReverse(JapaneseLocale);
    TestByteOrientedLocale(CLocale);
    TestNullLocale();

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
