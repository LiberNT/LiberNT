/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsnlen
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckLength(
    _In_z_ const char *Name,
    _In_z_ const unsigned char *String,
    _In_ size_t MaxCount,
    _In_opt_ _locale_t Locale,
    _In_ BOOLEAN Plain,
    _In_ size_t Expected)
{
    size_t Result;

    errno = 0;
    Result = Plain ? _mbsnlen(String, MaxCount) : _mbsnlen_l(String, MaxCount, Locale);
    ok_eq_size(Result, Expected);
    ok_int(errno, 0);
    trace("%s-%u: %u\n", Name, (unsigned int)MaxCount, (unsigned int)Result);
}

START_TEST(_mbsnlen)
{
    static const unsigned char Ascii[] = "abc";
    static const unsigned char Japanese[] = { 0x82, 0xa0, 0x82, 0xa1, 0x41, 0 };
    static const unsigned char OrphanLead[] = { 0x41, 0x82, 0 };
    static const unsigned char InvalidTrail[] = { 0x82, 0x20, 0x41, 0 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    StartSeh()
        (void)_mbsnlen(NULL, 1);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsnlen_l(NULL, 1, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckLength("ascii", Ascii, 0, NULL, TRUE, 0);
    CheckLength("ascii", Ascii, 1, NULL, TRUE, 1);
    CheckLength("ascii", Ascii, 3, NULL, TRUE, 3);
    CheckLength("ascii", Ascii, 4, NULL, TRUE, 3);
    CheckLength("ascii", Ascii, 99, NULL, TRUE, 3);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckLength("japanese", Japanese, 1, JapaneseLocale, FALSE, 1);
    CheckLength("japanese", Japanese, 2, JapaneseLocale, FALSE, 2);
    CheckLength("japanese", Japanese, 3, JapaneseLocale, FALSE, 3);
    CheckLength("japanese", Japanese, 4, JapaneseLocale, FALSE, 4);
    CheckLength("japanese", Japanese, 5, JapaneseLocale, FALSE, 5);
    CheckLength("japanese", Japanese, 6, JapaneseLocale, FALSE, 3);
    CheckLength("japanese", Japanese, 99, JapaneseLocale, FALSE, 3);

    CheckLength("orphan", OrphanLead, 1, JapaneseLocale, FALSE, 1);
    CheckLength("orphan", OrphanLead, 2, JapaneseLocale, FALSE, 2);
    CheckLength("orphan", OrphanLead, 3, JapaneseLocale, FALSE, 1);
    CheckLength("invalid-trail", InvalidTrail, 1, JapaneseLocale, FALSE, 1);
    CheckLength("invalid-trail", InvalidTrail, 2, JapaneseLocale, FALSE, 2);
    CheckLength("invalid-trail", InvalidTrail, 3, JapaneseLocale, FALSE, 3);
    CheckLength("invalid-trail", InvalidTrail, 4, JapaneseLocale, FALSE, 2);

    CheckLength("explicit-c", Japanese, 2, CLocale, FALSE, 2);
    CheckLength("null-locale", Japanese, 2, NULL, FALSE, 2);
    CheckLength("plain", Japanese, 2, NULL, TRUE, 2);
    CheckLength("null-locale-orphan", OrphanLead, 2, NULL, FALSE, 2);
    CheckLength("plain-orphan", OrphanLead, 2, NULL, TRUE, 2);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
