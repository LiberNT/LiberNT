/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide ASCII classification and case conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <wctype.h>

#undef iswascii

typedef wint_t (__cdecl *TOW)(wint_t);
typedef wint_t (__cdecl *TOW_L)(wint_t, _locale_t);

static void CheckAscii(wint_t Input, int Expected)
{
    int Result;
    int Error;

    errno = 7;
    Result = iswascii(Input);
    Error = errno;
    ok(Result == Expected, "iswascii U+%04X result %d expected %d\n",
       (unsigned int)Input, Result, Expected);
    ok(Error == 7, "iswascii U+%04X errno %d expected 7\n",
       (unsigned int)Input, Error);
}

static void CheckConversion(TOW Function, wint_t Input, wint_t Expected, const char *Name)
{
    wint_t Result;
    int Error;

    errno = 7;
    Result = Function(Input);
    Error = errno;
    ok(Result == Expected, "%s U+%04X result U+%04X expected U+%04X\n",
       Name, (unsigned int)Input, (unsigned int)Result, (unsigned int)Expected);
    ok(Error == 7, "%s U+%04X errno %d expected 7\n",
       Name, (unsigned int)Input, Error);
}

static void CheckLocaleConversion(TOW_L Function, wint_t Input, wint_t Expected, const char *Name, _locale_t Locale)
{
    wint_t Result;
    int Error;

    errno = 7;
    Result = Function(Input, Locale);
    Error = errno;
    ok(Result == Expected, "%s U+%04X result U+%04X expected U+%04X\n",
       Name, (unsigned int)Input, (unsigned int)Result, (unsigned int)Expected);
    ok(Error == 7, "%s U+%04X errno %d expected 7\n",
       Name, (unsigned int)Input, Error);
}

START_TEST(wctype_case_ascii_l)
{
    _locale_t Latin1 = _create_locale(LC_CTYPE, ".1252");
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");

    ok(Latin1 != NULL, "Latin-1 locale creation failed\n");
    ok(CLocale != NULL, "C locale creation failed\n");

    CheckAscii(0x0000, 1);
    CheckAscii(L'A', 1);
    CheckAscii(0x007f, 1);
    CheckAscii(0x0080, 0);
    CheckAscii(0x00ff, 0);
    CheckAscii(WEOF, 0);

    CheckConversion(towlower, L'A', L'a', "towlower");
    CheckConversion(towlower, L'Z', L'z', "towlower");
    CheckConversion(towlower, L'a', L'a', "towlower");
    CheckConversion(towlower, L'0', L'0', "towlower");
    CheckConversion(towlower, L'_', L'_', "towlower");
    CheckConversion(towlower, WEOF, WEOF, "towlower");

    CheckConversion(towupper, L'a', L'A', "towupper");
    CheckConversion(towupper, L'z', L'Z', "towupper");
    CheckConversion(towupper, L'A', L'A', "towupper");
    CheckConversion(towupper, L'0', L'0', "towupper");
    CheckConversion(towupper, L'!', L'!', "towupper");
    CheckConversion(towupper, WEOF, WEOF, "towupper");

    if (Latin1)
    {
        CheckLocaleConversion(_towlower_l, L'A', L'a', "towlower-latin1", Latin1);
        CheckLocaleConversion(_towupper_l, L'a', L'A', "towupper-latin1", Latin1);
        CheckLocaleConversion(_towlower_l, 0x00c4, 0x00e4, "towlower-latin1", Latin1);
        CheckLocaleConversion(_towupper_l, 0x00e4, 0x00c4, "towupper-latin1", Latin1);
    }
    if (CLocale)
    {
        CheckLocaleConversion(_towlower_l, 0x00c4, 0x00c4, "towlower-c", CLocale);
        CheckLocaleConversion(_towupper_l, 0x00e4, 0x00e4, "towupper-c", CLocale);
    }
    CheckLocaleConversion(_towlower_l, L'A', L'a', "towlower-null-locale", NULL);
    CheckLocaleConversion(_towupper_l, L'a', L'A', "towupper-null-locale", NULL);
    CheckLocaleConversion(_towlower_l, WEOF, WEOF, "towlower-null-locale", NULL);
    CheckLocaleConversion(_towupper_l, WEOF, WEOF, "towupper-null-locale", NULL);

    if (Latin1)
        _free_locale(Latin1);
    if (CLocale)
        _free_locale(CLocale);
}
