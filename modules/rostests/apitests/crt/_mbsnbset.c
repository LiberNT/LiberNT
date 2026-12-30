/*
 * PROJECT:     ReactOS API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsnbset
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
CheckByteSet(const unsigned char *Initial, size_t InitialSize,
             unsigned int Fill, size_t Count,
             const unsigned char *Expected, size_t ExpectedSize,
             int ExpectedErrno, _locale_t Locale)
{
    unsigned char Buffer[16];
    unsigned char *Result;

    memset(Buffer, 0xaa, sizeof(Buffer));
    memcpy(Buffer, Initial, InitialSize);
    errno = 0xdead;
    Result = _mbsnbset_l(Buffer, Fill, Count, Locale);
    ok(Result == Buffer, "Wrong return pointer %p\n", Result);
    ok_int(errno, ExpectedErrno);
    ok(!memcmp(Buffer, Expected, ExpectedSize), "Wrong output bytes\n");
}

START_TEST(_mbsnbset)
{
    static const unsigned char Abcd[] = { 'a', 'b', 'c', 'd', 0x00 };
    static const unsigned char PairCd[] = { 0x82, 0xa0, 'c', 'd', 0x00 };
    static const unsigned char TwoPairs[] = { 0x82, 0xa0, 0x82, 0xa0, 0x00 };
    static const unsigned char PairSpaceD[] = { 0x82, 0xa0, ' ', 'd', 0x00 };
    static const unsigned char SpaceBcd[] = { ' ', 'b', 'c', 'd', 0x00 };
    static const unsigned char TwoSpacesCd[] = { ' ', ' ', 'c', 'd', 0x00 };
    static const unsigned char ZZcd[] = { 'Z', 'Z', 'c', 'd', 0x00 };
    static const unsigned char LowBytes[] = { 0xa0, 0xa0, 'c', 'd', 0x00 };
    static const unsigned char TwoNullsCd[] = { 0x00, 0x00, 'c', 'd', 0x00 };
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
    Result = _mbsnbset_l(NULL, 0x82a0, 0, JapaneseLocale);
    ok(Result == NULL, "Wrong return pointer %p\n", Result);
    ok_int(errno, 0xdead);

    errno = 0xdead;
    Result = _mbsnbset_l(NULL, 0x82a0, 2, JapaneseLocale);
    ok(Result == NULL, "Wrong return pointer %p\n", Result);
    ok_int(errno, EINVAL);

    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 0,
                 Abcd, sizeof(Abcd), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 1,
                 SpaceBcd, sizeof(SpaceBcd), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 2,
                 PairCd, sizeof(PairCd), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 3,
                 PairSpaceD, sizeof(PairSpaceD), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 4,
                 TwoPairs, sizeof(TwoPairs), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 5,
                 TwoPairs, sizeof(TwoPairs), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x8200, 2,
                 TwoSpacesCd, sizeof(TwoSpacesCd), EINVAL, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x8200, 0,
                 Abcd, sizeof(Abcd), EINVAL, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 'Z', 2,
                 ZZcd, sizeof(ZZcd), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0, 2,
                 TwoNullsCd, sizeof(TwoNullsCd), 0xdead, JapaneseLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x82a0, 2,
                 LowBytes, sizeof(LowBytes), 0xdead, CLocale);
    CheckByteSet(Abcd, sizeof(Abcd), 0x8200, 2,
                 TwoNullsCd, sizeof(TwoNullsCd), 0xdead, CLocale);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
