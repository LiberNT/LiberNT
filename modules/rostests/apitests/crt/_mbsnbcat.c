/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsnbcat
 * COPYRIGHT:   Copyright 2025 Stanislav Motylkov <x86corez@gmail.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS

typedef unsigned char *(__cdecl *PFN__mbsncat)(unsigned char*, const unsigned char*, size_t);

extern VOID mbsncat_PerformTests(_In_ LPSTR fname, _In_opt_ PFN__mbsncat func);

#ifdef TEST_MSVCRT
static void
CheckByteCat(const unsigned char *Initial, size_t InitialSize,
             const unsigned char *Source, size_t Count,
             const unsigned char *Expected, size_t ExpectedSize,
             int ExpectedErrno, _locale_t Locale)
{
    unsigned char Buffer[16];
    unsigned char *Result;

    memset(Buffer, 0xaa, sizeof(Buffer));
    memcpy(Buffer, Initial, InitialSize);
    errno = 0xdead;
    Result = _mbsnbcat_l(Buffer, Source, Count, Locale);
    ok(Result == Buffer, "Wrong return pointer %p\n", Result);
    ok_int(errno, ExpectedErrno);
    ok(!memcmp(Buffer, Expected, ExpectedSize), "Wrong concatenated bytes\n");
}

static void
RunByteCatTests(void)
{
    static const unsigned char DestA[] = { 'A', 0x00 };
    static const unsigned char DestDangling[] = { 'A', 0x82, 0x00 };
    static const unsigned char DestPair[] = { 'A', 0x82, 0xa0, 0x00 };
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char PairX[] = { 0x82, 0xa0, 'X', 0x00 };
    static const unsigned char TwoPairs[] = { 0x82, 0xa0, 0x83, 0x40, 0x00 };
    static const unsigned char Dangling[] = { 0x82, 0x00 };
    static const unsigned char X[] = "X";
    static const unsigned char ExpectedA[] = { 'A', 0x00 };
    static const unsigned char ExpectedALead[] = { 'A', 0x82, 0x00 };
    static const unsigned char ExpectedAX[] = { 'A', 'X', 0x00 };
    static const unsigned char ExpectedAPair[] = { 'A', 0x82, 0xa0, 0x00 };
    static const unsigned char ExpectedAPairX[] = { 'A', 0x82, 0xa0, 'X', 0x00 };
    static const unsigned char ExpectedATwoPairs[] = { 'A', 0x82, 0xa0, 0x83, 0x40, 0x00 };
    unsigned char Buffer[16];
    unsigned char *Result;
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int OriginalCodePage;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckByteCat(DestA, sizeof(DestA), Pair, 2,
                 ExpectedAPair, sizeof(ExpectedAPair), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), Pair, 1,
                 ExpectedA, sizeof(ExpectedA), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), PairX, 3,
                 ExpectedAPairX, sizeof(ExpectedAPairX), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), TwoPairs, 3,
                 ExpectedAPair, sizeof(ExpectedAPair), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), TwoPairs, 4,
                 ExpectedATwoPairs, sizeof(ExpectedATwoPairs), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), Dangling, 2,
                 ExpectedA, sizeof(ExpectedA), EINVAL, JapaneseLocale);
    CheckByteCat(DestDangling, sizeof(DestDangling), X, 1,
                 ExpectedAX, sizeof(ExpectedAX), 0xdead, JapaneseLocale);
    CheckByteCat(DestPair, sizeof(DestPair), X, 1,
                 ExpectedAPairX, sizeof(ExpectedAPairX), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), Pair, 0,
                 ExpectedA, sizeof(ExpectedA), 0xdead, JapaneseLocale);
    CheckByteCat(DestA, sizeof(DestA), Pair, 1,
                 ExpectedALead, sizeof(ExpectedALead), 0xdead, CLocale);

    OriginalCodePage = _getmbcp();
    memset(Buffer, 0xaa, sizeof(Buffer));
    memcpy(Buffer, DestA, sizeof(DestA));
    errno = 0xdead;
    Result = _mbsnbcat(Buffer, Pair, 1);
    ok(Result == Buffer, "Wrong return pointer %p\n", Result);
    ok_int(errno, 0xdead);
    ok(!memcmp(Buffer, ExpectedALead, sizeof(ExpectedALead)), "Wrong default-locale bytes\n");

    ok_int(_setmbcp(932), 0);
    memset(Buffer, 0xaa, sizeof(Buffer));
    memcpy(Buffer, DestA, sizeof(DestA));
    errno = 0xdead;
    Result = _mbsnbcat(Buffer, Pair, 1);
    ok(Result == Buffer, "Wrong return pointer %p\n", Result);
    ok_int(errno, 0xdead);
    ok(!memcmp(Buffer, ExpectedA, sizeof(ExpectedA)), "Wrong CP932 bytes\n");
    _setmbcp(OriginalCodePage);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
#endif

START_TEST(_mbsnbcat)
{
#ifndef TEST_STATIC_CRT
    #define _mbsnbcat NULL
#endif
    mbsncat_PerformTests("_mbsnbcat", _mbsnbcat);
#ifdef TEST_MSVCRT
    RunByteCatTests();
#endif
}
