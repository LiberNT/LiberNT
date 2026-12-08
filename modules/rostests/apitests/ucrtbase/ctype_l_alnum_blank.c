/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-aware alphanumeric, blank, and control classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>

#undef _isalnum_l
#undef _isblank_l
#undef _iscntrl_l

typedef int (__cdecl *CLASSIFY_L)(int, _locale_t);

static void RunCase(CLASSIFY_L Function, int C, _locale_t Locale, int Expected, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Result = Function(C, Locale);
    Error = errno;
    ok(Result == Expected, "%s(%d) result %d expected %d\n", Name, C, Result, Expected);
    ok(Error == 7, "%s(%d) errno %d expected 7\n", Name, C, Error);
}

static void RunC(_locale_t Locale)
{
    RunCase(_isalnum_l, 'A', Locale, 1, "c-alnum-A");
    RunCase(_isalnum_l, 'a', Locale, 2, "c-alnum-a");
    RunCase(_isalnum_l, '0', Locale, 4, "c-alnum-0");
    RunCase(_isalnum_l, '_', Locale, 0, "c-alnum-underscore");
    RunCase(_isalnum_l, 0xc4, Locale, 0, "c-alnum-umlaut");
    RunCase(_isalnum_l, EOF, Locale, 0, "c-alnum-eof");
    RunCase(_isalnum_l, 256, Locale, 0, "c-alnum-256");
    RunCase(_isblank_l, ' ', Locale, 64, "c-blank-space");
    RunCase(_isblank_l, '\t', Locale, 0, "c-blank-tab");
    RunCase(_isblank_l, '\n', Locale, 0, "c-blank-newline");
    RunCase(_isblank_l, EOF, Locale, 0, "c-blank-eof");
    RunCase(_iscntrl_l, '\t', Locale, 32, "c-cntrl-tab");
    RunCase(_iscntrl_l, 0x7f, Locale, 32, "c-cntrl-delete");
    RunCase(_iscntrl_l, ' ', Locale, 0, "c-cntrl-space");
    RunCase(_iscntrl_l, EOF, Locale, 0, "c-cntrl-eof");
}

START_TEST(ctype_l_alnum_blank)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Cp1252 = _create_locale(LC_CTYPE, ".1252");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Cp1252 != NULL, "CP1252 locale creation failed\n");
    if (CLocale != NULL)
        RunC(CLocale);
    if (Cp1252 != NULL)
    {
        RunCase(_isalnum_l, 0xc4, Cp1252, 257, "cp1252-alnum-A-umlaut");
        RunCase(_isalnum_l, 0xe4, Cp1252, 258, "cp1252-alnum-a-umlaut");
        RunCase(_isalnum_l, 0xdf, Cp1252, 258, "cp1252-alnum-sharp-s");
        RunCase(_isblank_l, ' ', Cp1252, 64, "cp1252-blank-space");
        RunCase(_iscntrl_l, 0x7f, Cp1252, 32, "cp1252-cntrl-delete");
    }
    RunCase(_isalnum_l, 'A', NULL, 1, "null-alnum-A");
    RunCase(_isblank_l, ' ', NULL, 64, "null-blank-space");
    RunCase(_iscntrl_l, '\t', NULL, 32, "null-cntrl-tab");

    if (CLocale != NULL)
        _free_locale(CLocale);
    if (Cp1252 != NULL)
        _free_locale(Cp1252);
}
