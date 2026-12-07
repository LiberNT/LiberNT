#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include <string.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckCall(unsigned char *Buf, const unsigned char *Delim, unsigned char **Ctx,
          _locale_t Locale, int First, int TokenOffset, int CtxOffset,
          int ExpectedErrno, const unsigned char *ExpectedToken, size_t TokenLength)
{
    unsigned char *Token;

    errno = 0;
    Token = _mbstok_s_l(First ? Buf : NULL, Delim, Ctx, Locale);
    if (TokenOffset < 0)
        ok_ptr(Token, NULL);
    else
    {
        ok_ptr(Token, Buf + TokenOffset);
        ok(!memcmp(Token, ExpectedToken, TokenLength), "token bytes differ\n");
    }
    ok_ptr(*Ctx, Buf + CtxOffset);
    ok_int(errno, ExpectedErrno);
}

static void
CheckValidation(unsigned char *Buf, const unsigned char *Delim, _locale_t Locale)
{
    unsigned char *Ctx;
    unsigned char *Token;

    Ctx = Buf;
    errno = 0;
    Token = Buf;
    StartSeh()
        Token = _mbstok_s_l(Buf, Delim, NULL, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_ptr(Token, NULL);
    ok_int(errno, EINVAL);

    errno = 0;
    Token = Buf;
    StartSeh()
        Token = _mbstok_s_l(Buf, NULL, &Ctx, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_ptr(Token, NULL);
    ok_int(errno, EINVAL);

    Ctx = NULL;
    errno = 0;
    Token = Buf;
    StartSeh()
        Token = _mbstok_s_l(NULL, Delim, &Ctx, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_ptr(Token, NULL);
    ok_int(errno, EINVAL);

    Ctx = Buf;
    errno = 0;
    Token = _mbstok_s_l(NULL, Delim, &Ctx, Locale);
    ok_ptr(Token, Buf);
    ok_int(errno, 0);
}

static void
TestJapanese(_locale_t Locale)
{
    static const unsigned char Comma[] = ",";
    static const unsigned char FullSpace[] = { 0x81, 0x40, 0x00 };
    static const unsigned char BadDelim[] = { ',', 0x82, 0x00 };
    static const unsigned char PairDelim[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char TrailDelim[] = { 0xa0, 0x00 };
    static const unsigned char ExpAb[] = "ab";
    static const unsigned char ExpCd[] = "cd";
    static const unsigned char ExpEf[] = "ef";
    static const unsigned char ExpA[] = "a";
    static const unsigned char ExpB[] = "b";
    static const unsigned char ExpX[] = "x";
    static const unsigned char PairA[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char PairB[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char PairComma[] = { 0x82, 0xa0, ',', 0x00 };
    static const unsigned char InvalidToken[] = { 'a', 0x82, 'A', 'b', 0x00 };
    unsigned char Buf[32];
    unsigned char *Ctx;

    strcpy((char *)Buf, "ab,cd,,ef");
    Ctx = NULL;
    CheckCall(Buf, Comma, &Ctx, Locale, 1, 0, 3, 0, ExpAb, sizeof(ExpAb));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, 3, 6, 0, ExpCd, sizeof(ExpCd));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, 7, 9, 0, ExpEf, sizeof(ExpEf));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, -1, 9, 0, NULL, 0);

    memcpy(Buf, "\x82\xa0,\x82\xa1", 6);
    Ctx = NULL;
    CheckCall(Buf, Comma, &Ctx, Locale, 1, 0, 3, 0, PairA, sizeof(PairA));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, 3, 5, 0, PairB, sizeof(PairB));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, -1, 5, 0, NULL, 0);

    memcpy(Buf, "a\x81\x40""b", 5);
    Ctx = NULL;
    CheckCall(Buf, FullSpace, &Ctx, Locale, 1, 0, 3, 0, ExpA, sizeof(ExpA));
    CheckCall(Buf, FullSpace, &Ctx, Locale, 0, 3, 4, 0, ExpB, sizeof(ExpB));
    CheckCall(Buf, FullSpace, &Ctx, Locale, 0, -1, 4, 0, NULL, 0);

    strcpy((char *)Buf, "ab,cd,,ef");
    Ctx = NULL;
    CheckCall(Buf, BadDelim, &Ctx, Locale, 1, 0, 3, EILSEQ, ExpAb, sizeof(ExpAb));
    CheckCall(Buf, BadDelim, &Ctx, Locale, 0, 3, 6, EILSEQ, ExpCd, sizeof(ExpCd));
    CheckCall(Buf, BadDelim, &Ctx, Locale, 0, 7, 9, EILSEQ, ExpEf, sizeof(ExpEf));
    CheckCall(Buf, BadDelim, &Ctx, Locale, 0, -1, 9, 0, NULL, 0);

    memcpy(Buf, "\x82\xa0,\x82\xa1", 6);
    Ctx = NULL;
    CheckCall(Buf, PairDelim, &Ctx, Locale, 1, 0, 5, 0, PairComma, sizeof(PairComma));
    CheckCall(Buf, PairDelim, &Ctx, Locale, 0, -1, 5, 0, NULL, 0);

    memcpy(Buf, "a\x82" "Ab", 5);
    Ctx = NULL;
    CheckCall(Buf, Comma, &Ctx, Locale, 1, 0, 4, 0, InvalidToken, sizeof(InvalidToken));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, -1, 4, 0, NULL, 0);

    memcpy(Buf, "a\x82", 3);
    Ctx = NULL;
    CheckCall(Buf, Comma, &Ctx, Locale, 1, 0, 1, 0, ExpA, sizeof(ExpA));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, -1, 1, 0, NULL, 0);

    memcpy(Buf, "\x82\xa0\xa0x", 5);
    Ctx = NULL;
    CheckCall(Buf, TrailDelim, &Ctx, Locale, 1, 0, 3, 0, PairA, sizeof(PairA));
    CheckCall(Buf, TrailDelim, &Ctx, Locale, 0, 3, 4, 0, ExpX, sizeof(ExpX));
    CheckCall(Buf, TrailDelim, &Ctx, Locale, 0, -1, 4, 0, NULL, 0);

    strcpy((char *)Buf, "ab");
    CheckValidation(Buf, Comma, Locale);
}

static void
TestC(_locale_t Locale)
{
    static const unsigned char Comma[] = ",";
    static const unsigned char FullSpace[] = { 0x81, 0x40, 0x00 };
    static const unsigned char PairDelim[] = { 0x82, 0xa1, 0x00 };
    static const unsigned char TrailDelim[] = { 0xa0, 0x00 };
    static const unsigned char ExpA[] = "a";
    static const unsigned char ExpB[] = "b";
    static const unsigned char ExpX[] = "x";
    static const unsigned char ExpTrailComma[] = { 0xa0, ',', 0x00 };
    static const unsigned char ExpDangling[] = { 'a', 0x82, 0x00 };
    static const unsigned char ExpLead[] = { 0x82, 0x00 };
    unsigned char Buf[32];
    unsigned char *Ctx;

    memcpy(Buf, "a\x81\x40""b", 5);
    Ctx = NULL;
    CheckCall(Buf, FullSpace, &Ctx, Locale, 1, 0, 2, 0, ExpA, sizeof(ExpA));
    CheckCall(Buf, FullSpace, &Ctx, Locale, 0, 3, 4, 0, ExpB, sizeof(ExpB));
    CheckCall(Buf, FullSpace, &Ctx, Locale, 0, -1, 4, 0, NULL, 0);

    memcpy(Buf, "\x82\xa0,\x82\xa1", 6);
    Ctx = NULL;
    CheckCall(Buf, PairDelim, &Ctx, Locale, 1, 1, 4, 0, ExpTrailComma, sizeof(ExpTrailComma));
    CheckCall(Buf, PairDelim, &Ctx, Locale, 0, -1, 5, 0, NULL, 0);

    memcpy(Buf, "a\x82", 3);
    Ctx = NULL;
    CheckCall(Buf, Comma, &Ctx, Locale, 1, 0, 2, 0, ExpDangling, sizeof(ExpDangling));
    CheckCall(Buf, Comma, &Ctx, Locale, 0, -1, 2, 0, NULL, 0);

    memcpy(Buf, "\x82\xa0\xa0x", 5);
    Ctx = NULL;
    CheckCall(Buf, TrailDelim, &Ctx, Locale, 1, 0, 2, 0, ExpLead, sizeof(ExpLead));
    CheckCall(Buf, TrailDelim, &Ctx, Locale, 0, 3, 4, 0, ExpX, sizeof(ExpX));
    CheckCall(Buf, TrailDelim, &Ctx, Locale, 0, -1, 4, 0, NULL, 0);
}

START_TEST(_mbstok)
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

    {
        unsigned char GlobalBuf[] = { 'a', 0x81, 0x40, 'b', 0x00 };
        static const unsigned char GlobalDelim[] = { 0x81, 0x40, 0x00 };
        unsigned char *Token;

        errno = 0;
        Token = _mbstok(NULL, GlobalDelim);
        ok_ptr(Token, NULL);
        ok_int(errno, EINVAL);

        Token = _mbstok(GlobalBuf, GlobalDelim);
        ok_ptr(Token, GlobalBuf);
        ok(!memcmp(Token, "a", 2), "first global token differs\n");
        Token = _mbstok(NULL, GlobalDelim);
        ok_ptr(Token, GlobalBuf + 3);
        ok(!memcmp(Token, "b", 2), "second global token differs\n");
        Token = _mbstok(NULL, GlobalDelim);
        ok_ptr(Token, NULL);
    }

    TestJapanese(JapaneseLocale);
    TestC(CLocale);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
