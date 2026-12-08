/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow symbol character classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <locale.h>
#include <stdio.h>

#undef __iscsymf
#undef __iscsym

static void CheckSymbol(int C, int Symf, int Sym)
{
    ok(__iscsymf(C) == Symf, "__iscsymf(%d)\n", C);
    ok(__iscsym(C) == Sym, "__iscsym(%d)\n", C);
}

static void CheckLocaleSymbol(_locale_t Locale, int C, int Symf, int Sym)
{
    ok((_iscsymf_l(C, Locale) != 0) == Symf, "_iscsymf_l(%d)\n", C);
    ok((_iscsym_l(C, Locale) != 0) == Sym, "_iscsym_l(%d)\n", C);
}

START_TEST(ctype_symbol)
{
    static const struct
    {
        int C;
        int Symf;
        int Sym;
    } Cases[] =
    {
        { EOF, 0, 0 },
        { 0, 0, 0 },
        { ' ', 0, 0 },
        { '0', 0, 1 },
        { '9', 0, 1 },
        { 'A', 1, 1 },
        { 'Z', 1, 1 },
        { '_', 1, 1 },
        { 'a', 1, 1 },
        { 'z', 1, 1 },
        { '-', 0, 0 },
        { 0xc4, 0, 0 },
        { 0xe4, 0, 0 },
        { 256, 0, 0 },
    };
    _locale_t CLocale;
    _locale_t German;

    for (unsigned int i = 0; i < _countof(Cases); ++i)
        CheckSymbol(Cases[i].C, Cases[i].Symf, Cases[i].Sym);

    CLocale = _create_locale(LC_CTYPE, "C");
    German = _create_locale(LC_CTYPE, "de-DE");
    ok(CLocale != NULL, "failed to create C locale\n");
    ok(German != NULL, "failed to create German locale\n");

    if (CLocale != NULL)
    {
        CheckLocaleSymbol(CLocale, 'A', 1, 1);
        CheckLocaleSymbol(CLocale, '0', 0, 1);
        CheckLocaleSymbol(CLocale, '_', 1, 1);
        CheckLocaleSymbol(CLocale, 0xc4, 0, 0);
        CheckLocaleSymbol(CLocale, 0xe4, 0, 0);
    }
    if (German != NULL)
    {
        CheckLocaleSymbol(German, 'A', 1, 1);
        CheckLocaleSymbol(German, '0', 0, 1);
        CheckLocaleSymbol(German, '_', 1, 1);
        CheckLocaleSymbol(German, 0xc4, 1, 1);
        CheckLocaleSymbol(German, 0xe4, 1, 1);
        CheckLocaleSymbol(German, 0xdf, 1, 1);
        CheckLocaleSymbol(German, '-', 0, 0);
    }

    if (CLocale != NULL)
        _free_locale(CLocale);
    if (German != NULL)
        _free_locale(German);
}
