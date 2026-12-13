/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsncpy and _mbsnbcpy
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
CheckCopy(
    _In_ int ByteWise,
    _In_z_ const unsigned char *Source,
    _In_ size_t Count,
    _In_opt_ _locale_t Locale,
    _In_reads_bytes_(ExpectedLength) const unsigned char *Expected,
    _In_ size_t ExpectedLength)
{
    unsigned char Dest[24];
    unsigned char *Result;

    memset(Dest, 0xaa, sizeof(Dest));
    errno = 0;
    if (ByteWise)
        Result = _mbsnbcpy_l(Dest, Source, Count, Locale);
    else
        Result = _mbsncpy_l(Dest, Source, Count, Locale);
    ok_ptr(Result, Dest);
    ok_int(errno, 0);
    ok(!memcmp(Dest, Expected, ExpectedLength), "incorrect copied bytes\n");
    ok_int(Dest[ExpectedLength], 0xaa);
}

static void
CheckInvalid(_In_ int ByteWise, _In_opt_ _locale_t Locale)
{
    unsigned char Dest[8];
    static const unsigned char Ascii[] = "abc";
    unsigned char *Result;

    memset(Dest, 0xaa, sizeof(Dest));
    errno = 0;
    if (ByteWise)
        Result = _mbsnbcpy_l(NULL, Ascii, 1, Locale);
    else
        Result = _mbsncpy_l(NULL, Ascii, 1, Locale);
    ok_ptr(Result, NULL);
    ok_int(errno, EINVAL);

    errno = 0;
    if (ByteWise)
        Result = _mbsnbcpy_l(Dest, NULL, 1, Locale);
    else
        Result = _mbsncpy_l(Dest, NULL, 1, Locale);
    ok_ptr(Result, NULL);
    ok_int(errno, EINVAL);
    ok_int(Dest[0], 0xaa);

    errno = 0;
    if (ByteWise)
        Result = _mbsnbcpy_l(Dest, NULL, 0, Locale);
    else
        Result = _mbsncpy_l(Dest, NULL, 0, Locale);
    ok_ptr(Result, Dest);
    ok_int(errno, 0);
    ok_int(Dest[0], 0xaa);

    errno = 0;
    if (ByteWise)
        Result = _mbsnbcpy_l(NULL, Ascii, 0, Locale);
    else
        Result = _mbsncpy_l(NULL, Ascii, 0, Locale);
    ok_ptr(Result, NULL);
    ok_int(errno, 0);
}

START_TEST(_mbsncpy)
{
    static const unsigned char Nothing[] = "";
    static const unsigned char Ascii[] = "abc";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x41, 0 };
    static const unsigned char InvalidTrail[] = { 0x82, 0x20, 0x41, 0 };
    static const unsigned char Dangling[] = { 0x82, 0 };
    static const unsigned char Overlap[] = { 0x82, 0x82, 0xa0, 0x41, 0 };
    static const unsigned char LeadAscii[] = { 0x82, 0x41, 0 };
    static const unsigned char Empty3[] = { 0, 0, 0 };
    static const unsigned char Ascii4[] = { 'a', 'b', 'c', 0 };
    static const unsigned char Ascii5[] = { 'a', 'b', 'c', 0, 0 };
    static const unsigned char Pair1[] = { 0x82, 0xa0 };
    static const unsigned char Pair2[] = { 0x82, 0xa0, 'A' };
    static const unsigned char Pair4[] = { 0x82, 0xa0, 'A', 0, 0 };
    static const unsigned char Invalid1[] = { 0x82, 0x20 };
    static const unsigned char Zero1[] = { 0 };
    static const unsigned char Zero2[] = { 0, 0 };
    static const unsigned char Zero4[] = { 0, 0, 0, 0 };
    static const unsigned char Overlap1[] = { 0x82, 0x82 };
    static const unsigned char Overlap2[] = { 0x82, 0x82, 0xa0 };
    static const unsigned char LeadAscii1[] = { 0x82, 'A' };
    static const unsigned char LeadTruncated[] = { 0x82, 0 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    CheckInvalid(0, NULL);
    CheckInvalid(1, NULL);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckInvalid(0, JapaneseLocale);
    CheckInvalid(1, JapaneseLocale);

    CheckCopy(0, Nothing, 0, JapaneseLocale, Nothing, 0);
    CheckCopy(0, Nothing, 3, JapaneseLocale, Empty3, 3);
    CheckCopy(0, Ascii, 4, JapaneseLocale, Ascii4, 4);
    CheckCopy(0, Ascii, 5, JapaneseLocale, Ascii5, 5);
    CheckCopy(0, Pair, 1, JapaneseLocale, Pair1, 2);
    CheckCopy(0, Pair, 2, JapaneseLocale, Pair2, 3);
    CheckCopy(0, Pair, 4, JapaneseLocale, Pair4, 5);
    CheckCopy(0, InvalidTrail, 1, JapaneseLocale, Invalid1, 2);
    CheckCopy(0, Dangling, 1, JapaneseLocale, Zero2, 2);
    CheckCopy(0, Dangling, 3, JapaneseLocale, Zero4, 4);
    CheckCopy(0, Overlap, 1, JapaneseLocale, Overlap1, 2);
    CheckCopy(0, Overlap, 2, JapaneseLocale, Overlap2, 3);
    CheckCopy(0, LeadAscii, 1, JapaneseLocale, LeadAscii1, 2);

    CheckCopy(1, Nothing, 0, JapaneseLocale, Nothing, 0);
    CheckCopy(1, Nothing, 3, JapaneseLocale, Empty3, 3);
    CheckCopy(1, Ascii, 4, JapaneseLocale, Ascii4, 4);
    CheckCopy(1, Pair, 1, JapaneseLocale, Zero1, 1);
    CheckCopy(1, Pair, 2, JapaneseLocale, Pair1, 2);
    CheckCopy(1, Pair, 4, JapaneseLocale, Pair4, 4);
    CheckCopy(1, InvalidTrail, 1, JapaneseLocale, Zero1, 1);
    CheckCopy(1, InvalidTrail, 2, JapaneseLocale, Invalid1, 2);
    CheckCopy(1, Dangling, 1, JapaneseLocale, Zero1, 1);
    CheckCopy(1, Dangling, 2, JapaneseLocale, Zero2, 2);
    CheckCopy(1, Overlap, 1, JapaneseLocale, Zero1, 1);
    CheckCopy(1, Overlap, 2, JapaneseLocale, Overlap1, 2);
    CheckCopy(1, Overlap, 3, JapaneseLocale, Overlap2, 3);
    CheckCopy(1, LeadAscii, 1, JapaneseLocale, Zero1, 1);
    CheckCopy(1, LeadAscii, 2, JapaneseLocale, LeadAscii1, 2);

    CheckCopy(0, Pair, 1, CLocale, Pair1, 1);
    CheckCopy(1, Pair, 1, CLocale, Pair1, 1);
    CheckCopy(0, Dangling, 2, CLocale, LeadTruncated, 2);
    CheckCopy(1, Overlap, 3, CLocale, Overlap2, 3);

    CheckCopy(0, Pair, 1, NULL, Pair1, 1);
    CheckCopy(1, Pair, 1, NULL, Pair1, 1);

    ok_int(_setmbcp(932), 0);
    CheckCopy(0, Pair, 1, NULL, Pair1, 2);
    CheckCopy(1, Pair, 1, NULL, Zero1, 1);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
