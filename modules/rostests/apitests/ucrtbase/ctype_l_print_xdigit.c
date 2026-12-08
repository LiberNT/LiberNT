/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-aware printable and hexadecimal classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>

#undef _isgraph_l
#undef _isprint_l
#undef _isxdigit_l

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
    RunCase(_isxdigit_l, '0', Locale, 128, "c-xdigit-0");
    RunCase(_isxdigit_l, 'F', Locale, 128, "c-xdigit-F");
    RunCase(_isxdigit_l, 'f', Locale, 128, "c-xdigit-f");
    RunCase(_isxdigit_l, 'G', Locale, 0, "c-xdigit-G");
    RunCase(_isxdigit_l, EOF, Locale, 0, "c-xdigit-eof");
    RunCase(_isprint_l, ' ', Locale, 64, "c-print-space");
    RunCase(_isprint_l, '!', Locale, 16, "c-print-bang");
    RunCase(_isprint_l, 'A', Locale, 1, "c-print-A");
    RunCase(_isprint_l, '0', Locale, 4, "c-print-0");
    RunCase(_isprint_l, '\t', Locale, 0, "c-print-tab");
    RunCase(_isgraph_l, ' ', Locale, 0, "c-graph-space");
    RunCase(_isgraph_l, '!', Locale, 16, "c-graph-bang");
    RunCase(_isgraph_l, 'A', Locale, 1, "c-graph-A");
    RunCase(_isgraph_l, '0', Locale, 4, "c-graph-0");
    RunCase(_isgraph_l, 0x7f, Locale, 0, "c-graph-delete");
}

START_TEST(ctype_l_print_xdigit)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Cp1252 = _create_locale(LC_CTYPE, ".1252");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Cp1252 != NULL, "CP1252 locale creation failed\n");
    if (CLocale != NULL)
        RunC(CLocale);
    if (Cp1252 != NULL)
    {
        RunCase(_isprint_l, 0xc4, Cp1252, 257, "cp1252-print-A-umlaut");
        RunCase(_isprint_l, 0xe4, Cp1252, 258, "cp1252-print-a-umlaut");
        RunCase(_isgraph_l, 0xc4, Cp1252, 257, "cp1252-graph-A-umlaut");
        RunCase(_isgraph_l, 0xdf, Cp1252, 258, "cp1252-graph-sharp-s");
    }
    RunCase(_isxdigit_l, 'A', NULL, 128, "null-xdigit-A");
    RunCase(_isprint_l, ' ', NULL, 64, "null-print-space");
    RunCase(_isgraph_l, '!', NULL, 16, "null-graph-bang");

    if (CLocale != NULL)
        _free_locale(CLocale);
    if (Cp1252 != NULL)
        _free_locale(Cp1252);
}
