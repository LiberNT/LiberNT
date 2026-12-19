/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte ordinal comparisons:     Test locale-aware multibyte ordinal comparisons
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
    {"_mbscmp_l", 0, 1, 0, 7},
    {"_mbscmp_l", 1, 1, -1, 7},
    {"_mbscmp_l", 2, 1, 1, 7},
    {"_mbscmp_l", 3, 1, 0, 7},
    {"_mbscmp_l", 4, 1, -1, 7},
    {"_mbscmp_l", 5, 1, 1, 7},
    {"_mbscmp_l", 6, 1, 0, 7},
    {"_mbscmp_l", 7, 1, 1, 7},
    {"_mbscmp_l", 8, 1, -1, 7},
    {"_mbscmp_l", 9, 1, 1, 7},
    {"_mbscmp_l", 10, 1, -1, 7},
    {"_mbscmp_l", 11, 1, -1, 7},
    {"_mbscmp_l", 12, 1, 0, 7},
    {"_mbscmp_l", 13, 1, 1, 7},
    {"_mbscmp_l", 14, 0, 1, 7},
    {"_mbscmp_l", 15, 0, 1, 7},
    {"_mbsncmp_l", 20, 1, 0, 7},
    {"_mbsncmp_l", 21, 1, 0, 7},
    {"_mbsncmp_l", 22, 1, 0, 7},
    {"_mbsncmp_l", 23, 1, 0, 7},
    {"_mbsncmp_l", 24, 1, 1, 7},
    {"_mbsncmp_l", 25, 1, 1, 7},
    {"_mbsncmp_l", 26, 1, 0, 7},
    {"_mbsncmp_l", 27, 1, 0, 7},
    {"_mbsncmp_l", 28, 0, 0, 7},
    {"_mbsncmp_l", 29, 0, 0, 7}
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

static void Cmp(unsigned int Case, unsigned int Which, _locale_t Locale,
                const unsigned char *Left, const unsigned char *Right)
{
    int Result;
    int Error;
    errno = 7;
    Result = _mbscmp_l(Left, Right, Locale);
    Error = errno;
    CheckRow("_mbscmp_l", Case, Which, Result, Error);
}

static void Ncmp(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right, size_t Count)
{
    int Result;
    int Error;
    errno = 7;
    Result = _mbsncmp_l(Left, Right, Count, Locale);
    Error = errno;
    CheckRow("_mbsncmp_l", Case, Which, Result, Error);
}

START_TEST(mbstring_compare)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Abc[] = "abc";
    static const unsigned char Abd[] = "abd";
    static const unsigned char A[] = "a";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char ValidEndA[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa0, 0};
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Cmp(0, 1, Japanese, Empty, Empty);
    Cmp(1, 1, Japanese, Empty, Abc);
    Cmp(2, 1, Japanese, Abc, Empty);
    Cmp(3, 1, Japanese, Abc, Abc);
    Cmp(4, 1, Japanese, Abc, Abd);
    Cmp(5, 1, Japanese, Abd, Abc);
    Cmp(6, 1, Japanese, Valid, Valid);
    Cmp(7, 1, Japanese, Valid, ValidEndA);
    Cmp(8, 1, Japanese, ValidEndA, Valid);
    Cmp(9, 1, Japanese, PairA, Abc);
    Cmp(10, 1, Japanese, Abc, PairA);
    Cmp(11, 1, Japanese, Dangling, Abc);
    Cmp(12, 1, Japanese, Dangling, A);
    Cmp(13, 1, Japanese, Invalid, Valid);
    Cmp(14, 0, CLocale, Valid, ValidEndA);
    Cmp(15, 0, CLocale, Dangling, A);

    Ncmp(20, 1, Japanese, Valid, ValidEndA, 0);
    Ncmp(21, 1, Japanese, Valid, ValidEndA, 1);
    Ncmp(22, 1, Japanese, Valid, ValidEndA, 2);
    Ncmp(23, 1, Japanese, Valid, ValidEndA, 3);
    Ncmp(24, 1, Japanese, Valid, ValidEndA, 4);
    Ncmp(25, 1, Japanese, Valid, ValidEndA, 99);
    Ncmp(26, 1, Japanese, Dangling, A, 1);
    Ncmp(27, 1, Japanese, Dangling, A, 2);
    Ncmp(28, 0, CLocale, Valid, ValidEndA, 4);
    Ncmp(29, 0, CLocale, Valid, ValidEndA, 5);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
