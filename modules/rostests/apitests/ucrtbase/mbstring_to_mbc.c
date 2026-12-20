/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware single-byte to multibyte conversion:     Test locale-aware single-byte to multibyte conversion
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
    {"_mbbtombc_l", 10, 1, 0x20, 0x8140, 7},
    {"_mbbtombc_l", 11, 1, 0x41, 0x8260, 7},
    {"_mbbtombc_l", 12, 1, 0x61, 0x8281, 7},
    {"_mbbtombc_l", 13, 1, 0x7e, 0x8150, 7},
    {"_mbbtombc_l", 14, 1, 0x1f, 0x1f, 7},
    {"_mbbtombc_l", 15, 1, 0x7f, 0x7f, 7},
    {"_mbbtombc_l", 16, 1, 0xa0, 0xa0, 7},
    {"_mbbtombc_l", 17, 1, 0xa1, 0x8142, 7},
    {"_mbbtombc_l", 18, 1, 0xa7, 0x8340, 7},
    {"_mbbtombc_l", 19, 1, 0xb1, 0x8341, 7},
    {"_mbbtombc_l", 20, 1, 0xb6, 0x834a, 7},
    {"_mbbtombc_l", 21, 1, 0xc0, 0x835e, 7},
    {"_mbbtombc_l", 22, 1, 0xdc, 0x838f, 7},
    {"_mbbtombc_l", 23, 1, 0xdd, 0x8393, 7},
    {"_mbbtombc_l", 24, 1, 0xde, 0x814a, 7},
    {"_mbbtombc_l", 25, 1, 0xdf, 0x814b, 7},
    {"_mbbtombc_l", 26, 1, 0xe0, 0xe0, 7},
    {"_mbbtombc_l", 27, 1, 0x100, 0x100, 7},
    {"_mbbtombc_l", 28, 0, 0x41, 0x41, 7},
    {"_mbbtombc_l", 29, 0, 0xb6, 0xb6, 7}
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

static void ToMbc(unsigned int Case, unsigned int Which, _locale_t Locale, unsigned int C)
{
    unsigned int Result;
    int Error;

    errno = 7;
    Result = _mbbtombc_l(C, Locale);
    Error = errno;
    CheckRow("_mbbtombc_l", Case, Which, C, Result, Error);
}

START_TEST(mbstring_to_mbc)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");

    if (CLocale && Japanese)
    {
        ToMbc(10, 1, Japanese, 0x20);
        ToMbc(11, 1, Japanese, 0x41);
        ToMbc(12, 1, Japanese, 0x61);
        ToMbc(13, 1, Japanese, 0x7e);
        ToMbc(14, 1, Japanese, 0x1f);
        ToMbc(15, 1, Japanese, 0x7f);
        ToMbc(16, 1, Japanese, 0xa0);
        ToMbc(17, 1, Japanese, 0xa1);
        ToMbc(18, 1, Japanese, 0xa7);
        ToMbc(19, 1, Japanese, 0xb1);
        ToMbc(20, 1, Japanese, 0xb6);
        ToMbc(21, 1, Japanese, 0xc0);
        ToMbc(22, 1, Japanese, 0xdc);
        ToMbc(23, 1, Japanese, 0xdd);
        ToMbc(24, 1, Japanese, 0xde);
        ToMbc(25, 1, Japanese, 0xdf);
        ToMbc(26, 1, Japanese, 0xe0);
        ToMbc(27, 1, Japanese, 0x100);
        ToMbc(28, 0, CLocale, 0x41);
        ToMbc(29, 0, CLocale, 0xb6);
    }
    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    if (CLocale)
        _free_locale(CLocale);
    if (Japanese)
        _free_locale(Japanese);
}
