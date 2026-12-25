/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte to single-byte conversion:     Test locale-aware multibyte to single-byte conversion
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
    unsigned int Input;
    unsigned int Result;
    int Error;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"_mbctombb_l", 40, 1, 0x8140, 0x20, 7},
    {"_mbctombb_l", 41, 1, 0x8260, 0x41, 7},
    {"_mbctombb_l", 42, 1, 0x8281, 0x61, 7},
    {"_mbctombb_l", 43, 1, 0x8151, 0x5f, 7},
    {"_mbctombb_l", 44, 1, 0x8340, 0xa7, 7},
    {"_mbctombb_l", 45, 1, 0x82a0, 0xb1, 7},
    {"_mbctombb_l", 46, 1, 0x82a9, 0xb6, 7},
    {"_mbctombb_l", 47, 1, 0x82aa, 0xb6, 7},
    {"_mbctombb_l", 48, 1, 0x82ab, 0xb7, 7},
    {"_mbctombb_l", 49, 1, 0x82ac, 0xb7, 7},
    {"_mbctombb_l", 50, 1, 0x838f, 0xdc, 7},
    {"_mbctombb_l", 51, 1, 0x8393, 0xdd, 7},
    {"_mbctombb_l", 52, 1, 0x8142, 0xa1, 7},
    {"_mbctombb_l", 53, 1, 0x8141, 0xa4, 7},
    {"_mbctombb_l", 54, 1, 0x8397, 0x8397, 7},
    {"_mbctombb_l", 55, 1, 0x41, 0x41, 7},
    {"_mbctombb_l", 56, 1, 0x100, 0x100, 7},
    {"_mbctombb_l", 57, 1, 0x10000, 0x10000, 7},
    {"_mbctombb_l", 58, 0, 0x8260, 0x8260, 7},
    {"_mbctombb_l", 59, 0, 0x41, 0x41, 7}
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Case, unsigned int Locale,
                     unsigned int Input, unsigned int Result, int Error)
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
    ok(Input == Expected->Input, "Row %u: expected input 0x%x, got 0x%x\n",
       CheckedRows - 1, Expected->Input, Input);
    ok(Result == Expected->Result, "Row %u: expected result 0x%x, got 0x%x\n",
       CheckedRows - 1, Expected->Result, Result);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
}

static void ToMbb(unsigned int Case, unsigned int Which, _locale_t Locale, unsigned int C)
{
    unsigned int Result;
    int Error;

    errno = 7;
    Result = _mbctombb_l(C, Locale);
    Error = errno;
    CheckRow("_mbctombb_l", Case, Which, C, Result, Error);
}

START_TEST(mbstring_to_mbb)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");

    if (CLocale && Japanese)
    {
        ToMbb(40, 1, Japanese, 0x8140);
        ToMbb(41, 1, Japanese, 0x8260);
        ToMbb(42, 1, Japanese, 0x8281);
        ToMbb(43, 1, Japanese, 0x8151);
        ToMbb(44, 1, Japanese, 0x8340);
        ToMbb(45, 1, Japanese, 0x82a0);
        ToMbb(46, 1, Japanese, 0x82a9);
        ToMbb(47, 1, Japanese, 0x82aa);
        ToMbb(48, 1, Japanese, 0x82ab);
        ToMbb(49, 1, Japanese, 0x82ac);
        ToMbb(50, 1, Japanese, 0x838f);
        ToMbb(51, 1, Japanese, 0x8393);
        ToMbb(52, 1, Japanese, 0x8142);
        ToMbb(53, 1, Japanese, 0x8141);
        ToMbb(54, 1, Japanese, 0x8397);
        ToMbb(55, 1, Japanese, 0x41);
        ToMbb(56, 1, Japanese, 0x100);
        ToMbb(57, 1, Japanese, 0x10000);
        ToMbb(58, 0, CLocale, 0x8260);
        ToMbb(59, 0, CLocale, 0x41);
    }
    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    if (CLocale)
        _free_locale(CLocale);
    if (Japanese)
        _free_locale(Japanese);
}
