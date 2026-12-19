/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide ctype masks and symbol character tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <wctype.h>

#undef _iswcsym_l
#undef _iswcsymf_l
#undef _iswctype_l
#undef __iswcsym
#undef __iswcsymf

typedef int (__cdecl *ISWCTYPE_L)(wint_t, wctype_t, _locale_t);
typedef int (__cdecl *ISW_L)(wint_t, _locale_t);
typedef int (__cdecl *ISW)(wint_t);

static void CheckMask(ISWCTYPE_L Function, wint_t Input, wctype_t Mask, int Expected, const char *Name, _locale_t Locale)
{
    int Result;
    int Error;

    errno = 7;
    Result = Function(Input, Mask, Locale);
    Error = errno;
    ok(Result == Expected, "%s U+%04X mask 0x%x result %d expected %d\n",
       Name, (unsigned int)Input, (unsigned int)Mask, Result, Expected);
    ok(Error == 7, "%s U+%04X mask 0x%x errno %d expected 7\n",
       Name, (unsigned int)Input, (unsigned int)Mask, Error);
}

static void CheckDirectSymbol(ISW Function, wint_t Input, int Expected, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Result = Function(Input);
    Error = errno;
    ok(Result == Expected, "%s U+%04X result %d expected %d\n",
       Name, (unsigned int)Input, Result, Expected);
    ok(Error == 7, "%s U+%04X errno %d expected 7\n",
       Name, (unsigned int)Input, Error);
}

static void CheckSymbol(ISW_L Function, wint_t Input, int Expected, const char *Name, _locale_t Locale)
{
    int Result;
    int Error;

    errno = 7;
    Result = Function(Input, Locale);
    Error = errno;
    ok(Result == Expected, "%s U+%04X result %d expected %d\n",
       Name, (unsigned int)Input, Result, Expected);
    ok(Error == 7, "%s U+%04X errno %d expected 7\n",
       Name, (unsigned int)Input, Error);
}

START_TEST(wctype_mask_symbol_l)
{
    ISWCTYPE_L IswctypeL = _iswctype_l;
    ISW_L IswcsymL = _iswcsym_l;
    ISW_L IswcsymfL = _iswcsymf_l;
    ISW Iswcsym = __iswcsym;
    ISW Iswcsymf = __iswcsymf;
    _locale_t Latin1 = _create_locale(LC_CTYPE, ".1252");

    ok(Latin1 != NULL, "Latin-1 locale creation failed\n");

    CheckMask(IswctypeL, L'A', _UPPER, 1, "iswctype", NULL);
    CheckMask(IswctypeL, L'A', _ALPHA, 0x101, "iswctype", NULL);
    CheckMask(IswctypeL, L'A', (wctype_t)(_ALPHA | _DIGIT), 0x101, "iswctype", NULL);
    CheckMask(IswctypeL, L'a', _LOWER, 2, "iswctype", NULL);
    CheckMask(IswctypeL, L'0', _DIGIT, 4, "iswctype", NULL);
    CheckMask(IswctypeL, L'0', _HEX, 0x80, "iswctype", NULL);
    CheckMask(IswctypeL, L'\t', _SPACE, 8, "iswctype", NULL);
    CheckMask(IswctypeL, L'\t', _CONTROL, 0x20, "iswctype", NULL);
    CheckMask(IswctypeL, L' ', _BLANK, 0x40, "iswctype", NULL);
    CheckMask(IswctypeL, L'_', _PUNCT, 0x10, "iswctype", NULL);
    CheckMask(IswctypeL, 0x0391, _ALPHA, 0x101, "iswctype", NULL);
    CheckMask(IswctypeL, 0x03b1, _LOWER, 2, "iswctype", NULL);
    CheckMask(IswctypeL, WEOF, (wctype_t)(_ALPHA | _DIGIT | _SPACE | _PUNCT | _CONTROL | _BLANK | _HEX), 0, "iswctype", NULL);
    CheckMask(IswctypeL, L'A', 0, 0, "iswctype", NULL);
    if (Latin1)
        CheckMask(IswctypeL, 0x0391, _ALPHA, 0x101, "iswctype-latin1", Latin1);

    CheckSymbol(IswcsymfL, L'A', 1, "iswcsymf", NULL);
    CheckSymbol(IswcsymfL, L'a', 1, "iswcsymf", NULL);
    CheckSymbol(IswcsymfL, L'0', 0, "iswcsymf", NULL);
    CheckSymbol(IswcsymfL, L'_', 1, "iswcsymf", NULL);
    CheckSymbol(IswcsymfL, 0x00c4, 1, "iswcsymf", NULL);
    if (Latin1)
        CheckSymbol(IswcsymfL, 0x0391, 1, "iswcsymf-latin1", Latin1);
    CheckSymbol(IswcsymfL, WEOF, 0, "iswcsymf", NULL);

    CheckSymbol(IswcsymL, L'A', 1, "iswcsym", NULL);
    CheckSymbol(IswcsymL, L'0', 1, "iswcsym", NULL);
    CheckSymbol(IswcsymL, L'_', 1, "iswcsym", NULL);
    CheckSymbol(IswcsymL, L'!', 0, "iswcsym", NULL);
    CheckSymbol(IswcsymL, 0x00e4, 1, "iswcsym", NULL);
    if (Latin1)
        CheckSymbol(IswcsymL, 0x03b1, 1, "iswcsym-latin1", Latin1);
    CheckSymbol(IswcsymL, WEOF, 0, "iswcsym", NULL);

    CheckDirectSymbol(Iswcsymf, L'A', 1, "direct-iswcsymf");
    CheckDirectSymbol(Iswcsymf, L'z', 1, "direct-iswcsymf");
    CheckDirectSymbol(Iswcsymf, L'_', 1, "direct-iswcsymf");
    CheckDirectSymbol(Iswcsymf, L'0', 0, "direct-iswcsymf");
    CheckDirectSymbol(Iswcsymf, L'!', 0, "direct-iswcsymf");
    CheckDirectSymbol(Iswcsymf, WEOF, 0, "direct-iswcsymf");

    CheckDirectSymbol(Iswcsym, L'A', 1, "direct-iswcsym");
    CheckDirectSymbol(Iswcsym, L'9', 1, "direct-iswcsym");
    CheckDirectSymbol(Iswcsym, L'_', 1, "direct-iswcsym");
    CheckDirectSymbol(Iswcsym, L'!', 0, "direct-iswcsym");
    CheckDirectSymbol(Iswcsym, L' ', 0, "direct-iswcsym");
    CheckDirectSymbol(Iswcsym, WEOF, 0, "direct-iswcsym");

    if (Latin1)
        _free_locale(Latin1);
}
