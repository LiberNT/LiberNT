/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte byte-count collation:     Test locale-aware multibyte byte-count collation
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
    {"_mbsnbcoll_l", 40, 1, 0, 7},
    {"_mbsnbcoll_l", 41, 1, 0, 7},
    {"_mbsnbcoll_l", 42, 1, 2147483647, 22},
    {"_mbsnbcoll_l", 43, 1, 0, 7},
    {"_mbsnbcoll_l", 44, 1, 0, 7},
    {"_mbsnbcoll_l", 45, 1, 2147483647, 22},
    {"_mbsnbcoll_l", 46, 1, 1, 7},
    {"_mbsnbcoll_l", 47, 1, 1, 7},
    {"_mbsnbcoll_l", 48, 1, 2147483647, 22},
    {"_mbsnbcoll_l", 49, 0, 1, 7}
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

static void Nbcoll(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right, size_t Count)
{
    int Result;
    int Error;

    errno = 7;
    Result = _mbsnbcoll_l(Left, Right, Count, Locale);
    Error = errno;
    CheckRow("_mbsnbcoll_l", Case, Which, Result, Error);
}

START_TEST(mbstring_nbcollate)
{
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char ValidEndA[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa0, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char A[] = "a";
    _locale_t CLocale = _create_locale(LC_ALL, "C");
    _locale_t Japanese = _create_locale(LC_ALL, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;


    Nbcoll(40, 1, Japanese, Valid, ValidEndA, 0);
    Nbcoll(41, 1, Japanese, Valid, ValidEndA, 1);
    Nbcoll(42, 1, Japanese, Valid, ValidEndA, 2);
    Nbcoll(43, 1, Japanese, Valid, ValidEndA, 3);
    Nbcoll(44, 1, Japanese, Valid, ValidEndA, 4);
    Nbcoll(45, 1, Japanese, Valid, ValidEndA, 5);
    Nbcoll(46, 1, Japanese, Valid, ValidEndA, 6);
    Nbcoll(47, 1, Japanese, Valid, ValidEndA, 99);
    Nbcoll(48, 1, Japanese, Dangling, A, 2);
    Nbcoll(49, 0, CLocale, Valid, ValidEndA, 6);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
