/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbslen and _mbstrlen
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#include <stdlib.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckLengthPair(
    _In_z_ const char *Name,
    _In_z_ const unsigned char *String,
    _In_opt_ _locale_t Locale,
    _In_ BOOLEAN Plain,
    _In_ size_t ExpectedMbsLen,
    _In_ int ExpectedMbsLenErrno,
    _In_ size_t ExpectedMbStrLen,
    _In_ int ExpectedMbStrLenErrno)
{
    size_t Result;

    errno = 0;
    Result = Plain ? _mbslen(String) : _mbslen_l(String, Locale);
    ok_eq_size(Result, ExpectedMbsLen);
    ok_int(errno, ExpectedMbsLenErrno);

    errno = 0;
    Result = Plain ? _mbstrlen((const char *)String) : _mbstrlen_l((const char *)String, Locale);
    ok_eq_size(Result, ExpectedMbStrLen);
    ok_int(errno, ExpectedMbStrLenErrno);

    trace("%s: %u/%u bytes\n", Name, (unsigned int)Result, (unsigned int)ExpectedMbStrLen);
}

START_TEST(_mbslen)
{
    static const unsigned char Ascii[] = "abc";
    static const unsigned char Empty[] = "";
    static const unsigned char Japanese[] = { 0x82, 0xa0, 0x82, 0xa1, 0x41, 0 };
    static const unsigned char OrphanLead[] = { 0x41, 0x82, 0 };
    static const unsigned char InvalidTrail[] = { 0x82, 0x20, 0x41, 0 };
    static const unsigned char TrailFirst[] = { 0xa0, 0x82, 0xa0, 0 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    StartSeh()
        (void)_mbslen(NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbslen_l(NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbstrlen(NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbstrlen_l(NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckLengthPair("initial-ascii", Ascii, NULL, TRUE, 3, 0, 3, 0);
    CheckLengthPair("initial-empty", Empty, NULL, TRUE, 0, 0, 0, 0);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckLengthPair("japanese-dbcs", Japanese, JapaneseLocale, FALSE, 3, 0, 3, 0);
    CheckLengthPair("japanese-orphan", OrphanLead, JapaneseLocale, FALSE,
                    1, 0, (size_t)-1, EILSEQ);
    CheckLengthPair("japanese-invalid-trail", InvalidTrail, JapaneseLocale, FALSE,
                    2, 0, (size_t)-1, EILSEQ);
    CheckLengthPair("japanese-trail-first", TrailFirst, JapaneseLocale, FALSE,
                    2, 0, (size_t)-1, EILSEQ);
    CheckLengthPair("explicit-c-dbcs", Japanese, CLocale, FALSE, 5, 0, 5, 0);
    CheckLengthPair("null-locale-dbcs", Japanese, NULL, FALSE, 5, 0, 3, 0);
    CheckLengthPair("plain-dbcs", Japanese, NULL, TRUE, 5, 0, 3, 0);
    CheckLengthPair("explicit-c-orphan", OrphanLead, CLocale, FALSE, 2, 0, 2, 0);
    CheckLengthPair("null-locale-orphan", OrphanLead, NULL, FALSE,
                    2, 0, (size_t)-1, EILSEQ);
    CheckLengthPair("plain-orphan", OrphanLead, NULL, TRUE,
                    2, 0, (size_t)-1, EILSEQ);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
