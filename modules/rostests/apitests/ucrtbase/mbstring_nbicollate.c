/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte byte-count case collation:     Test locale-aware multibyte byte-count case collation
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
    {"_mbsnbicoll_l", 70, 1, 0, 7},
    {"_mbsnbicoll_l", 71, 1, 0, 7},
    {"_mbsnbicoll_l", 72, 1, 0, 7},
    {"_mbsnbicoll_l", 73, 1, -1, 7},
    {"_mbsnbicoll_l", 74, 1, 2147483647, 7},
    {"_mbsnbicoll_l", 75, 1, 0, 7},
    {"_mbsnbicoll_l", 76, 1, -1, 7},
    {"_mbsnbicoll_l", 77, 1, 1, 7},
    {"_mbsnbicoll_l", 78, 0, -33, 7},
    {"_mbsnbicoll_l", 79, 0, 0, 7}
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

static void Nbicoll(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right, size_t Count)
{
    int Result;
    int Error;

    errno = 7;
    Result = _mbsnbicoll_l(Left, Right, Count, Locale);
    Error = errno;
    CheckRow("_mbsnbicoll_l", Case, Which, Result, Error);
}

START_TEST(mbstring_nbicollate)
{
    static const unsigned char Abc[] = "abc";
    static const unsigned char Abd[] = "abd";
    static const unsigned char aBc[] = "aBc";
    static const unsigned char FullA[] = {0x82, 0x60, 0};
    static const unsigned char Fulla[] = {0x82, 0x81, 0};
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char ValidEndA[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa0, 0};
    _locale_t CLocale = _create_locale(LC_ALL, "C");
    _locale_t Japanese = _create_locale(LC_ALL, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;


    Nbicoll(70, 1, Japanese, Abc, aBc, 0);
    Nbicoll(71, 1, Japanese, Abc, aBc, 2);
    Nbicoll(72, 1, Japanese, Abc, Abd, 2);
    Nbicoll(73, 1, Japanese, Abc, Abd, 3);
    Nbicoll(74, 1, Japanese, FullA, Fulla, 1);
    Nbicoll(75, 1, Japanese, FullA, Fulla, 2);
    Nbicoll(76, 1, Japanese, FullA, PairA, 2);
    Nbicoll(77, 1, Japanese, Valid, ValidEndA, 6);
    Nbicoll(78, 0, CLocale, FullA, Fulla, 2);
    Nbicoll(79, 0, CLocale, Abc, aBc, 3);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
