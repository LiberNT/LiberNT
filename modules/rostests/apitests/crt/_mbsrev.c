/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbsrev
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void CheckReverse(const char *name,
                         const unsigned char *input,
                         size_t input_size,
                         _locale_t locale,
                         int plain,
                         const unsigned char *expected,
                         size_t expected_size,
                         int expected_errno)
{
    unsigned char buffer[32];
    unsigned char *result = (unsigned char *)(ULONG_PTR)1;

    memset(buffer, 0xa5, sizeof(buffer));
    memcpy(buffer, input, input_size);
    *_errno() = 0;
    result = plain ? _mbsrev(buffer) : _mbsrev_l(buffer, locale);

    ok(result == buffer, "%s result=%p buffer=%p\n", name, result, buffer);
    ok(!memcmp(buffer, expected, expected_size), "%s bytes differ\n", name);
    ok(*_errno() == expected_errno, "%s errno=%d expected=%d\n", name, *_errno(), expected_errno);
}

START_TEST(_mbsrev)
{
    static const unsigned char ascii[] = "abc";
    static const unsigned char ascii_reversed[] = "cba";
    static const unsigned char one[] = "a";
    static const unsigned char empty[] = "";
    static const unsigned char dbcs[] = {0x82, 0xa0, 0x82, 0xa1, 0x41, 0};
    static const unsigned char dbcs_reversed[] = {0x41, 0x82, 0xa1, 0x82, 0xa0, 0};
    static const unsigned char dbcs_byte_reversed[] = {0x41, 0xa1, 0x82, 0xa0, 0x82, 0};
    static const unsigned char dbcs_x[] = {0x82, 0xa0, 0};
    static const unsigned char orphan[] = {0x41, 0x82, 0};
    static const unsigned char orphan_dropped[] = {0x41, 0};
    static const unsigned char orphan_byte_reversed[] = {0x82, 0x41, 0};
    static const unsigned char bad_trail[] = {0x82, 0x20, 0x41, 0};
    static const unsigned char bad_trail_reversed[] = {0x41, 0x82, 0x20, 0};
    static const unsigned char middle_pair[] = {0x82, 0x41, 0x42, 0};
    static const unsigned char middle_pair_reversed[] = {0x42, 0x82, 0x41, 0};
    _locale_t japanese;
    _locale_t c_locale;
    unsigned char *result = (unsigned char *)(ULONG_PTR)1;

    *_errno() = 0;
    StartSeh()
        result = _mbsrev(NULL);
    EndSeh(STATUS_SUCCESS);
    ok(result == NULL, "null plain result=%p\n", result);
    ok(*_errno() == EINVAL, "null plain errno=%d\n", *_errno());

    *_errno() = 0;
    StartSeh()
        result = _mbsrev_l(NULL, NULL);
    EndSeh(STATUS_SUCCESS);
    ok(result == NULL, "null locale result=%p\n", result);
    ok(*_errno() == EINVAL, "null locale errno=%d\n", *_errno());

    CheckReverse("ascii", ascii, sizeof(ascii), NULL, TRUE, ascii_reversed, sizeof(ascii_reversed), 0);
    CheckReverse("one", one, sizeof(one), NULL, TRUE, one, sizeof(one), 0);
    CheckReverse("empty", empty, sizeof(empty), NULL, TRUE, empty, sizeof(empty), 0);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    c_locale = _create_locale(LC_CTYPE, "C");
    ok(japanese != NULL && c_locale != NULL, "locale missing\n");
    if (!japanese || !c_locale)
        return;

    CheckReverse("dbcs", dbcs, sizeof(dbcs), japanese, FALSE, dbcs_reversed, sizeof(dbcs_reversed), 0);
    CheckReverse("dbcs-one", dbcs_x, sizeof(dbcs_x), japanese, FALSE, dbcs_x, sizeof(dbcs_x), 0);
    CheckReverse("dbcs-orphan", orphan, sizeof(orphan), japanese, FALSE, orphan_dropped, sizeof(orphan_dropped), EINVAL);
    CheckReverse("dbcs-bad-trail", bad_trail, sizeof(bad_trail), japanese, FALSE, bad_trail_reversed, sizeof(bad_trail_reversed), 0);
    CheckReverse("dbcs-middle-pair", middle_pair, sizeof(middle_pair), japanese, FALSE, middle_pair_reversed, sizeof(middle_pair_reversed), 0);

    CheckReverse("c-dbcs", dbcs, sizeof(dbcs), c_locale, FALSE, dbcs_byte_reversed, sizeof(dbcs_byte_reversed), 0);
    CheckReverse("null-dbcs", dbcs, sizeof(dbcs), NULL, FALSE, dbcs_byte_reversed, sizeof(dbcs_byte_reversed), 0);
    CheckReverse("plain-dbcs", dbcs, sizeof(dbcs), NULL, TRUE, dbcs_byte_reversed, sizeof(dbcs_byte_reversed), 0);
    CheckReverse("c-orphan", orphan, sizeof(orphan), c_locale, FALSE, orphan_byte_reversed, sizeof(orphan_byte_reversed), 0);
    CheckReverse("null-orphan", orphan, sizeof(orphan), NULL, FALSE, orphan_byte_reversed, sizeof(orphan_byte_reversed), 0);
    CheckReverse("plain-orphan", orphan, sizeof(orphan), NULL, TRUE, orphan_byte_reversed, sizeof(orphan_byte_reversed), 0);

    _free_locale(japanese);
    _free_locale(c_locale);
}
