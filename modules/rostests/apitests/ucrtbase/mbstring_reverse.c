/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte string reversal
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
    const char *Function;
    unsigned int Case;
    unsigned int Locale;
    int Result;
    int Error;
    const char *Bytes;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"_mbsrev_l", 30, 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsrev_l", 31, 1, 1, 7, "66656463626100aaaaaaaaaaaaaaaaaa"},
    {"_mbsrev_l", 32, 1, 1, 7, "82a14282a04100aaaaaaaaaaaaaaaaaa"},
    {"_mbsrev_l", 33, 1, 1, 7, "7a82a07982a07800aaaaaaaaaaaaaaaa"},
    {"_mbsrev_l", 34, 1, 1, 22, "610000aaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsrev_l", 35, 1, 1, 7, "6282206100aaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsrev_l", 36, 0, 1, 7, "a18242a0824100aaaaaaaaaaaaaaaaaa"}
};

static unsigned int CheckedRows;

static void CheckRow(const char *Function, unsigned int Case, unsigned int Locale,
                     int Result, int Error, const char *Bytes)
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
    ok(!strcmp(Bytes, Expected->Bytes), "Row %u: expected bytes %s, got %s\n",
       CheckedRows - 1, Expected->Bytes, Bytes);
}

static void Hex(const unsigned char *Buffer, char *Out)
{
    unsigned int i;
    for (i = 0; i < 16; ++i)
        sprintf(Out + i * 2, "%02x", Buffer[i]);
    Out[32] = 0;
}

static void Init(unsigned char *Buffer, const unsigned char *Source)
{
    memset(Buffer, 0xaa, 24);
    strcpy((char *)Buffer, (const char *)Source);
}

static void Rev(unsigned int Case, unsigned int Which, _locale_t Locale,
                const unsigned char *Source)
{
    unsigned char Buffer[24];
    unsigned char *Result;
    char Bytes[33];
    int Error;

    Init(Buffer, Source);
    errno = 7;
    Result = _mbsrev_l(Buffer, Locale);
    Error = errno;
    Hex(Buffer, Bytes);
    CheckRow("_mbsrev_l", Case, Which, Result == Buffer, Error, Bytes);
}

START_TEST(mbstring_reverse)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Ascii[] = "abcdef";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Repeat[] = {'x', 0x82, 0xa0, 'y', 0x82, 0xa0, 'z', 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Rev(30, 1, Japanese, Empty);
    Rev(31, 1, Japanese, Ascii);
    Rev(32, 1, Japanese, Valid);
    Rev(33, 1, Japanese, Repeat);
    Rev(34, 1, Japanese, Dangling);
    Rev(35, 1, Japanese, Invalid);
    Rev(36, 0, CLocale, Valid);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
