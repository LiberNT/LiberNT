/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte character-count case collation:     Test locale-aware multibyte character-count case collation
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
    {"_mbsnicoll_l", 60, 1, 0, 7},
    {"_mbsnicoll_l", 61, 1, 0, 7},
    {"_mbsnicoll_l", 62, 1, 0, 7},
    {"_mbsnicoll_l", 63, 1, -1, 7},
    {"_mbsnicoll_l", 64, 1, 0, 7},
    {"_mbsnicoll_l", 65, 1, -1, 7},
    {"_mbsnicoll_l", 66, 1, 1, 7},
    {"_mbsnicoll_l", 67, 1, 1, 7},
    {"_mbsnicoll_l", 68, 0, 0, 7},
    {"_mbsnicoll_l", 69, 0, 0, 7}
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

static void Nicoll(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right, size_t Count)
{
    int Result;
    int Error;

    errno = 7;
    Result = _mbsnicoll_l(Left, Right, Count, Locale);
    Error = errno;
    CheckRow("_mbsnicoll_l", Case, Which, Result, Error);
}

START_TEST(mbstring_nicollate)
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


    Nicoll(60, 1, Japanese, Abc, aBc, 0);
    Nicoll(61, 1, Japanese, Abc, aBc, 2);
    Nicoll(62, 1, Japanese, Abc, Abd, 2);
    Nicoll(63, 1, Japanese, Abc, Abd, 3);
    Nicoll(64, 1, Japanese, FullA, Fulla, 1);
    Nicoll(65, 1, Japanese, FullA, PairA, 1);
    Nicoll(66, 1, Japanese, Valid, ValidEndA, 4);
    Nicoll(67, 1, Japanese, Valid, ValidEndA, 99);
    Nicoll(68, 0, CLocale, FullA, Fulla, 1);
    Nicoll(69, 0, CLocale, Abc, aBc, 3);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
