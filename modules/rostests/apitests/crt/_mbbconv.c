#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static const unsigned short AsciiToMbc[] =
{
    0x8140,0x8149,0x8168,0x8194,0x8190,0x8193,0x8195,0x8166,
    0x8169,0x816a,0x8196,0x817b,0x8143,0x817c,0x8144,0x815e,
    0x824f,0x8250,0x8251,0x8252,0x8253,0x8254,0x8255,0x8256,
    0x8257,0x8258,0x8146,0x8147,0x8183,0x8181,0x8184,0x8148,
    0x8197,0x8260,0x8261,0x8262,0x8263,0x8264,0x8265,0x8266,
    0x8267,0x8268,0x8269,0x826a,0x826b,0x826c,0x826d,0x826e,
    0x826f,0x8270,0x8271,0x8272,0x8273,0x8274,0x8275,0x8276,
    0x8277,0x8278,0x8279,0x816d,0x818f,0x816e,0x814f,0x8151,
    0x8165,0x8281,0x8282,0x8283,0x8284,0x8285,0x8286,0x8287,
    0x8288,0x8289,0x828a,0x828b,0x828c,0x828d,0x828e,0x828f,
    0x8290,0x8291,0x8292,0x8293,0x8294,0x8295,0x8296,0x8297,
    0x8298,0x8299,0x829a,0x816f,0x8162,0x8170,0x8150
};

static void
CheckForward(unsigned int Input, unsigned int Expected, _locale_t Locale)
{
    unsigned int Result;
    int ResultErrno;

    errno = 0;
    Result = _mbbtombc_l(Input, Locale);
    ResultErrno = errno;
    ok_hex(Result, Expected);
    ok_dec(ResultErrno, 0);
}

static void
CheckReverse(unsigned int Input, unsigned int Expected, _locale_t Locale)
{
    unsigned int Result;
    int ResultErrno;

    errno = 0;
    Result = _mbctombb_l(Input, Locale);
    ResultErrno = errno;
    ok_hex(Result, Expected);
    ok_dec(ResultErrno, 0);
}

static void
TestForward(_locale_t JapaneseLocale)
{
    unsigned int c;

    for (c = 0x20; c <= 0x7e; c++)
        CheckForward(c, AsciiToMbc[c - 0x20], JapaneseLocale);

    CheckForward(0x00, 0x00, JapaneseLocale);
    CheckForward(0x1f, 0x1f, JapaneseLocale);
    CheckForward(0x7f, 0x7f, JapaneseLocale);
    CheckForward(0x80, 0x80, JapaneseLocale);
    CheckForward(0xa0, 0xa0, JapaneseLocale);
    CheckForward(0xe0, 0xe0, JapaneseLocale);

    CheckForward(0xa1, 0x8142, JapaneseLocale);
    CheckForward(0xa4, 0x8141, JapaneseLocale);
    CheckForward(0xa5, 0x8145, JapaneseLocale);
    CheckForward(0xa6, 0x8392, JapaneseLocale);
    CheckForward(0xb0, 0x815b, JapaneseLocale);
    CheckForward(0xb6, 0x834a, JapaneseLocale);
    CheckForward(0xc2, 0x8363, JapaneseLocale);
    CheckForward(0xca, 0x836e, JapaneseLocale);
    CheckForward(0xdc, 0x838f, JapaneseLocale);
    CheckForward(0xdd, 0x8393, JapaneseLocale);
    CheckForward(0xde, 0x814a, JapaneseLocale);
    CheckForward(0xdf, 0x814b, JapaneseLocale);
}

static void
TestReverse(_locale_t JapaneseLocale)
{
    CheckReverse(0x8140, 0x20, JapaneseLocale);
    CheckReverse(0x8151, 0x5f, JapaneseLocale);
    CheckReverse(0x8165, 0x60, JapaneseLocale);
    CheckReverse(0x816f, 0x7b, JapaneseLocale);
    CheckReverse(0x8162, 0x7c, JapaneseLocale);
    CheckReverse(0x8170, 0x7d, JapaneseLocale);
    CheckReverse(0x8150, 0x7e, JapaneseLocale);

    CheckReverse(0x824f, 0x30, JapaneseLocale);
    CheckReverse(0x8258, 0x39, JapaneseLocale);
    CheckReverse(0x8260, 0x41, JapaneseLocale);
    CheckReverse(0x8279, 0x5a, JapaneseLocale);
    CheckReverse(0x8281, 0x61, JapaneseLocale);
    CheckReverse(0x829a, 0x7a, JapaneseLocale);

    CheckReverse(0x829f, 0xa7, JapaneseLocale);
    CheckReverse(0x82a0, 0xb1, JapaneseLocale);
    CheckReverse(0x82f1, 0xdd, JapaneseLocale);
    CheckReverse(0x8340, 0xa7, JapaneseLocale);
    CheckReverse(0x838f, 0xdc, JapaneseLocale);
    CheckReverse(0x8396, 0xb9, JapaneseLocale);

    CheckReverse(0x0000, 0x0000, JapaneseLocale);
    CheckReverse(0x0041, 0x0041, JapaneseLocale);
    CheckReverse(0x813f, 0x813f, JapaneseLocale);
    CheckReverse(0x8198, 0x8198, JapaneseLocale);
    CheckReverse(0x8397, 0x8397, JapaneseLocale);
}

static void
TestByteOrientedLocale(_locale_t CLocale)
{
    CheckForward(0x41, 0x41, CLocale);
    CheckForward(0x61, 0x61, CLocale);
    CheckForward(0xa6, 0xa6, CLocale);
    CheckForward(0xdc, 0xdc, CLocale);
    CheckReverse(0x8140, 0x8140, CLocale);
    CheckReverse(0x824f, 0x824f, CLocale);
    CheckReverse(0x82a0, 0x82a0, CLocale);
}

static void
TestNullLocale(void)
{
    int OriginalCodePage;
    unsigned int Result;
    int ResultErrno;

    OriginalCodePage = _getmbcp();
    ok_int(_setmbcp(932), 0);

    errno = 0;
    Result = _mbbtombc(0x61);
    ResultErrno = errno;
    ok_hex(Result, 0x8281);
    ok_dec(ResultErrno, 0);
    errno = 0;
    Result = _mbctombb(0x8282);
    ResultErrno = errno;
    ok_hex(Result, 0x62);
    ok_dec(ResultErrno, 0);

    _setmbcp(OriginalCodePage);
}

START_TEST(_mbbconv)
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
