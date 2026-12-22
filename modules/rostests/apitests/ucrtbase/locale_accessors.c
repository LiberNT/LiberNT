/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale accessor functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <locale.h>
#include <wchar.h>
#include "locale_testlib.h"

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
    char *SavedLocale = SaveProcessLocale();
    int GermanSet = 0;
    int CReset = 0;
    int NumericSet = 0;
    int FinalCReset = 0;

    ok(SavedLocale != NULL, "failed to save the incoming locale\n");
    CheckAccessors("initial", 0, 0);

    if (SavedLocale)
    {
        GermanSet = setlocale(LC_ALL, "de-DE") != NULL;
        ok(GermanSet, "failed to select the German locale\n");
        if (GermanSet)
            CheckAccessors("German", 1, 0);

        CReset = setlocale(LC_ALL, "C") != NULL;
        ok(CReset, "failed to reset the C locale\n");
        if (CReset)
        {
            NumericSet = setlocale(LC_NUMERIC, "de-DE") != NULL;
            ok(NumericSet, "failed to select the German numeric locale\n");
            if (NumericSet)
                CheckAccessors("German numeric", 1, 1);
        }

        FinalCReset = setlocale(LC_ALL, "C") != NULL;
        ok(FinalCReset, "failed to restore the C locale\n");
        if (FinalCReset)
            CheckAccessors("restored", 0, 0);

        ok(RestoreProcessLocale(SavedLocale), "incoming locale restoration failed\n");
        free(SavedLocale);
    }
}
