/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _wcsicmp_l
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <wchar.h>
#include "wstring_casecmp_inputs.h"

typedef struct
{
    int Left;
    int Right;
    int Result;
    int Error;
} WCSCMP_ROW;

static const WCSCMP_ROW LocaleRows[] =
{
    { 0, 0, 0, 7 }, { 1, 1, 0, 7 }, { 1, 2, 0, 7 }, { 2, 1, 0, 7 },
    { 1, 3, -1, 7 }, { 3, 1, 1, 7 }, { 1, 4, -100, 7 }, { 4, 1, 100, 7 },
    { 5, 6, -25, 7 }, { 7, 8, 25, 7 }, { 9, 10, 0, 7 }, { 10, 9, 0, 7 },
    { 10, 11, 131, 7 }, { 12, 13, 0, 7 }, { 14, 15, 0, 7 }, { 14, 16, 1, 7 },
    { 17, 18, 0, 7 }, { 17, 19, -200, 7 }, { 20, 18, 199, 7 }, { 20, 19, -1, 7 }
};

static void CheckRows(const char *Mode, const WCSCMP_ROW *Rows, size_t Count, _locale_t Locale)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        int Result;
        int Error;

        errno = 7;
        Result = _wcsicmp_l(WccInputs[Rows[Index].Left], WccInputs[Rows[Index].Right], Locale);
        Error = errno;
        ok(Result == Rows[Index].Result && Error == Rows[Index].Error,
           "%s row %Iu: expected %d/%d, got %d/%d\n",
           Mode, Index, Rows[Index].Result, Rows[Index].Error, Result, Error);
    }
}

START_TEST(wstring_casecmp_locale)
{
    _locale_t Latin;
    _locale_t Turkish;

    Latin = _create_locale(LC_CTYPE, ".1252");
    Turkish = _create_locale(LC_CTYPE, ".1254");
    ok(Latin != NULL, "Could not create the CP1252 locale\n");
    ok(Turkish != NULL, "Could not create the CP1254 locale\n");

    if (Latin)
        CheckRows("explicit1252", LocaleRows, ARRAYSIZE(LocaleRows), Latin);
    if (Turkish)
        CheckRows("explicit1254", LocaleRows, ARRAYSIZE(LocaleRows), Turkish);

    if (Latin)
        _free_locale(Latin);
    if (Turkish)
        _free_locale(Turkish);
}
