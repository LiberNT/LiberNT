/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbclen and _mbsinc
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckIncrement(
    _In_z_ const char *Name,
    _In_z_ const unsigned char *String,
    _In_opt_ _locale_t Locale,
    _In_ size_t ExpectedLength)
{
    size_t Length;
    unsigned char *Next;

    errno = 0;
    Length = _mbclen_l(String, Locale);
    ok_eq_size(Length, ExpectedLength);
    ok_int(errno, 0);

    errno = 0;
    Next = _mbsinc_l(String, Locale);
    ok_eq_int((int)(Next - String), (int)ExpectedLength);
    ok_int(errno, 0);

    trace("%s: %u\n", Name, (unsigned int)Length);
}

START_TEST(_mbsinc)
{
    static const unsigned char Ascii[] = "abc";
    static const unsigned char Empty[] = "";
    static const unsigned char Japanese[] = { 0x82, 0xa0, 0x41, 0 };
    static const unsigned char InvalidTrail[] = { 0x82, 0x20, 0x41, 0 };
    static const unsigned char Dangling[] = { 0x82, 0 };
    static const unsigned char TrailFirst[] = { 0xa0, 0x41, 0 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    StartSeh()
        (void)_mbclen_l(NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsinc_l(NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckIncrement("initial-ascii", Ascii, NULL, 1);
    CheckIncrement("initial-empty", Empty, NULL, 1);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckIncrement("japanese-pair", Japanese, JapaneseLocale, 2);
    CheckIncrement("japanese-invalid-trail", InvalidTrail, JapaneseLocale, 2);
    CheckIncrement("japanese-dangling", Dangling, JapaneseLocale, 1);
    CheckIncrement("japanese-trail-first", TrailFirst, JapaneseLocale, 1);
    CheckIncrement("japanese-empty", Empty, JapaneseLocale, 1);
    CheckIncrement("explicit-c-pair", Japanese, CLocale, 1);
    CheckIncrement("null-locale-pair", Japanese, NULL, 1);
    CheckIncrement("null-locale-dangling", Dangling, NULL, 1);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
