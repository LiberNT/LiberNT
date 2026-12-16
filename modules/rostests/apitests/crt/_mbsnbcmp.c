/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsnbcmp and _mbsnbicmp
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <limits.h>
#include <locale.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckCompare(
    _In_z_ const char *Name,
    _In_z_ const unsigned char *String,
    _In_z_ const unsigned char *Compare,
    _In_ size_t Length,
    _In_opt_ _locale_t Locale,
    _In_ int Expected,
    _In_ int ExpectedInsensitive)
{
    int Result;

    errno = 0;
    Result = _mbsnbcmp_l(String, Compare, Length, Locale);
    ok_int(Result, Expected);
    ok_int(errno, 0);

    errno = 0;
    Result = _mbsnbicmp_l(String, Compare, Length, Locale);
    ok_int(Result, ExpectedInsensitive);
    ok_int(errno, 0);

    trace("%s-%u: %d/%d\n", Name, (unsigned int)Length, Result, ExpectedInsensitive);
}

static void
CheckInvalidInsensitive(
    _In_z_ const unsigned char *String,
    _In_z_ const unsigned char *Compare,
    _In_opt_ _locale_t Locale)
{
    int Result;

    errno = 0;
    Result = _mbsnbicmp_l(String, Compare, 1, Locale);
    ok_int(Result, INT_MAX);
    ok_int(errno, EINVAL);
}

START_TEST(_mbsnbcmp)
{
    static const unsigned char AsciiA[] = "a";
    static const unsigned char AsciiB[] = "b";
    static const unsigned char AsciiAB[] = "ab";
    static const unsigned char AsciiMixed[] = "aB";
    static const unsigned char AsciiAC[] = "ac";
    static const unsigned char AsciiUpperA[] = "A";
    static const unsigned char X[] = { 0x82, 0xa0, 0 };
    static const unsigned char Y[] = { 0x82, 0xa1, 0 };
    static const unsigned char XA[] = { 0x82, 0xa0, 0x41, 0 };
    static const unsigned char XB[] = { 0x82, 0xa0, 0x42, 0 };
    static const unsigned char Dangling[] = { 0x82, 0 };
    static const unsigned char DanglingX[] = { 0x82, 0, 0x78, 0 };
    static const unsigned char DanglingY[] = { 0x82, 0, 0x79, 0 };
    static const unsigned char InvalidTrail[] = { 0x82, 0x20, 0 };
    static const unsigned char FullWidthA[] = { 0x82, 0x60, 0 };
    static const unsigned char FullWidthLowerA[] = { 0x82, 0x81, 0 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int Result;

    ok_int(_mbsnbcmp_l(NULL, NULL, 0, NULL), 0);
    ok_int(_mbsnbicmp_l(NULL, NULL, 0, NULL), 0);

    StartSeh()
        (void)_mbsnbcmp_l(NULL, AsciiA, 1, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsnbcmp_l(AsciiA, NULL, 1, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckInvalidInsensitive(NULL, AsciiA, NULL);
    CheckInvalidInsensitive(AsciiA, NULL, NULL);

    CheckCompare("initial-a-b", AsciiA, AsciiB, 1, NULL, -1, -1);
    CheckCompare("initial-equal", AsciiA, AsciiA, 1, NULL, 0, 0);
    CheckCompare("initial-prefix-case", AsciiAB, AsciiMixed, 1, NULL, 0, 0);
#ifdef _M_IX86
    CheckCompare("initial-case", AsciiAB, AsciiMixed, 2, NULL, 'b' - 'B', 0);
    CheckCompare("initial-short", AsciiA, AsciiAC, 2, NULL, -'c', -1);
    CheckCompare("initial-uppercase", AsciiA, AsciiUpperA, 1, NULL, 'a' - 'A', 0);
#else
    CheckCompare("initial-case", AsciiAB, AsciiMixed, 2, NULL, 1, 0);
    CheckCompare("initial-short", AsciiA, AsciiAC, 2, NULL, -1, -99);
    CheckCompare("initial-uppercase", AsciiA, AsciiUpperA, 1, NULL, 1, 0);
#endif

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    errno = 0;
    Result = _mbsnbcmp_l(NULL, AsciiA, 1, JapaneseLocale);
    ok_int(Result, INT_MAX);
    ok_int(errno, EINVAL);
    errno = 0;
    Result = _mbsnbcmp_l(AsciiA, NULL, 1, JapaneseLocale);
    ok_int(Result, INT_MAX);
    ok_int(errno, EINVAL);
    CheckInvalidInsensitive(NULL, AsciiA, JapaneseLocale);
    CheckInvalidInsensitive(AsciiA, NULL, JapaneseLocale);
    StartSeh()
        (void)_mbsnbcmp_l(NULL, AsciiA, 1, CLocale);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsnbcmp_l(AsciiA, NULL, 1, CLocale);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckCompare("explicit-c-lead", X, Y, 1, CLocale, 0, 0);
    CheckCompare("different-pair", X, Y, 1, JapaneseLocale, 0, 0);
    CheckCompare("different-pair", X, Y, 2, JapaneseLocale, -1, -1);
    CheckCompare("same-pair", X, X, 1, JapaneseLocale, 0, 0);
    CheckCompare("same-pair", X, X, 2, JapaneseLocale, 0, 0);
    CheckCompare("same-pair", X, X, 3, JapaneseLocale, 0, 0);
    CheckCompare("pair-dangling", X, Dangling, 1, JapaneseLocale, 0, 0);
    CheckCompare("pair-dangling", X, Dangling, 2, JapaneseLocale, 1, 1);
    CheckCompare("dangling", Dangling, Dangling, 1, JapaneseLocale, 0, 0);
    CheckCompare("dangling", Dangling, Dangling, 2, JapaneseLocale, 0, 0);
    CheckCompare("dangling-sentinel", DanglingX, DanglingY, 1, JapaneseLocale, 0, 0);
    CheckCompare("dangling-ascii", Dangling, AsciiA, 1, JapaneseLocale, -1, -1);
    CheckCompare("dangling-ascii", Dangling, AsciiA, 2, JapaneseLocale, -1, -1);
    CheckCompare("pair-ascii", XA, XB, 2, JapaneseLocale, 0, 0);
    CheckCompare("pair-ascii", XA, XB, 3, JapaneseLocale, -1, -1);
    CheckCompare("pair-prefix", X, XA, 2, JapaneseLocale, 0, 0);
    CheckCompare("pair-prefix", X, XA, 3, JapaneseLocale, -1, -1);
    CheckCompare("invalid-trail", InvalidTrail, InvalidTrail, 1, JapaneseLocale, 0, 0);
    CheckCompare("invalid-trail", InvalidTrail, InvalidTrail, 2, JapaneseLocale, 0, 0);
    CheckCompare("valid-invalid", X, InvalidTrail, 1, JapaneseLocale, 0, 0);
    CheckCompare("valid-invalid", X, InvalidTrail, 2, JapaneseLocale, 1, 1);
    CheckCompare("fullwidth-case", FullWidthA, FullWidthLowerA, 1, JapaneseLocale, 0, 0);
    CheckCompare("fullwidth-case", FullWidthA, FullWidthLowerA, 2, JapaneseLocale, -1, 0);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
