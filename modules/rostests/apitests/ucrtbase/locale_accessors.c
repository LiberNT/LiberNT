/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale accessor functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <locale.h>
#include <wchar.h>

static void CheckWideName(int Category, const wchar_t *Actual, const wchar_t *Expected)
{
    if (!Expected)
    {
        ok(Actual == NULL, "category %d locale name was not NULL\n", Category);
        return;
    }
    ok(Actual != NULL, "category %d locale name was NULL\n", Category);
    if (Actual)
        ok(wcscmp(Actual, Expected) == 0, "category %d locale name differed\n", Category);
}

static void CheckAccessors(const char *Label, int German, int NumericOnly)
{
    wchar_t **Names = ___lc_locale_name_func();
    int i;

    ok(___lc_codepage_func() == (German && !NumericOnly ? 1252 : 0),
       "%s codepage was %u\n", Label, ___lc_codepage_func());
    ok(___lc_collate_cp_func() == (German && !NumericOnly ? 1252 : 0),
       "%s collation codepage was %u\n", Label, ___lc_collate_cp_func());
    ok(Names != NULL, "%s locale name array was NULL\n", Label);
    if (!Names)
        return;

    for (i = LC_MIN + 1; i <= LC_MAX; ++i)
    {
        const wchar_t *Expected = NULL;
        if (German && (!NumericOnly || i == LC_NUMERIC))
            Expected = L"de-DE";
        CheckWideName(i, Names[i], Expected);
    }
}

START_TEST(locale_accessors)
{
    CheckAccessors("initial", 0, 0);

    ok(setlocale(LC_ALL, "de-DE") != NULL, "failed to select the German locale\n");
    CheckAccessors("German", 1, 0);

    ok(setlocale(LC_ALL, "C") != NULL, "failed to reset the C locale\n");
    ok(setlocale(LC_NUMERIC, "de-DE") != NULL, "failed to select the German numeric locale\n");
    CheckAccessors("German numeric", 1, 1);

    ok(setlocale(LC_ALL, "C") != NULL, "failed to restore the C locale\n");
    CheckAccessors("restored", 0, 0);
}
