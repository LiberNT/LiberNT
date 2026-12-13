/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte collation:     Test locale-aware multibyte collation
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
    {"_mbscoll_l", 10, 1, 0, 7},
    {"_mbscoll_l", 11, 1, -1, 7},
    {"_mbscoll_l", 12, 1, 1, 7},
    {"_mbscoll_l", 13, 1, 0, 7},
    {"_mbscoll_l", 14, 1, -1, 7},
    {"_mbscoll_l", 15, 1, 1, 7},
    {"_mbscoll_l", 16, 1, -1, 7},
    {"_mbscoll_l", 17, 1, -1, 7},
    {"_mbscoll_l", 18, 1, 2147483647, 22},
    {"_mbscoll_l", 19, 1, 2147483647, 22},
    {"_mbscoll_l", 20, 0, -1, 7}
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

static void Coll(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right)
{
    int Result;
    int Error;

    errno = 7;
    Result = _mbscoll_l(Left, Right, Locale);
    Error = errno;
    CheckRow("_mbscoll_l", Case, Which, Result, Error);
}

START_TEST(mbstring_collate)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Abc[] = "abc";
    static const unsigned char Abd[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char PairB[] = {0x82, 0xa1, 0};
    static const unsigned char FullA[] = {0x82, 0x60, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    _locale_t CLocale = _create_locale(LC_ALL, "C");
    _locale_t Japanese = _create_locale(LC_ALL, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;


    Coll(10, 1, Japanese, Empty, Empty);
    Coll(11, 1, Japanese, Empty, Abc);
    Coll(12, 1, Japanese, Abc, Empty);
    Coll(13, 1, Japanese, Abc, Abc);
    Coll(14, 1, Japanese, Abc, Abd);
    Coll(15, 1, Japanese, Abd, Abc);
    Coll(16, 1, Japanese, PairA, PairB);
    Coll(17, 1, Japanese, A, FullA);
    Coll(18, 1, Japanese, Dangling, A);
    Coll(19, 1, Japanese, Invalid, Valid);
    Coll(20, 0, CLocale, PairA, PairB);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
