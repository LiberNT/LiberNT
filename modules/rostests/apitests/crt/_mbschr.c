/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbschr and _mbsrchr
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void CheckChar(const char *name,
                      const unsigned char *string,
                      unsigned int ch,
                      _locale_t locale,
                      int plain,
                      int expected_first,
                      int expected_last)
{
    unsigned char *first;
    unsigned char *last;
    int first_offset;
    int last_offset;

    *_errno() = 0;
    first = plain ? _mbschr(string, ch) : _mbschr_l(string, ch, locale);
    last = plain ? _mbsrchr(string, ch) : _mbsrchr_l(string, ch, locale);
    first_offset = first ? (int)(first - string) : -1;
    last_offset = last ? (int)(last - string) : -1;

    ok(first_offset == expected_first, "%s first=%d expected=%d\n", name, first_offset, expected_first);
    ok(last_offset == expected_last, "%s last=%d expected=%d\n", name, last_offset, expected_last);
    ok(*_errno() == 0, "%s errno=%d\n", name, *_errno());
}

START_TEST(_mbschr)
{
    static const unsigned char ascii[] = "abcabc";
    static const unsigned char empty[] = "";
    static const unsigned char dbcs[] = {0x82, 0xa0, 0x41, 0x82, 0xa0, 0x82, 0xa1, 0};
    static const unsigned char bad_trail[] = {0x82, 0x20, 0x41, 0};
    static const unsigned char trail_start[] = {0xa0, 0x82, 0xa0, 0};
    _locale_t japanese;
    _locale_t c_locale;
    unsigned char *result = (unsigned char *)(ULONG_PTR)1;

    *_errno() = 0;
    StartSeh()
        result = _mbschr(NULL, 'a');
    EndSeh(STATUS_SUCCESS);
    ok(result == NULL, "null chr result=%p\n", result);
    ok(*_errno() == EINVAL, "null chr errno=%d\n", *_errno());

    *_errno() = 0;
    StartSeh()
        result = _mbsrchr(NULL, 'a');
    EndSeh(STATUS_SUCCESS);
    ok(result == NULL, "null rchr result=%p\n", result);
    ok(*_errno() == EINVAL, "null rchr errno=%d\n", *_errno());

    *_errno() = 0;
    StartSeh()
        result = _mbschr_l(NULL, 'a', NULL);
    EndSeh(STATUS_SUCCESS);
    ok(result == NULL, "null chr-l result=%p\n", result);
    ok(*_errno() == EINVAL, "null chr-l errno=%d\n", *_errno());

    *_errno() = 0;
    StartSeh()
        result = _mbsrchr_l(NULL, 'a', NULL);
    EndSeh(STATUS_SUCCESS);
    ok(result == NULL, "null rchr-l result=%p\n", result);
    ok(*_errno() == EINVAL, "null rchr-l errno=%d\n", *_errno());

    CheckChar("ascii-a", ascii, 'a', NULL, TRUE, 0, 3);
    CheckChar("ascii-c", ascii, 'c', NULL, TRUE, 2, 5);
    CheckChar("ascii-z", ascii, 'z', NULL, TRUE, -1, -1);
    CheckChar("ascii-zero", ascii, 0, NULL, TRUE, 6, 6);
    CheckChar("empty-zero", empty, 0, NULL, TRUE, 0, 0);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    japanese = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    c_locale = _create_locale(LC_CTYPE, "C");
    ok(japanese != NULL && c_locale != NULL, "locale missing\n");
    if (!japanese || !c_locale)
        return;

    CheckChar("dbcs-x", dbcs, 0x82a0, japanese, FALSE, 0, 3);
    CheckChar("dbcs-y", dbcs, 0x82a1, japanese, FALSE, 5, 5);
    CheckChar("dbcs-ascii", dbcs, 0x41, japanese, FALSE, 2, 2);
    CheckChar("dbcs-lead-only", dbcs, 0x82, japanese, FALSE, -1, -1);
    CheckChar("dbcs-trail-only", dbcs, 0xa0, japanese, FALSE, -1, -1);
    CheckChar("dbcs-zero", dbcs, 0, japanese, FALSE, 7, 7);
    CheckChar("bad-trail-pair", bad_trail, 0x8220, japanese, FALSE, 0, 0);
    CheckChar("bad-trail-byte", bad_trail, 0x20, japanese, FALSE, -1, -1);
    CheckChar("trail-start-x", trail_start, 0x82a0, japanese, FALSE, 1, 1);
    CheckChar("trail-start-trail", trail_start, 0xa0, japanese, FALSE, 0, 0);

    CheckChar("c-x", dbcs, 0x82a0, c_locale, FALSE, 1, 4);
    CheckChar("c-lead", dbcs, 0x82, c_locale, FALSE, 0, 5);
    CheckChar("null-lead", dbcs, 0x82, NULL, FALSE, 0, 5);
    CheckChar("plain-lead", dbcs, 0x82, NULL, TRUE, 0, 5);
    CheckChar("c-trail", dbcs, 0xa0, c_locale, FALSE, 1, 4);
    CheckChar("null-trail", dbcs, 0xa0, NULL, FALSE, 1, 4);
    CheckChar("plain-trail", dbcs, 0xa0, NULL, TRUE, 1, 4);

    _free_locale(japanese);
    _free_locale(c_locale);
}
