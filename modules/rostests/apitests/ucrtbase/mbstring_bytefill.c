/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte byte fill behavior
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
    {"_mbsnbset_l", 20, 1, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 21, 1, 1, 7, "2082a04282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 22, 1, 1, 7, "82a0a04282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 23, 1, 1, 7, "82a0204282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 24, 1, 1, 7, "82a082a082a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 25, 1, 1, 7, "82a082a082a000aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 26, 1, 1, 7, "7878784282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 27, 1, 1, 7, "82a02064656600aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 28, 0, 1, 7, "a0a0a04282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnbset_l", 29, 1, 1, 7, "82a000aaaaaaaaaaaaaaaaaaaaaaaaaa"}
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

static void Nbset(unsigned int Case, unsigned int Which, _locale_t Locale,
                  const unsigned char *Source, unsigned int Value, size_t Count)
{
    unsigned char Buffer[24];
    unsigned char *Result;
    char Bytes[33];
    int Error;

    Init(Buffer, Source);
    errno = 7;
    Result = _mbsnbset_l(Buffer, Value, Count, Locale);
    Error = errno;
    Hex(Buffer, Bytes);
    CheckRow("_mbsnbset_l", Case, Which, Result == Buffer, Error, Bytes);
}

START_TEST(mbstring_bytefill)
{
    static const unsigned char Ascii[] = "abcdef";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Nbset(20, 1, Japanese, Valid, 0x82a0, 0);
    Nbset(21, 1, Japanese, Valid, 0x82a0, 1);
    Nbset(22, 1, Japanese, Valid, 0x82a0, 2);
    Nbset(23, 1, Japanese, Valid, 0x82a0, 3);
    Nbset(24, 1, Japanese, Valid, 0x82a0, 4);
    Nbset(25, 1, Japanese, Valid, 0x82a0, 99);
    Nbset(26, 1, Japanese, Valid, 'x', 3);
    Nbset(27, 1, Japanese, Ascii, 0x82a0, 3);
    Nbset(28, 0, CLocale, Valid, 0x82a0, 3);
    Nbset(29, 1, Japanese, Dangling, 0x82a0, 2);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
