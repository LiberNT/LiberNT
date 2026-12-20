/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsset
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
CheckSet(const unsigned char *Initial, size_t InitialSize,
         unsigned int Fill,
         const unsigned char *Expected, size_t ExpectedSize,
         int ExpectedErrno, _locale_t Locale)
{
    unsigned char Buffer[16];
    unsigned char *Result;

    memset(Buffer, 0xaa, sizeof(Buffer));
    memcpy(Buffer, Initial, InitialSize);
    errno = 0xdead;
    Result = _mbsset_l(Buffer, Fill, Locale);
    ok(Result == Buffer, "Wrong return pointer %p\n", Result);
    ok_int(errno, ExpectedErrno);
    ok(!memcmp(Buffer, Expected, ExpectedSize), "Wrong output bytes\n");
}

START_TEST(_mbsset)
{
    static const unsigned char Abcd[] = { 'a', 'b', 'c', 'd', 0x00 };
    static const unsigned char Abc[] = { 'a', 'b', 'c', 0x00 };
    static const unsigned char TwoPairs[] = { 0x82, 0xa0, 0x82, 0xa0, 0x00 };
    static const unsigned char PairSpace[] = { 0x82, 0xa0, ' ', 0x00 };
    static const unsigned char FourSpaces[] = { ' ', ' ', ' ', ' ', 0x00 };
    static const unsigned char ThreeSpaces[] = { ' ', ' ', ' ', 0x00 };
    static const unsigned char Zs[] = { 'Z', 'Z', 'Z', 'Z', 0x00 };
    static const unsigned char Nulls[] = { 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const unsigned char LowBytes[] = { 0xa0, 0xa0, 0xa0, 0xa0, 0x00 };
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
    Result = _mbsset_l(NULL, 0x82a0, JapaneseLocale);
    ok(Result == NULL, "Wrong return pointer %p\n", Result);
    ok_int(errno, EINVAL);

    CheckSet(Abcd, sizeof(Abcd), 0x82a0, TwoPairs, sizeof(TwoPairs), 0xdead, JapaneseLocale);
    CheckSet(Abc, sizeof(Abc), 0x82a0, PairSpace, sizeof(PairSpace), 0xdead, JapaneseLocale);
    CheckSet(Abcd, sizeof(Abcd), 0x8200, FourSpaces, sizeof(FourSpaces), EINVAL, JapaneseLocale);
    CheckSet(Abc, sizeof(Abc), 0x8200, ThreeSpaces, sizeof(ThreeSpaces), EINVAL, JapaneseLocale);
    CheckSet(Abcd, sizeof(Abcd), 'Z', Zs, sizeof(Zs), 0xdead, JapaneseLocale);
    CheckSet(Abcd, sizeof(Abcd), 0, Nulls, sizeof(Nulls), 0xdead, JapaneseLocale);
    CheckSet(Abcd, sizeof(Abcd), 0x82a0, LowBytes, sizeof(LowBytes), 0xdead, CLocale);
    CheckSet(Abcd, sizeof(Abcd), 0x8200, Nulls, sizeof(Nulls), 0xdead, CLocale);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
