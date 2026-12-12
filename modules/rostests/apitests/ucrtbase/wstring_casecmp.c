/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _wcsicmp
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "wstring_casecmp_inputs.h"

typedef struct
{
    int Left;
    int Right;
    int Result;
    int Error;
} WCSCMP_ROW;

static const WCSCMP_ROW CRows[] =
{
    { 0, 0, 0, 7 }, { 1, 1, 0, 7 }, { 1, 2, 0, 7 }, { 2, 1, 0, 7 },
    { 1, 3, -1, 7 }, { 3, 1, 1, 7 }, { 1, 4, -100, 7 }, { 4, 1, 100, 7 },
    { 5, 6, -25, 7 }, { 7, 8, 25, 7 }, { 9, 10, -32, 7 }, { 10, 9, 32, 7 },
    { 10, 11, 131, 7 }, { 12, 13, -32, 7 }, { 14, 15, -32, 7 }, { 14, 16, -31, 7 },
    { 17, 18, 0, 7 }, { 17, 19, -200, 7 }, { 20, 18, 199, 7 }, { 20, 19, -1, 7 }
};

static const WCSCMP_ROW Locale1254Rows[] =
{
    { 0, 0, 0, 7 }, { 1, 1, 0, 7 }, { 1, 2, 0, 7 }, { 2, 1, 0, 7 },
    { 1, 3, -1, 7 }, { 3, 1, 1, 7 }, { 1, 4, -100, 7 }, { 4, 1, 100, 7 },
    { 5, 6, -25, 7 }, { 7, 8, 25, 7 }, { 9, 10, 0, 7 }, { 10, 9, 0, 7 },
    { 10, 11, 131, 7 }, { 12, 13, 0, 7 }, { 14, 15, 0, 7 }, { 14, 16, 1, 7 },
    { 17, 18, 0, 7 }, { 17, 19, -200, 7 }, { 20, 18, 199, 7 }, { 20, 19, -1, 7 }
};

static void CheckRows(const char *Mode, const WCSCMP_ROW *Rows, size_t Count)
{
    size_t Index;

    for (Index = 0; Index < Count; ++Index)
    {
        int Result;
        int Error;

        errno = 7;
        Result = _wcsicmp(WccInputs[Rows[Index].Left], WccInputs[Rows[Index].Right]);
        Error = errno;
        ok(Result == Rows[Index].Result && Error == Rows[Index].Error,
           "%s row %Iu: expected %d/%d, got %d/%d\n",
           Mode, Index, Rows[Index].Result, Rows[Index].Error, Result, Error);
    }
}


static char *SaveProcessLocale(void)
{
    const char *Current = setlocale(LC_ALL, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static int RestoreProcessLocale(const char *Saved)
{
    return setlocale(LC_ALL, Saved) != NULL;
}

START_TEST(wstring_casecmp)
{
    char *SavedLocale = SaveProcessLocale();
    int CLocaleSet;
    int Locale1254Set;

    ok(SavedLocale != NULL, "Could not save the original locale\n");
    if (SavedLocale)
    {
        CLocaleSet = setlocale(LC_ALL, "C") != NULL;
        ok(CLocaleSet, "Could not select the C locale\n");
        if (CLocaleSet)
            CheckRows("C", CRows, ARRAYSIZE(CRows));

        Locale1254Set = setlocale(LC_ALL, ".1254") != NULL;
        ok(Locale1254Set, "Could not select the CP1254 locale\n");
        if (Locale1254Set)
            CheckRows("locale1254", Locale1254Rows, ARRAYSIZE(Locale1254Rows));

        ok(RestoreProcessLocale(SavedLocale), "Could not restore the original locale\n");
        free(SavedLocale);
    }
}
