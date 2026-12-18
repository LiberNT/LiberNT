/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte character-count collation:     Test locale-aware multibyte character-count collation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <string.h>

typedef struct
{
    const char *Function;
    unsigned int Case;
    unsigned int Locale;
    int Result;
    int Error;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"_mbsncoll_l", 30, 1, 0, 7},
    {"_mbsncoll_l", 31, 1, 0, 7},
    {"_mbsncoll_l", 32, 1, 0, 7},
    {"_mbsncoll_l", 33, 1, 0, 7},
    {"_mbsncoll_l", 34, 1, 1, 7},
    {"_mbsncoll_l", 35, 1, 1, 7},
    {"_mbsncoll_l", 36, 1, 0, 7},
    {"_mbsncoll_l", 37, 1, 0, 7},
    {"_mbsncoll_l", 38, 1, 2147483647, 22},
    {"_mbsncoll_l", 39, 0, 0, 7}
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Case, unsigned int Locale, int Result, int Error)
{
    const EXPECTED_ROW *Expected;

    ok(CheckedRows < ARRAYSIZE(ExpectedRows), "Unexpected extra row %u\n", CheckedRows);
    if (CheckedRows >= ARRAYSIZE(ExpectedRows))
        return;

    Expected = &ExpectedRows[CheckedRows++];
    ok(!strcmp(Function, Expected->Function), "Row %u: expected function %s, got %s\n",
       CheckedRows - 1, Expected->Function, Function);
    ok(Case == Expected->Case, "Row %u: expected case %u, got %u\n",
       CheckedRows - 1, Expected->Case, Case);
    ok(Locale == Expected->Locale, "Row %u: expected locale %u, got %u\n",
       CheckedRows - 1, Expected->Locale, Locale);
    ok(Result == Expected->Result, "Row %u: expected result %d, got %d\n",
       CheckedRows - 1, Expected->Result, Result);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
}

static void Ncoll(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right, size_t Count)
{
    int Result;
    int Error;

    errno = 7;
    Result = _mbsncoll_l(Left, Right, Count, Locale);
    Error = errno;
    CheckRow("_mbsncoll_l", Case, Which, Result, Error);
}

START_TEST(mbstring_ncollate)
{
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char ValidEndA[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa0, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char A[] = "a";
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    _locale_t CLocale = _create_locale(LC_ALL, "C");
    _locale_t Japanese = _create_locale(LC_ALL, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;


    Ncoll(30, 1, Japanese, Valid, ValidEndA, 0);
    Ncoll(31, 1, Japanese, Valid, ValidEndA, 1);
    Ncoll(32, 1, Japanese, Valid, ValidEndA, 2);
    Ncoll(33, 1, Japanese, Valid, ValidEndA, 3);
    Ncoll(34, 1, Japanese, Valid, ValidEndA, 4);
    Ncoll(35, 1, Japanese, Valid, ValidEndA, 99);
    Ncoll(36, 1, Japanese, Dangling, A, 1);
    Ncoll(37, 1, Japanese, Dangling, A, 2);
    Ncoll(38, 1, Japanese, Invalid, Valid, 3);
    Ncoll(39, 0, CLocale, Valid, ValidEndA, 4);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
