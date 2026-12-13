/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte character fill behavior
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
    {"_mbsset_l", 0, 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsset_l", 1, 1, 1, 7, "78787878787800aaaaaaaaaaaaaaaaaa"},
    {"_mbsset_l", 2, 1, 1, 7, "82a082a082a000aaaaaaaaaaaaaaaaaa"},
    {"_mbsset_l", 3, 1, 1, 22, "20202020202000aaaaaaaaaaaaaaaaaa"},
    {"_mbsset_l", 4, 0, 1, 7, "a0a0a0a0a0a000aaaaaaaaaaaaaaaaaa"},
    {"_mbsset_l", 5, 0, 1, 7, "78787878787800aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 10, 1, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 11, 1, 1, 7, "82a0204282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 12, 1, 1, 7, "82a082a082a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 13, 1, 1, 7, "82a082a082a000aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 14, 1, 1, 7, "7878204282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 15, 1, 1, 7, "82a082a0656600aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 16, 1, 1, 7, "82a000aaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 17, 0, 1, 7, "a0a0a04282a100aaaaaaaaaaaaaaaaaa"},
    {"_mbsnset_l", 18, 0, 1, 7, "7878a04282a100aaaaaaaaaaaaaaaaaa"}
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

static void Set(unsigned int Case, unsigned int Which, _locale_t Locale,
                const unsigned char *Source, unsigned int Value)
{
    unsigned char Buffer[24];
    unsigned char *Result;
    char Bytes[33];
    int Error;

    Init(Buffer, Source);
    errno = 7;
    Result = _mbsset_l(Buffer, Value, Locale);
    Error = errno;
    Hex(Buffer, Bytes);
    CheckRow("_mbsset_l", Case, Which, Result == Buffer, Error, Bytes);
}

static void Nset(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Source, unsigned int Value, size_t Count)
{
    unsigned char Buffer[24];
    unsigned char *Result;
    char Bytes[33];
    int Error;

    Init(Buffer, Source);
    errno = 7;
    Result = _mbsnset_l(Buffer, Value, Count, Locale);
    Error = errno;
    Hex(Buffer, Bytes);
    CheckRow("_mbsnset_l", Case, Which, Result == Buffer, Error, Bytes);
}

START_TEST(mbstring_fill)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Ascii[] = "abcdef";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Set(0, 1, Japanese, Empty, 'x');
    Set(1, 1, Japanese, Valid, 'x');
    Set(2, 1, Japanese, Valid, 0x82a0);
    Set(3, 1, Japanese, Valid, 0x8200);
    Set(4, 0, CLocale, Valid, 0x82a0);
    Set(5, 0, CLocale, Valid, 'x');

    Nset(10, 1, Japanese, Valid, 0x82a0, 0);
    Nset(11, 1, Japanese, Valid, 0x82a0, 1);
    Nset(12, 1, Japanese, Valid, 0x82a0, 2);
    Nset(13, 1, Japanese, Valid, 0x82a0, 99);
    Nset(14, 1, Japanese, Valid, 'x', 2);
    Nset(15, 1, Japanese, Ascii, 0x82a0, 2);
    Nset(16, 1, Japanese, Dangling, 0x82a0, 2);
    Nset(17, 0, CLocale, Valid, 0x82a0, 2);
    Nset(18, 0, CLocale, Valid, 'x', 2);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
