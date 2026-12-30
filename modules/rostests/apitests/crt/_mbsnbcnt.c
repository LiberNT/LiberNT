/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _mbsnbcnt and _mbsnccnt
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckByteCount(const unsigned char *String, size_t Count, size_t Expected, _locale_t Locale)
{
    size_t Value;

    errno = 0xdead;
    Value = _mbsnbcnt_l(String, Count, Locale);
    ok_int(Value, Expected);
    ok_int(errno, 0xdead);
}

static void
CheckCharCount(const unsigned char *String, size_t Count, size_t Expected, _locale_t Locale)
{
    size_t Value;

    errno = 0xdead;
    Value = _mbsnccnt_l(String, Count, Locale);
    ok_int(Value, Expected);
    ok_int(errno, 0xdead);
}

static void
CheckNullCounts(_locale_t Locale)
{
    size_t Value;

    Value = 0xdead;
    errno = 0xdead;
    StartSeh()
        Value = _mbsnbcnt_l(NULL, 0, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Value, 0);
    ok_int(errno, 0xdead);

    Value = 0xdead;
    errno = 0xdead;
    StartSeh()
        Value = _mbsnbcnt_l(NULL, 1, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Value, 0);
    ok_int(errno, EINVAL);

    Value = 0xdead;
    errno = 0xdead;
    StartSeh()
        Value = _mbsnccnt_l(NULL, 0, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Value, 0);
    ok_int(errno, 0xdead);

    Value = 0xdead;
    errno = 0xdead;
    StartSeh()
        Value = _mbsnccnt_l(NULL, 1, Locale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Value, 0);
    ok_int(errno, EINVAL);
}

START_TEST(_mbsnbcnt)
{
    static const unsigned char Ascii[] = "A";
    static const unsigned char Empty[] = "";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x00 };
    static const unsigned char Tail[] = { 'A', 0x82, 0xa0, 0x00 };
    static const unsigned char Dangling[] = { 'A', 0x82, 0x00 };
    static const unsigned char DanglingOnly[] = { 0x82, 0x00 };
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

    CheckByteCount(Empty, 0, 0, JapaneseLocale);
    CheckByteCount(Empty, 1, 0, JapaneseLocale);
    CheckByteCount(Ascii, 0, 0, JapaneseLocale);
    CheckByteCount(Ascii, 1, 1, JapaneseLocale);
    CheckByteCount(Ascii, 2, 1, JapaneseLocale);
    CheckByteCount(Pair, 1, 2, JapaneseLocale);
    CheckByteCount(Pair, 2, 2, JapaneseLocale);
    CheckByteCount(Tail, 1, 1, JapaneseLocale);
    CheckByteCount(Tail, 2, 3, JapaneseLocale);
    CheckByteCount(Tail, 3, 3, JapaneseLocale);
    CheckByteCount(Dangling, 1, 1, JapaneseLocale);
    CheckByteCount(Dangling, 2, 1, JapaneseLocale);
    CheckByteCount(Dangling, 3, 1, JapaneseLocale);
    CheckByteCount(DanglingOnly, 1, 0, JapaneseLocale);
    CheckByteCount(DanglingOnly, 2, 0, JapaneseLocale);

    CheckByteCount(Tail, 2, 2, CLocale);
    CheckByteCount(Tail, 3, 3, CLocale);
    CheckByteCount(Dangling, 2, 2, CLocale);

    CheckCharCount(Empty, 0, 0, JapaneseLocale);
    CheckCharCount(Empty, 1, 0, JapaneseLocale);
    CheckCharCount(Ascii, 0, 0, JapaneseLocale);
    CheckCharCount(Ascii, 1, 1, JapaneseLocale);
    CheckCharCount(Ascii, 2, 1, JapaneseLocale);
    CheckCharCount(Pair, 1, 0, JapaneseLocale);
    CheckCharCount(Pair, 2, 1, JapaneseLocale);
    CheckCharCount(Pair, 3, 1, JapaneseLocale);
    CheckCharCount(Tail, 1, 1, JapaneseLocale);
    CheckCharCount(Tail, 2, 1, JapaneseLocale);
    CheckCharCount(Tail, 3, 2, JapaneseLocale);
    CheckCharCount(Tail, 4, 2, JapaneseLocale);
    CheckCharCount(Dangling, 1, 1, JapaneseLocale);
    CheckCharCount(Dangling, 2, 1, JapaneseLocale);
    CheckCharCount(Dangling, 3, 1, JapaneseLocale);
    CheckCharCount(DanglingOnly, 1, 0, JapaneseLocale);
    CheckCharCount(DanglingOnly, 2, 0, JapaneseLocale);

    CheckCharCount(Tail, 2, 2, CLocale);
    CheckCharCount(Tail, 3, 3, CLocale);
    CheckCharCount(Dangling, 2, 2, CLocale);

    CheckNullCounts(JapaneseLocale);

    OriginalCodePage = _getmbcp();
    errno = 0xdead;
    ok_int(_mbsnbcnt(Tail, 2), 2);
    ok_int(errno, 0xdead);
    errno = 0xdead;
    ok_int(_mbsnccnt(Tail, 2), 2);
    ok_int(errno, 0xdead);

    ok_int(_setmbcp(932), 0);
    errno = 0xdead;
    ok_int(_mbsnbcnt(Tail, 2), 3);
    ok_int(errno, 0xdead);
    errno = 0xdead;
    ok_int(_mbsnccnt(Tail, 2), 1);
    ok_int(errno, 0xdead);
    _setmbcp(OriginalCodePage);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
