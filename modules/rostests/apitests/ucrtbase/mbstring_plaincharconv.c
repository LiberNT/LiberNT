/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain multibyte character conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    const char *Function;
    unsigned int Case;
    unsigned int Input;
    unsigned int Result;
    int Error;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    { "_mbbtombc", 1, 0x41, 0x41, 7 },
    { "_mbbtombc", 2, 0xb6, 0xb6, 7 },
    { "_mbctombb", 3, 0x8260, 0x8260, 7 },
    { "_mbctombb", 4, 0x41, 0x41, 7 },
    { "_mbbtombc", 5, 0x20, 0x20, 7 },
    { "_mbbtombc", 6, 0x41, 0x41, 7 },
    { "_mbbtombc", 7, 0x61, 0x61, 7 },
    { "_mbbtombc", 8, 0x7e, 0x7e, 7 },
    { "_mbbtombc", 9, 0x1f, 0x1f, 7 },
    { "_mbbtombc", 10, 0x7f, 0x7f, 7 },
    { "_mbbtombc", 11, 0xa0, 0xa0, 7 },
    { "_mbbtombc", 12, 0xa1, 0xa1, 7 },
    { "_mbbtombc", 13, 0xa7, 0xa7, 7 },
    { "_mbbtombc", 14, 0xb1, 0xb1, 7 },
    { "_mbbtombc", 15, 0xb6, 0xb6, 7 },
    { "_mbbtombc", 16, 0xc0, 0xc0, 7 },
    { "_mbbtombc", 17, 0xdc, 0xdc, 7 },
    { "_mbbtombc", 18, 0xdd, 0xdd, 7 },
    { "_mbbtombc", 19, 0xde, 0xde, 7 },
    { "_mbbtombc", 20, 0xdf, 0xdf, 7 },
    { "_mbbtombc", 21, 0xe0, 0xe0, 7 },
    { "_mbbtombc", 22, 0x100, 0x100, 7 },
    { "_mbctombb", 23, 0x8140, 0x8140, 7 },
    { "_mbctombb", 24, 0x8260, 0x8260, 7 },
    { "_mbctombb", 25, 0x8281, 0x8281, 7 },
    { "_mbctombb", 26, 0x8151, 0x8151, 7 },
    { "_mbctombb", 27, 0x8340, 0x8340, 7 },
    { "_mbctombb", 28, 0x82a0, 0x82a0, 7 },
    { "_mbctombb", 29, 0x82a9, 0x82a9, 7 },
    { "_mbctombb", 30, 0x82aa, 0x82aa, 7 },
    { "_mbctombb", 31, 0x82ab, 0x82ab, 7 },
    { "_mbctombb", 32, 0x82ac, 0x82ac, 7 },
    { "_mbctombb", 33, 0x838f, 0x838f, 7 },
    { "_mbctombb", 34, 0x8393, 0x8393, 7 },
    { "_mbctombb", 35, 0x8142, 0x8142, 7 },
    { "_mbctombb", 36, 0x8141, 0x8141, 7 },
    { "_mbctombb", 37, 0x8397, 0x8397, 7 },
    { "_mbctombb", 38, 0x41, 0x41, 7 },
    { "_mbctombb", 39, 0x100, 0x100, 7 },
    { "_mbctombb", 40, 0x10000, 0x10000, 7 },
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Case, unsigned int Input,
                     unsigned int Result, int Error)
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
    ok(Input == Expected->Input, "Row %u: expected input 0x%x, got 0x%x\n",
       CheckedRows - 1, Expected->Input, Input);
    ok(Result == Expected->Result, "Row %u: expected result 0x%x, got 0x%x\n",
       CheckedRows - 1, Expected->Result, Result);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
}

static void ToMbc(unsigned int Case, unsigned int C)
{
    unsigned int Result;
    int Error;

    errno = 7;
    Result = _mbbtombc(C);
    Error = errno;
    CheckRow("_mbbtombc", Case, C, Result, Error);
}

static void ToMbb(unsigned int Case, unsigned int C)
{
    unsigned int Result;
    int Error;

    errno = 7;
    Result = _mbctombb(C);
    Error = errno;
    CheckRow("_mbctombb", Case, C, Result, Error);
}

static char *SaveCTypeLocale(void)
{
    const char *Current = setlocale(LC_CTYPE, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static int RestoreCTypeLocale(const char *Saved)
{
    return setlocale(LC_CTYPE, Saved) != NULL;
}

START_TEST(mbstring_plaincharconv)
{
    char *SavedLocale = SaveCTypeLocale();
    int CLocaleSet;
    int JapaneseLocaleSet;

    ok(SavedLocale != NULL, "failed to save the incoming LC_CTYPE locale\n");
    if (SavedLocale)
    {
        CLocaleSet = setlocale(LC_CTYPE, "C") != NULL;
        ok(CLocaleSet, "C locale selection failed\n");
        if (CLocaleSet)
        {
            ToMbc(1, 0x41);
            ToMbc(2, 0xb6);
            ToMbb(3, 0x8260);
            ToMbb(4, 0x41);
        }

        JapaneseLocaleSet = setlocale(LC_CTYPE, ".932") != NULL;
        ok(JapaneseLocaleSet, "CP932 locale selection failed\n");
        if (JapaneseLocaleSet)
        {
            ToMbc(5, 0x20);
            ToMbc(6, 0x41);
            ToMbc(7, 0x61);
            ToMbc(8, 0x7e);
            ToMbc(9, 0x1f);
            ToMbc(10, 0x7f);
            ToMbc(11, 0xa0);
            ToMbc(12, 0xa1);
            ToMbc(13, 0xa7);
            ToMbc(14, 0xb1);
            ToMbc(15, 0xb6);
            ToMbc(16, 0xc0);
            ToMbc(17, 0xdc);
            ToMbc(18, 0xdd);
            ToMbc(19, 0xde);
            ToMbc(20, 0xdf);
            ToMbc(21, 0xe0);
            ToMbc(22, 0x100);

            ToMbb(23, 0x8140);
            ToMbb(24, 0x8260);
            ToMbb(25, 0x8281);
            ToMbb(26, 0x8151);
            ToMbb(27, 0x8340);
            ToMbb(28, 0x82a0);
            ToMbb(29, 0x82a9);
            ToMbb(30, 0x82aa);
            ToMbb(31, 0x82ab);
            ToMbb(32, 0x82ac);
            ToMbb(33, 0x838f);
            ToMbb(34, 0x8393);
            ToMbb(35, 0x8142);
            ToMbb(36, 0x8141);
            ToMbb(37, 0x8397);
            ToMbb(38, 0x41);
            ToMbb(39, 0x100);
            ToMbb(40, 0x10000);
        }

        ok(RestoreCTypeLocale(SavedLocale), "incoming LC_CTYPE locale restoration failed\n");
        free(SavedLocale);
    }
    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
