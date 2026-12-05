/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbsspn and _mbsspnp
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void CheckSpan(const char *name,
                      const unsigned char *string,
                      const unsigned char *set,
                      _locale_t locale,
                      int plain,
                      size_t expected_span,
                      int expected_offset)
{
    unsigned char *position;
    size_t span;
    int offset;

    *_errno() = 0;
    span = plain ? _mbsspn(string, set) : _mbsspn_l(string, set, locale);
    position = plain ? _mbsspnp(string, set) : _mbsspnp_l(string, set, locale);
    offset = position ? (int)(position - string) : -1;

    ok(span == expected_span, "%s span=%Iu expected=%Iu\n", name, span, expected_span);
    ok(offset == expected_offset, "%s offset=%d expected=%d\n", name, offset, expected_offset);
    ok(*_errno() == 0, "%s errno=%d\n", name, *_errno());
}

START_TEST(_mbsspn)
{
    static const unsigned char ascii[] = "abcabcx";
    static const unsigned char ascii_set[] = "abc";
    static const unsigned char ascii_x[] = "x";
    static const unsigned char empty[] = "";
    static const unsigned char dbcs[] = {0x82, 0xa0, 0x82, 0xa1, 'A', 0};
    static const unsigned char dbcs_set[] = {0x82, 0xa0, 0x82, 0xa1, 0};
    static const unsigned char dbcs_first[] = {0x82, 0xa0, 0};
    static const unsigned char lead_only_set[] = {0x82, 0};
    static const unsigned char bad_trail_string[] = {0x82, 0x20, 0x41, 0};
    static const unsigned char bad_trail_set[] = {0x82, 0x20, 0};
    static const unsigned char trail_start[] = {0xa0, 0x82, 0xa0, 0};
    static const unsigned char mismatched_pair[] = {0x82, 0xa1, 0};
    _locale_t japanese;
    _locale_t c_locale;

    StartSeh()
        (void)_mbsspn(NULL, ascii_set);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspn(ascii, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspn_l(NULL, ascii_set, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspn_l(ascii, NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspnp(NULL, ascii_set);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspnp(ascii, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspnp_l(NULL, ascii_set, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsspnp_l(ascii, NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckSpan("ascii", ascii, ascii_set, NULL, TRUE, 6, 6);
    CheckSpan("ascii-none", ascii, ascii_x, NULL, TRUE, 0, 0);
    CheckSpan("empty-set", ascii, empty, NULL, TRUE, 0, 0);
    CheckSpan("empty-string", empty, ascii_set, NULL, TRUE, 0, -1);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    c_locale = _create_locale(LC_CTYPE, "C");
    ok(japanese != NULL && c_locale != NULL, "locale missing\n");
    if (!japanese || !c_locale)
        return;

    CheckSpan("dbcs", dbcs, dbcs_set, japanese, FALSE, 4, 4);
    CheckSpan("dbcs-first", dbcs, dbcs_first, japanese, FALSE, 2, 2);
    CheckSpan("dbcs-empty-set", dbcs, empty, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-lead-set", dbcs, lead_only_set, japanese, FALSE, 5, -1);
    CheckSpan("dbcs-bad-trail", bad_trail_string, bad_trail_set, japanese, FALSE, 2, 2);
    CheckSpan("dbcs-bad-set", dbcs, bad_trail_set, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-mismatch", mismatched_pair, dbcs_first, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-trail-start", trail_start, dbcs_set, japanese, FALSE, 0, 0);

    CheckSpan("c-bad-set", dbcs, bad_trail_set, c_locale, FALSE, 1, 1);
    CheckSpan("null-bad-set", dbcs, bad_trail_set, NULL, FALSE, 1, 1);
    CheckSpan("plain-bad-set", dbcs, bad_trail_set, NULL, TRUE, 1, 1);
    CheckSpan("c-mismatch", mismatched_pair, dbcs_first, c_locale, FALSE, 1, 1);
    CheckSpan("null-mismatch", mismatched_pair, dbcs_first, NULL, FALSE, 1, 1);
    CheckSpan("plain-mismatch", mismatched_pair, dbcs_first, NULL, TRUE, 1, 1);

    _free_locale(japanese);
    _free_locale(c_locale);
}
