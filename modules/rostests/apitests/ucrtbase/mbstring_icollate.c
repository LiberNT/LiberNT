/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte case-insensitive collation:     Test locale-aware multibyte case-insensitive collation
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
    {"_mbsicoll_l", 50, 1, 0, 7},
    {"_mbsicoll_l", 51, 1, -1, 7},
    {"_mbsicoll_l", 52, 1, 1, 7},
    {"_mbsicoll_l", 53, 1, 0, 7},
    {"_mbsicoll_l", 54, 1, 0, 7},
    {"_mbsicoll_l", 55, 1, -1, 7},
    {"_mbsicoll_l", 56, 1, -1, 7},
    {"_mbsicoll_l", 57, 1, -1, 7},
    {"_mbsicoll_l", 58, 0, -33, 7},
    {"_mbsicoll_l", 59, 0, 0, 7}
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

static void Icoll(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right)
{
    int Result;
    int Error;

    errno = 7;
    Result = _mbsicoll_l(Left, Right, Locale);
    Error = errno;
    CheckRow("_mbsicoll_l", Case, Which, Result, Error);
}

START_TEST(mbstring_icollate)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Abc[] = "abc";
    static const unsigned char Abd[] = "abd";
    static const unsigned char aBc[] = "aBc";
    static const unsigned char A[] = "a";
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char PairB[] = {0x82, 0xa1, 0};
    static const unsigned char FullA[] = {0x82, 0x60, 0};
    static const unsigned char Fulla[] = {0x82, 0x81, 0};
    _locale_t CLocale = _create_locale(LC_ALL, "C");
    _locale_t Japanese = _create_locale(LC_ALL, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;


    Icoll(50, 1, Japanese, Abc, aBc);
    Icoll(51, 1, Japanese, Abc, Abd);
    Icoll(52, 1, Japanese, Abd, Abc);
    Icoll(53, 1, Japanese, FullA, Fulla);
    Icoll(54, 1, Japanese, FullA, FullA);
    Icoll(55, 1, Japanese, PairA, PairB);
    Icoll(56, 1, Japanese, Empty, Abc);
    Icoll(57, 1, Japanese, A, FullA);
    Icoll(58, 0, CLocale, FullA, Fulla);
    Icoll(59, 0, CLocale, Abc, aBc);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
