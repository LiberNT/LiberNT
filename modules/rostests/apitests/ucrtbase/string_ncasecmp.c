/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test counted case-insensitive string comparison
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
    size_t Count;
    int Result;
    int Error;
} STRNCMP_ROW;

static const STRNCMP_ROW CRows[] =
{
    { 0, 0, 0, 7 },
    { 0, 1, 0, 7 },
    { 0, 2, 0, 7 },
    { 0, 3, 0, 7 },
    { 0, 8, 0, 7 },
    { 1, 0, 0, 7 },
    { 1, 1, 0, 7 },
    { 1, 2, 0, 7 },
    { 1, 3, -1, 7 },
    { 1, 8, -1, 7 },
    { 2, 0, 0, 7 },
    { 2, 1, 0, 7 },
    { 2, 2, 0, 7 },
    { 2, 3, 1, 7 },
    { 2, 8, 1, 7 },
    { 3, 0, 0, 7 },
    { 3, 1, 0, 7 },
    { 3, 2, 0, 7 },
    { 3, 3, 99, 7 },
    { 3, 8, 99, 7 },
    { 4, 0, 0, 7 },
    { 4, 1, 0, 7 },
    { 4, 2, 0, 7 },
    { 4, 3, -99, 7 },
    { 4, 8, -99, 7 },
    { 5, 0, 0, 7 },
    { 5, 1, 0, 7 },
    { 5, 2, 0, 7 },
    { 5, 3, 0, 7 },
    { 5, 8, -5, 7 },
    { 6, 0, 0, 7 },
    { 6, 1, 0, 7 },
    { 6, 2, 0, 7 },
    { 6, 3, 0, 7 },
    { 6, 8, 0, 7 },
    { 7, 0, 0, 7 },
    { 7, 1, -6, 7 },
    { 7, 2, -6, 7 },
    { 7, 3, -6, 7 },
    { 7, 8, -6, 7 },
    { 8, 0, 0, 7 },
    { 8, 1, -32, 7 },
    { 8, 2, -32, 7 },
    { 8, 3, -32, 7 },
    { 8, 8, -32, 7 },
    { 9, 0, 0, 7 },
    { 9, 1, -1, 7 },
    { 9, 2, -1, 7 },
    { 9, 3, -1, 7 },
    { 9, 8, -1, 7 },
    { 10, 0, 0, 7 },
    { 10, 1, 0, 7 },
    { 10, 2, -32, 7 },
    { 10, 3, -32, 7 },
    { 10, 8, -32, 7 },
    { 11, 0, 0, 7 },
    { 11, 1, 33, 7 },
    { 11, 2, 33, 7 },
    { 11, 3, 33, 7 },
    { 11, 8, 33, 7 },
    { 12, 0, 0, 7 },
    { 12, 1, -1, 7 },
    { 12, 2, -1, 7 },
    { 12, 3, -1, 7 },
    { 12, 8, -1, 7 },
    { 13, 0, 0, 7 },
    { 13, 1, 0, 7 },
    { 13, 2, 0, 7 },
    { 13, 3, 0, 7 },
    { 13, 8, 0, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, 0, 7 },
    { 14, 2, 0, 7 },
    { 14, 3, 0, 7 },
    { 14, 8, 0, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 0, 7 },
    { 15, 2, 0, 7 },
    { 15, 3, 0, 7 },
    { 15, 8, 0, 7 },
    { 16, 0, 0, 7 },
    { 16, 1, -97, 7 },
    { 16, 2, -97, 7 },
    { 16, 3, -97, 7 },
    { 16, 8, -97, 7 },
    { 17, 0, 0, 7 },
    { 17, 1, 97, 7 },
    { 17, 2, 97, 7 },
    { 17, 3, 97, 7 },
    { 17, 8, 97, 7 },
};

static const STRNCMP_ROW Explicit932Rows[] =
{
    { 0, 0, 0, 7 },
    { 0, 1, 0, 7 },
    { 0, 2, 0, 7 },
    { 0, 3, 0, 7 },
    { 0, 8, 0, 7 },
    { 1, 0, 0, 7 },
    { 1, 1, 0, 7 },
    { 1, 2, 0, 7 },
    { 1, 3, -1, 7 },
    { 1, 8, -1, 7 },
    { 2, 0, 0, 7 },
    { 2, 1, 0, 7 },
    { 2, 2, 0, 7 },
    { 2, 3, 1, 7 },
    { 2, 8, 1, 7 },
    { 3, 0, 0, 7 },
    { 3, 1, 0, 7 },
    { 3, 2, 0, 7 },
    { 3, 3, 99, 7 },
    { 3, 8, 99, 7 },
    { 4, 0, 0, 7 },
    { 4, 1, 0, 7 },
    { 4, 2, 0, 7 },
    { 4, 3, -99, 7 },
    { 4, 8, -99, 7 },
    { 5, 0, 0, 7 },
    { 5, 1, 0, 7 },
    { 5, 2, 0, 7 },
    { 5, 3, 0, 7 },
    { 5, 8, -5, 7 },
    { 6, 0, 0, 7 },
    { 6, 1, 0, 7 },
    { 6, 2, 0, 7 },
    { 6, 3, 0, 7 },
    { 6, 8, 0, 7 },
    { 7, 0, 0, 7 },
    { 7, 1, -6, 7 },
    { 7, 2, -6, 7 },
    { 7, 3, -6, 7 },
    { 7, 8, -6, 7 },
    { 8, 0, 0, 7 },
    { 8, 1, -32, 7 },
    { 8, 2, -32, 7 },
    { 8, 3, -32, 7 },
    { 8, 8, -32, 7 },
    { 9, 0, 0, 7 },
    { 9, 1, -1, 7 },
    { 9, 2, -1, 7 },
    { 9, 3, -1, 7 },
    { 9, 8, -1, 7 },
    { 10, 0, 0, 7 },
    { 10, 1, 0, 7 },
    { 10, 2, -32, 7 },
    { 10, 3, -32, 7 },
    { 10, 8, -32, 7 },
    { 11, 0, 0, 7 },
    { 11, 1, 33, 7 },
    { 11, 2, 33, 7 },
    { 11, 3, 33, 7 },
    { 11, 8, 33, 7 },
    { 12, 0, 0, 7 },
    { 12, 1, -1, 7 },
    { 12, 2, -1, 7 },
    { 12, 3, -1, 7 },
    { 12, 8, -1, 7 },
    { 13, 0, 0, 7 },
    { 13, 1, 0, 7 },
    { 13, 2, 0, 7 },
    { 13, 3, 0, 7 },
    { 13, 8, 0, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, 0, 7 },
    { 14, 2, 0, 7 },
    { 14, 3, 0, 7 },
    { 14, 8, 0, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 0, 7 },
    { 15, 2, 0, 7 },
    { 15, 3, 0, 7 },
    { 15, 8, 0, 7 },
    { 16, 0, 0, 7 },
    { 16, 1, -97, 7 },
    { 16, 2, -97, 7 },
    { 16, 3, -97, 7 },
    { 16, 8, -97, 7 },
    { 17, 0, 0, 7 },
    { 17, 1, 97, 7 },
    { 17, 2, 97, 7 },
    { 17, 3, 97, 7 },
    { 17, 8, 97, 7 },
};

static const STRNCMP_ROW Locale932Rows[] =
{
    { 0, 0, 0, 7 },
    { 0, 1, 0, 7 },
    { 0, 2, 0, 7 },
    { 0, 3, 0, 7 },
    { 0, 8, 0, 7 },
    { 1, 0, 0, 7 },
    { 1, 1, 0, 7 },
    { 1, 2, 0, 7 },
    { 1, 3, -1, 7 },
    { 1, 8, -1, 7 },
    { 2, 0, 0, 7 },
    { 2, 1, 0, 7 },
    { 2, 2, 0, 7 },
    { 2, 3, 1, 7 },
    { 2, 8, 1, 7 },
    { 3, 0, 0, 7 },
    { 3, 1, 0, 7 },
    { 3, 2, 0, 7 },
    { 3, 3, 99, 7 },
    { 3, 8, 99, 7 },
    { 4, 0, 0, 7 },
    { 4, 1, 0, 7 },
    { 4, 2, 0, 7 },
    { 4, 3, -99, 7 },
    { 4, 8, -99, 7 },
    { 5, 0, 0, 7 },
    { 5, 1, 0, 7 },
    { 5, 2, 0, 7 },
    { 5, 3, 0, 7 },
    { 5, 8, -5, 7 },
    { 6, 0, 0, 7 },
    { 6, 1, 0, 7 },
    { 6, 2, 0, 7 },
    { 6, 3, 0, 7 },
    { 6, 8, 0, 7 },
    { 7, 0, 0, 7 },
    { 7, 1, -6, 7 },
    { 7, 2, -6, 7 },
    { 7, 3, -6, 7 },
    { 7, 8, -6, 7 },
    { 8, 0, 0, 7 },
    { 8, 1, -32, 7 },
    { 8, 2, -32, 7 },
    { 8, 3, -32, 7 },
    { 8, 8, -32, 7 },
    { 9, 0, 0, 7 },
    { 9, 1, -1, 7 },
    { 9, 2, -1, 7 },
    { 9, 3, -1, 7 },
    { 9, 8, -1, 7 },
    { 10, 0, 0, 7 },
    { 10, 1, 0, 7 },
    { 10, 2, -32, 7 },
    { 10, 3, -32, 7 },
    { 10, 8, -32, 7 },
    { 11, 0, 0, 7 },
    { 11, 1, 33, 7 },
    { 11, 2, 33, 7 },
    { 11, 3, 33, 7 },
    { 11, 8, 33, 7 },
    { 12, 0, 0, 7 },
    { 12, 1, -1, 7 },
    { 12, 2, -1, 7 },
    { 12, 3, -1, 7 },
    { 12, 8, -1, 7 },
    { 13, 0, 0, 7 },
    { 13, 1, 0, 7 },
    { 13, 2, 0, 7 },
    { 13, 3, 0, 7 },
    { 13, 8, 0, 7 },
    { 14, 0, 0, 7 },
    { 14, 1, 0, 7 },
    { 14, 2, 0, 7 },
    { 14, 3, 0, 7 },
    { 14, 8, 0, 7 },
    { 15, 0, 0, 7 },
    { 15, 1, 0, 7 },
    { 15, 2, 0, 7 },
    { 15, 3, 0, 7 },
    { 15, 8, 0, 7 },
    { 16, 0, 0, 7 },
    { 16, 1, -97, 7 },
    { 16, 2, -97, 7 },
    { 16, 3, -97, 7 },
    { 16, 8, -97, 7 },
    { 17, 0, 0, 7 },
    { 17, 1, 97, 7 },
    { 17, 2, 97, 7 },
    { 17, 3, 97, 7 },
    { 17, 8, 97, 7 },
};

static void CheckRows(const char *Mode, const STRNCMP_ROW *Rows, size_t Count, _locale_t Locale, int UseLocale)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        int Pair = Rows[Index].Pair;
        int Result;
        int Error;

        errno = 7;
        if (UseLocale)
            Result = _strnicmp_l((const char *)LeftInputs[Pair], (const char *)RightInputs[Pair], Rows[Index].Count, Locale);
        else
            Result = _strnicmp((const char *)LeftInputs[Pair], (const char *)RightInputs[Pair], Rows[Index].Count);
        Error = errno;
        ok(Result == Rows[Index].Result && Error == Rows[Index].Error,
           "%s row %Iu: expected %d/%d, got %d/%d\n",
           Mode, Index, Rows[Index].Result, Rows[Index].Error, Result, Error);
    }
}

static void RunPlainRows(const char *Mode, const STRNCMP_ROW *Rows, size_t Count)
{
    CheckRows(Mode, Rows, Count, NULL, 0);
}

static void RunLocaleRows(const char *Mode, const STRNCMP_ROW *Rows, size_t Count, _locale_t Locale)
{
    CheckRows(Mode, Rows, Count, Locale, 1);
}

START_TEST(string_ncasecmp)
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
