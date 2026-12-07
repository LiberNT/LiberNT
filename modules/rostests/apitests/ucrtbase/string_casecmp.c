/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test case-insensitive string comparison
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include "case_compare_inputs.h"

typedef struct
{
    int Pair;
    int Result;
    int Error;
} STRCMP_ROW;

static const STRCMP_ROW CRows[] =
{
    { 0, 0, 7 },
    { 1, -1, 7 },
    { 2, 1, 7 },
    { 3, 99, 7 },
    { 4, -99, 7 },
    { 5, -5, 7 },
    { 6, 0, 7 },
    { 7, -6, 7 },
    { 8, -32, 7 },
    { 9, -1, 7 },
    { 10, -32, 7 },
    { 11, 33, 7 },
    { 12, -1, 7 },
    { 13, 0, 7 },
    { 14, 0, 7 },
    { 15, 0, 7 },
    { 16, -97, 7 },
    { 17, 97, 7 },
};

static const STRCMP_ROW Explicit932Rows[] =
{
    { 0, 0, 7 },
    { 1, -1, 7 },
    { 2, 1, 7 },
    { 3, 99, 7 },
    { 4, -99, 7 },
    { 5, -5, 7 },
    { 6, 0, 7 },
    { 7, -6, 7 },
    { 8, -32, 7 },
    { 9, -1, 7 },
    { 10, -32, 7 },
    { 11, 33, 7 },
    { 12, -1, 7 },
    { 13, 0, 7 },
    { 14, 0, 7 },
    { 15, 0, 7 },
    { 16, -97, 7 },
    { 17, 97, 7 },
};

static const STRCMP_ROW Locale932Rows[] =
{
    { 0, 0, 7 },
    { 1, -1, 7 },
    { 2, 1, 7 },
    { 3, 99, 7 },
    { 4, -99, 7 },
    { 5, -5, 7 },
    { 6, 0, 7 },
    { 7, -6, 7 },
    { 8, -32, 7 },
    { 9, -1, 7 },
    { 10, -32, 7 },
    { 11, 33, 7 },
    { 12, -1, 7 },
    { 13, 0, 7 },
    { 14, 0, 7 },
    { 15, 0, 7 },
    { 16, -97, 7 },
    { 17, 97, 7 },
};

static void CheckRows(const char *Mode, const STRCMP_ROW *Rows, size_t Count, _locale_t Locale, int UseLocale)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        int Pair = Rows[Index].Pair;
        int Result;
        int Error;

        errno = 7;
        if (UseLocale)
            Result = _stricmp_l((const char *)LeftInputs[Pair], (const char *)RightInputs[Pair], Locale);
        else
            Result = _stricmp((const char *)LeftInputs[Pair], (const char *)RightInputs[Pair]);
        Error = errno;
        ok(Result == Rows[Index].Result && Error == Rows[Index].Error,
           "%s row %Iu: expected %d/%d, got %d/%d\n",
           Mode, Index, Rows[Index].Result, Rows[Index].Error, Result, Error);
    }
}

static void RunPlainRows(const char *Mode, const STRCMP_ROW *Rows, size_t Count)
{
    CheckRows(Mode, Rows, Count, NULL, 0);
}

static void RunLocaleRows(const char *Mode, const STRCMP_ROW *Rows, size_t Count, _locale_t Locale)
{
    CheckRows(Mode, Rows, Count, Locale, 1);
}

START_TEST(string_casecmp)
{
    const char *LocaleName;
    _locale_t Japanese;

    LocaleName = setlocale(LC_ALL, "C");
    ok(LocaleName != NULL && strcmp(LocaleName, "C") == 0,
       "Could not select the C locale: %s\n", LocaleName ? LocaleName : "null");
    RunPlainRows("C", CRows, ARRAYSIZE(CRows));

    Japanese = _create_locale(LC_CTYPE, ".932");
    ok(Japanese != NULL, "Could not create the CP932 locale\n");
    if (Japanese)
        RunLocaleRows("explicit932", Explicit932Rows, ARRAYSIZE(Explicit932Rows), Japanese);

    LocaleName = setlocale(LC_ALL, "Japanese_Japan.932");
    ok(LocaleName != NULL && strcmp(LocaleName, "Japanese_Japan.932") == 0,
       "Could not select the Japanese locale: %s\n", LocaleName ? LocaleName : "null");
    RunPlainRows("locale932", Locale932Rows, ARRAYSIZE(Locale932Rows));

    if (Japanese)
        _free_locale(Japanese);
    setlocale(LC_ALL, "C");
}

