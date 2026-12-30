/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbscspn and _mbspbrk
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
    span = plain ? _mbscspn(string, set) : _mbscspn_l(string, set, locale);
    position = plain ? _mbspbrk(string, set) : _mbspbrk_l(string, set, locale);
    offset = position ? (int)(position - string) : -1;

    ok(span == expected_span, "%s span=%Iu expected=%Iu\n", name, span, expected_span);
    ok(offset == expected_offset, "%s offset=%d expected=%d\n", name, offset, expected_offset);
    ok(*_errno() == 0, "%s errno=%d\n", name, *_errno());
}

START_TEST(_mbscspn)
{
    static const unsigned char ascii[] = "xxabcx";
    static const unsigned char ascii_set[] = "abc";
    static const unsigned char ascii_z[] = "z";
    static const unsigned char empty[] = "";
    static const unsigned char dbcs[] = {0x82, 0xa0, 0x82, 0xa1, 'A', 0};
    static const unsigned char dbcs_mid[] = {0x41, 0x82, 0xa0, 0x41, 0};
    static const unsigned char dbcs_x[] = {0x82, 0xa0, 0};
    static const unsigned char dbcs_y[] = {0x82, 0xa1, 0};
    static const unsigned char lead_only_set[] = {0x82, 0};
    static const unsigned char other_lead_set[] = {0x83, 0};
    static const unsigned char bad_trail_string[] = {0x82, 0x20, 0x41, 0};
    static const unsigned char bad_trail_set[] = {0x82, 0x20, 0};
    static const unsigned char mismatched_pair[] = {0x82, 0xa1, 0};
    _locale_t japanese;
    _locale_t c_locale;
    unsigned char *position;

    StartSeh()
        (void)_mbscspn(NULL, ascii_set);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbscspn(ascii, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbscspn_l(NULL, ascii_set, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbscspn_l(ascii, NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbspbrk(NULL, ascii_set);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbspbrk(ascii, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbspbrk_l(NULL, ascii_set, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbspbrk_l(ascii, NULL, NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);

    CheckSpan("ascii", ascii, ascii_set, NULL, TRUE, 2, 2);
    CheckSpan("ascii-first", ascii_set, ascii_set, NULL, TRUE, 0, 0);
    CheckSpan("ascii-none", ascii, ascii_z, NULL, TRUE, 6, -1);
    CheckSpan("empty-set", ascii, empty, NULL, TRUE, 6, -1);
    CheckSpan("empty-string", empty, ascii_set, NULL, TRUE, 0, -1);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    c_locale = _create_locale(LC_CTYPE, "C");
    ok(japanese != NULL && c_locale != NULL, "locale missing\n");
    if (!japanese || !c_locale)
        return;

    *_errno() = 0;
    position = _mbspbrk_l(NULL, ascii_set, japanese);
    ok(position == NULL, "japanese-null-string position=%p\n", position);
    ok(*_errno() == EINVAL, "japanese-null-string errno=%d\n", *_errno());
    *_errno() = 0;
    position = _mbspbrk_l(ascii, NULL, japanese);
    ok(position == NULL, "japanese-null-set position=%p\n", position);
    ok(*_errno() == EINVAL, "japanese-null-set errno=%d\n", *_errno());

    CheckSpan("dbcs-x-start", dbcs, dbcs_x, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-x-middle", dbcs_mid, dbcs_x, japanese, FALSE, 1, 1);
    CheckSpan("dbcs-y", dbcs, dbcs_y, japanese, FALSE, 2, 2);
    CheckSpan("dbcs-bad-string", bad_trail_string, bad_trail_set, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-bad-set", dbcs, bad_trail_set, japanese, FALSE, 5, -1);
    CheckSpan("dbcs-mismatch", mismatched_pair, dbcs_x, japanese, FALSE, 2, -1);
    CheckSpan("dbcs-lead-set", dbcs, lead_only_set, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-other-lead-set", dbcs, other_lead_set, japanese, FALSE, 0, 0);
    CheckSpan("dbcs-lead-ascii", dbcs_mid, lead_only_set, japanese, FALSE, 0, 0);
    CheckSpan("empty-lead-set", empty, lead_only_set, japanese, FALSE, 0, -1);

    CheckSpan("c-mismatch", mismatched_pair, dbcs_x, c_locale, FALSE, 0, 0);
    CheckSpan("null-mismatch", mismatched_pair, dbcs_x, NULL, FALSE, 0, 0);
    CheckSpan("plain-mismatch", mismatched_pair, dbcs_x, NULL, TRUE, 0, 0);
    CheckSpan("c-bad-set", dbcs, bad_trail_set, c_locale, FALSE, 0, 0);
    CheckSpan("null-bad-set", dbcs, bad_trail_set, NULL, FALSE, 0, 0);
    CheckSpan("plain-bad-set", dbcs, bad_trail_set, NULL, TRUE, 0, 0);

    _free_locale(japanese);
    _free_locale(c_locale);
}
