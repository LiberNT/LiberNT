/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for _mbsnextc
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
CheckNext(const unsigned char *String, unsigned int Expected, _locale_t Locale)
{
    unsigned int Value;

    errno = 0xdead;
    Value = _mbsnextc_l(String, Locale);
    ok_int(Value, Expected);
    ok_int(errno, 0xdead);
}

START_TEST(_mbsnextc)
{
    static const unsigned char Ascii[] = "A";
    static const unsigned char Empty[] = "";
    static const unsigned char Pair[] = { 0x82, 0xa0, 'A', 0x00 };
    static const unsigned char InvalidTrail[] = { 0x82, 'A', 0x00 };
    static const unsigned char DanglingLead[] = { 0x82, 0x00, 'A', 0x00 };
    static const unsigned char TrailOnly[] = { 0xa0, 0x00 };
    static const unsigned char NonLead[] = { 0xff, 0x00 };
    unsigned int Value;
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

    CheckNext(Ascii, 'A', JapaneseLocale);
    CheckNext(Empty, 0, JapaneseLocale);
    CheckNext(Pair, 0x82a0, JapaneseLocale);
    CheckNext(InvalidTrail, 0x8241, JapaneseLocale);
    CheckNext(DanglingLead, 0x82, JapaneseLocale);
    CheckNext(TrailOnly, 0xa0, JapaneseLocale);
    CheckNext(NonLead, 0xff, JapaneseLocale);

    CheckNext(Ascii, 'A', CLocale);
    CheckNext(Empty, 0, CLocale);
    CheckNext(Pair, 0x82, CLocale);
    CheckNext(DanglingLead, 0x82, CLocale);

    Value = 0xdead;
    errno = 0xdead;
    StartSeh()
        Value = _mbsnextc_l(NULL, JapaneseLocale);
    EndSeh(STATUS_SUCCESS);
    ok_int(Value, 0);
    ok_int(errno, EINVAL);

    Value = 0xdead;
    errno = 0xdead;
    StartSeh()
        Value = _mbsnextc(NULL);
    EndSeh(STATUS_SUCCESS);
    ok_int(Value, 0);
    ok_int(errno, EINVAL);

    OriginalCodePage = _getmbcp();
    errno = 0xdead;
    ok_int(_mbsnextc(Pair), 0x82);
    ok_int(errno, 0xdead);

    ok_int(_setmbcp(932), 0);
    errno = 0xdead;
    ok_int(_mbsnextc(Pair), 0x82a0);
    ok_int(errno, 0xdead);
    _setmbcp(OriginalCodePage);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
