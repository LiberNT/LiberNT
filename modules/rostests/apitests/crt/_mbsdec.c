/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsdec, _ismbslead and _ismbstrail
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
CheckContext(
    _In_z_ const unsigned char *String,
    _In_ int Position,
    _In_opt_ _locale_t Locale,
    _In_ int ExpectedLead,
    _In_ int ExpectedTrail,
    _In_ int ExpectedDecrement)
{
    const unsigned char *Current = String + Position;
    const unsigned char *Decrement;
    int Result;

    errno = 0;
    Result = _ismbslead_l(String, Current, Locale);
    ok_int(Result, ExpectedLead);
    ok_int(errno, 0);

    errno = 0;
    Result = _ismbstrail_l(String, Current, Locale);
    ok_int(Result, ExpectedTrail);
    ok_int(errno, 0);

    errno = 0;
    Decrement = _mbsdec_l(String, Current, Locale);
    ok_ptr(Decrement, ExpectedDecrement < 0 ? NULL : String + ExpectedDecrement);
    ok_int(errno, 0);
}

static void
CheckInvalid(_In_opt_ _locale_t Locale)
{
    static const unsigned char Ascii[] = "abc";
    int Result;
    unsigned char *Decrement;

    errno = 0;
    Result = _ismbslead_l(NULL, Ascii + 1, Locale);
    ok_int(Result, 0);
    ok_int(errno, EINVAL);
    errno = 0;
    Result = _ismbslead_l(Ascii, NULL, Locale);
    ok_int(Result, 0);
    ok_int(errno, EINVAL);

    errno = 0;
    Result = _ismbstrail_l(NULL, Ascii + 1, Locale);
    ok_int(Result, 0);
    ok_int(errno, EINVAL);
    errno = 0;
    Result = _ismbstrail_l(Ascii, NULL, Locale);
    ok_int(Result, 0);
    ok_int(errno, EINVAL);

    errno = 0;
    Decrement = _mbsdec_l(NULL, Ascii + 1, Locale);
    ok_ptr(Decrement, NULL);
    ok_int(errno, EINVAL);
    errno = 0;
    Decrement = _mbsdec_l(Ascii, NULL, Locale);
    ok_ptr(Decrement, NULL);
    ok_int(errno, EINVAL);

    errno = 0;
    Decrement = _mbsdec_l(Ascii, Ascii, Locale);
    ok_ptr(Decrement, NULL);
    ok_int(errno, 0);
    errno = 0;
    Decrement = _mbsdec_l(Ascii + 1, Ascii, Locale);
    ok_ptr(Decrement, NULL);
    ok_int(errno, 0);
}

START_TEST(_mbsdec)
{
    static const unsigned char Ascii[] = "abc";
    static const unsigned char Empty[] = "";
    static const unsigned char Pair[] = { 0x82, 0xa0, 0x41, 0 };
    static const unsigned char InvalidTrail[] = { 0x82, 0x20, 0x41, 0 };
    static const unsigned char Dangling[] = { 0x82, 0 };
    static const unsigned char Overlap[] = { 0x82, 0x82, 0xa0, 0x41, 0 };
    static const unsigned char Triple[] = { 0x82, 0x82, 0x82, 0xa0, 0 };
    static const unsigned char LeadAscii[] = { 0x82, 0x41, 0 };
    static const unsigned char TrailFirst[] = { 0xa0, 0x41, 0 };
    static const unsigned char NulMiddle[] = { 0x41, 0, 0x82, 0xa0, 0 };
    static const unsigned char NulTriple[] = { 0x41, 0, 0x82, 0x82, 0x82, 0xa0, 0 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    CheckInvalid(NULL);
    CheckContext(Ascii, 1, NULL, 0, 0, 0);
    CheckContext(Pair, 1, NULL, 0, 0, 0);

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckInvalid(JapaneseLocale);
    CheckInvalid(CLocale);

    CheckContext(Empty, 0, JapaneseLocale, 0, 0, -1);
    CheckContext(Ascii, 0, JapaneseLocale, 0, 0, -1);
    CheckContext(Ascii, 1, JapaneseLocale, 0, 0, 0);
    CheckContext(Ascii, 2, JapaneseLocale, 0, 0, 1);
    CheckContext(Ascii, 3, JapaneseLocale, 0, 0, 2);

    CheckContext(Pair, 0, JapaneseLocale, -1, 0, -1);
    CheckContext(Pair, 1, JapaneseLocale, 0, -1, 0);
    CheckContext(Pair, 2, JapaneseLocale, 0, 0, 0);
    CheckContext(Pair, 3, JapaneseLocale, 0, 0, 2);

    CheckContext(InvalidTrail, 0, JapaneseLocale, -1, 0, -1);
    CheckContext(InvalidTrail, 1, JapaneseLocale, 0, -1, 0);
    CheckContext(InvalidTrail, 2, JapaneseLocale, 0, 0, 0);
    CheckContext(InvalidTrail, 3, JapaneseLocale, 0, 0, 2);

    CheckContext(Dangling, 0, JapaneseLocale, -1, 0, -1);
    CheckContext(Dangling, 1, JapaneseLocale, 0, -1, 0);

    CheckContext(Overlap, 0, JapaneseLocale, -1, 0, -1);
    CheckContext(Overlap, 1, JapaneseLocale, 0, -1, 0);
    CheckContext(Overlap, 2, JapaneseLocale, 0, 0, 0);
    CheckContext(Overlap, 3, JapaneseLocale, 0, 0, 2);
    CheckContext(Overlap, 4, JapaneseLocale, 0, 0, 3);

    CheckContext(Triple, 0, JapaneseLocale, -1, 0, -1);
    CheckContext(Triple, 1, JapaneseLocale, 0, -1, 0);
    CheckContext(Triple, 2, JapaneseLocale, -1, 0, 0);
    CheckContext(Triple, 3, JapaneseLocale, 0, -1, 2);
    CheckContext(Triple, 4, JapaneseLocale, 0, 0, 2);

    CheckContext(LeadAscii, 0, JapaneseLocale, -1, 0, -1);
    CheckContext(LeadAscii, 1, JapaneseLocale, 0, -1, 0);
    CheckContext(LeadAscii, 2, JapaneseLocale, 0, 0, 0);

    CheckContext(TrailFirst, 0, JapaneseLocale, 0, 0, -1);
    CheckContext(TrailFirst, 1, JapaneseLocale, 0, 0, 0);
    CheckContext(TrailFirst, 2, JapaneseLocale, 0, 0, 1);

    CheckContext(NulMiddle, 0, JapaneseLocale, 0, 0, -1);
    CheckContext(NulMiddle, 1, JapaneseLocale, 0, 0, 0);
    CheckContext(NulMiddle, 2, JapaneseLocale, 0, 0, 1);
    CheckContext(NulMiddle, 3, JapaneseLocale, 0, 0, 2);
    CheckContext(NulMiddle, 4, JapaneseLocale, 0, 0, 2);

    CheckContext(NulTriple, 2, JapaneseLocale, 0, 0, 1);
    CheckContext(NulTriple, 3, JapaneseLocale, 0, 0, 2);
    CheckContext(NulTriple, 4, JapaneseLocale, 0, 0, 2);
    CheckContext(NulTriple, 5, JapaneseLocale, 0, 0, 4);
    CheckContext(NulTriple, 6, JapaneseLocale, 0, 0, 4);

    CheckContext(Pair, 1, CLocale, 0, 0, 0);
    CheckContext(Overlap, 2, CLocale, 0, 0, 1);
    CheckContext(Pair, 1, NULL, 0, 0, 0);
    CheckContext(Overlap, 2, NULL, 0, 0, 1);

    ok_int(_setmbcp(932), 0);
    CheckContext(Pair, 1, NULL, 0, -1, 0);
    CheckContext(Overlap, 2, NULL, 0, 0, 0);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
