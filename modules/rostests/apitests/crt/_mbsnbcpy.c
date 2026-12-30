/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsnbcpy
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
CheckByteCopy(const unsigned char *Source, size_t Count,
              const unsigned char *Expected, size_t ExpectedSize,
              int ExpectedErrno, _locale_t Locale)
{
    unsigned char Buffer[16];
    unsigned char *Result;

    memset(Buffer, 0xaa, sizeof(Buffer));
    errno = 0xdead;
    Result = _mbsnbcpy_l(Buffer, Source, Count, Locale);
    ok(Result == Buffer, "Wrong return pointer %p\n", Result);
    ok_int(errno, ExpectedErrno);
    ok(!memcmp(Buffer, Expected, ExpectedSize), "Wrong output bytes %02x %02x %02x %02x %02x %02x\n", Buffer[0], Buffer[1], Buffer[2], Buffer[3], Buffer[4], Buffer[5]);
}

START_TEST(_mbsnbcpy)
{
    static const unsigned char PairX[] = { 0x82, 0xa0, 'X', 0x00 };
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char Dangling[] = { 0x82, 0x00 };
    static const unsigned char Abc[] = "abc";
    static const unsigned char Cut[] = { 0x00, 0xaa, 0xaa };
    static const unsigned char PairSentinel[] = { 0x82, 0xa0, 0xaa };
    static const unsigned char PairXSentinel[] = { 0x82, 0xa0, 'X', 0xaa };
    static const unsigned char PairXNull[] = { 0x82, 0xa0, 'X', 0x00 };
    static const unsigned char PairPadded[] = { 0x82, 0xa0, 0x00, 0x00, 0xaa };
    static const unsigned char Dangling2[] = { 0x00, 0x00, 0xaa };
    static const unsigned char Dangling4[] = { 0x00, 0x00, 0x00, 0x00, 0xaa };
    static const unsigned char AbcPadded[] = { 'a', 'b', 'c', 0x00, 0x00, 0xaa };
    static const unsigned char LowBytes[] = { 0x82, 0xaa, 0xaa };
    unsigned char *Result;
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    errno = 0xdead;
    Result = _mbsnbcpy_l(NULL, Pair, 0, JapaneseLocale);
    ok(Result == NULL, "Wrong return pointer %p\n", Result);
    ok_int(errno, 0xdead);
    errno = 0xdead;
    Result = _mbsnbcpy_l(NULL, Pair, 2, JapaneseLocale);
    ok(Result == NULL, "Wrong return pointer %p\n", Result);
    ok_int(errno, EINVAL);

    CheckByteCopy(PairX, 1, Cut, sizeof(Cut), 0xdead, JapaneseLocale);
    CheckByteCopy(PairX, 2, PairSentinel, sizeof(PairSentinel), 0xdead, JapaneseLocale);
    CheckByteCopy(PairX, 3, PairXSentinel, sizeof(PairXSentinel), 0xdead, JapaneseLocale);
    CheckByteCopy(PairX, 4, PairXNull, sizeof(PairXNull), 0xdead, JapaneseLocale);
    CheckByteCopy(Pair, 4, PairPadded, sizeof(PairPadded), 0xdead, JapaneseLocale);
    CheckByteCopy(Dangling, 2, Dangling2, sizeof(Dangling2), 0xdead, JapaneseLocale);
    CheckByteCopy(Dangling, 4, Dangling4, sizeof(Dangling4), 0xdead, JapaneseLocale);
    CheckByteCopy(Abc, 5, AbcPadded, sizeof(AbcPadded), 0xdead, JapaneseLocale);
    CheckByteCopy(PairX, 1, LowBytes, sizeof(LowBytes), 0xdead, CLocale);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
