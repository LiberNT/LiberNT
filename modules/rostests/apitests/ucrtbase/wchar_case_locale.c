/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-sensitive wide character case conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <wctype.h>

static void CheckLocalePair(_locale_t Locale, wint_t Input, wint_t Upper, wint_t Lower, const char *Name)
{
    wint_t UpperResult;
    wint_t LowerResult;
    int Error;

    errno = 7;
    UpperResult = _towupper_l(Input, Locale);
    Error = errno;
    ok(UpperResult == Upper, "%s upper U+%04X got U+%04X expected U+%04X\n",
       Name, (unsigned int)Input, (unsigned int)UpperResult, (unsigned int)Upper);
    ok(Error == 7, "%s upper U+%04X errno %d expected 7\n", Name, (unsigned int)Input, Error);

    errno = 7;
    LowerResult = _towlower_l(Input, Locale);
    Error = errno;
    ok(LowerResult == Lower, "%s lower U+%04X got U+%04X expected U+%04X\n",
       Name, (unsigned int)Input, (unsigned int)LowerResult, (unsigned int)Lower);
    ok(Error == 7, "%s lower U+%04X errno %d expected 7\n", Name, (unsigned int)Input, Error);
}

START_TEST(wchar_case_locale)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Latin1 = _create_locale(LC_CTYPE, ".1252");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Latin1 != NULL, "Latin-1 locale creation failed\n");

    CheckLocalePair(NULL, L'a', L'A', L'a', "null");
    CheckLocalePair(NULL, L'Z', L'Z', L'z', "null");
    CheckLocalePair(NULL, WEOF, WEOF, WEOF, "null");

    if (CLocale)
    {
        CheckLocalePair(CLocale, L'a', L'A', L'a', "C");
        CheckLocalePair(CLocale, L'Z', L'Z', L'z', "C");
        CheckLocalePair(CLocale, 0x00e4, 0x00e4, 0x00e4, "C");
        CheckLocalePair(CLocale, 0x00c4, 0x00c4, 0x00c4, "C");
    }

    if (Latin1)
    {
        CheckLocalePair(Latin1, L'a', L'A', L'a', "Latin1");
        CheckLocalePair(Latin1, L'Z', L'Z', L'z', "Latin1");
        CheckLocalePair(Latin1, 0x00e4, 0x00c4, 0x00e4, "Latin1");
        CheckLocalePair(Latin1, 0x00c4, 0x00c4, 0x00e4, "Latin1");
        CheckLocalePair(Latin1, L'0', L'0', L'0', "Latin1");
        CheckLocalePair(Latin1, WEOF, WEOF, WEOF, "Latin1");
    }

    if (CLocale)
        _free_locale(CLocale);
    if (Latin1)
        _free_locale(Latin1);
}
