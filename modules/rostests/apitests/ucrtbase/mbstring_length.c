/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte string length behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

typedef struct
{
    unsigned int Case;
    unsigned int Locale;
    int Result;
    int Error;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {0, 0, 0, 7},
    {0, 1, 0, 7},
    {1, 0, 4, 7},
    {1, 1, 4, 7},
    {2, 0, 6, 7},
    {2, 1, 4, 7},
    {3, 0, 7, 7},
    {3, 1, 5, 7},
    {4, 0, 2, 7},
    {4, 1, 1, 7},
    {5, 0, 4, 7},
    {5, 1, 3, 7},
};

static unsigned int CheckedRows;

static void CheckRow(unsigned int Case, unsigned int Locale, int Result, int Error)
{
    const EXPECTED_ROW *Expected;

    ok(CheckedRows < ARRAYSIZE(ExpectedRows), "Unexpected extra row %u\n", CheckedRows);
    if (CheckedRows >= ARRAYSIZE(ExpectedRows))
        return;

    Expected = &ExpectedRows[CheckedRows++];
    ok(Case == Expected->Case, "Row %u: expected case %u, got %u\n",
       CheckedRows - 1, Expected->Case, Case);
    ok(Locale == Expected->Locale, "Row %u: expected locale %u, got %u\n",
       CheckedRows - 1, Expected->Locale, Locale);
    ok(Result == Expected->Result, "Row %u: expected result %d, got %d\n",
       CheckedRows - 1, Expected->Result, Result);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
}

START_TEST(mbstring_length)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Ascii[] = "abcz";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Repeat[] = {'x', 0x82, 0xa0, 'y', 0x82, 0xa0, 'z', 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    static const unsigned char *Inputs[] = {Empty, Ascii, Valid, Repeat, Dangling, Invalid};
    _locale_t Locales[2];
    unsigned int Case;
    unsigned int Locale;

    Locales[0] = _create_locale(LC_CTYPE, "C");
    Locales[1] = _create_locale(LC_CTYPE, ".932");
    ok(Locales[0] != NULL, "C locale creation failed\n");
    ok(Locales[1] != NULL, "CP932 locale creation failed\n");
    if (!Locales[0] || !Locales[1])
        return;

    for (Case = 0; Case < ARRAYSIZE(Inputs); ++Case)
    {
        for (Locale = 0; Locale < ARRAYSIZE(Locales); ++Locale)
        {
            int Result;
            errno = 7;
            Result = (int)_mbslen_l(Inputs[Case], Locales[Locale]);
            CheckRow(Case, Locale, Result, errno);
        }
    }

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(Locales[0]);
    _free_locale(Locales[1]);
}
