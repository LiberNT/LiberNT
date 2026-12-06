/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte string tokenization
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
    {"_mbstok_l", 40, 1, 0, 7, "6100622c2c6300aaaaaaaaaaaaaaaaaa"},
    {"_mbstok_l", 41, 1, 2, 7, "610062002c6300aaaaaaaaaaaaaaaaaa"},
    {"_mbstok_l", 42, 1, 5, 7, "610062002c6300aaaaaaaaaaaaaaaaaa"},
    {"_mbstok_l", 43, 1, -1, 7, "610062002c6300aaaaaaaaaaaaaaaaaa"},
    {"_mbstok_l", 44, 1, 0, 7, "4182a000004282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 45, 1, 5, 7, "4182a000004282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 46, 1, -1, 7, "4182a000004282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 47, 1, 4, 7, "8140814082a000aaaaaaaaaaaaaaaaaa"},
    {"_mbstok_l", 48, 1, -1, 7, "8140814082a000aaaaaaaaaaaaaaaaaa"},
    {"_mbstok_l", 49, 1, 0, 42, "4182a081404282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 50, 1, -1, 7, "4182a081404282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 51, 0, 0, 7, "4182a000404282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 52, 0, 5, 7, "4182a000404282a17a00aaaaaaaaaaaa"},
    {"_mbstok_l", 53, 0, -1, 7, "4182a000404282a17a00aaaaaaaaaaaa"}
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

static void Tok(unsigned int Case, unsigned int Which, _locale_t Locale,
                unsigned char *Buffer, int First, const unsigned char *Delimiter)
{
    unsigned char *Result;
    char Bytes[33];
    int Error;
    int Offset;

    errno = 7;
    Result = _mbstok_l(First ? Buffer : NULL, Delimiter, Locale);
    Error = errno;
    Offset = Result ? (int)(Result - Buffer) : -1;
    Hex(Buffer, Bytes);
    CheckRow("_mbstok_l", Case, Which, Offset, Error, Bytes);
}

START_TEST(mbstring_token)
{
    static const unsigned char Comma[] = ",";
    static const unsigned char FullWidthSpace[] = {0x81, 0x40, 0};
    static const unsigned char DanglingDelimiter[] = {0x81, 0};
    static const unsigned char TokenAscii[] = "a,b,,c";
    static const unsigned char TokenValid[] = {'A', 0x82, 0xa0, 0x81, 0x40, 'B', 0x82, 0xa1, 'z', 0};
    static const unsigned char TokenLeading[] = {0x81, 0x40, 0x81, 0x40, 0x82, 0xa0, 0};
    unsigned char Buffer[24];
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Init(Buffer, TokenAscii);
    Tok(40, 1, Japanese, Buffer, 1, Comma);
    Tok(41, 1, Japanese, Buffer, 0, Comma);
    Tok(42, 1, Japanese, Buffer, 0, Comma);
    Tok(43, 1, Japanese, Buffer, 0, Comma);

    Init(Buffer, TokenValid);
    Tok(44, 1, Japanese, Buffer, 1, FullWidthSpace);
    Tok(45, 1, Japanese, Buffer, 0, FullWidthSpace);
    Tok(46, 1, Japanese, Buffer, 0, FullWidthSpace);

    Init(Buffer, TokenLeading);
    Tok(47, 1, Japanese, Buffer, 1, FullWidthSpace);
    Tok(48, 1, Japanese, Buffer, 0, FullWidthSpace);

    Init(Buffer, TokenValid);
    Tok(49, 1, Japanese, Buffer, 1, DanglingDelimiter);
    Tok(50, 1, Japanese, Buffer, 0, DanglingDelimiter);

    Init(Buffer, TokenValid);
    Tok(51, 0, CLocale, Buffer, 1, FullWidthSpace);
    Tok(52, 0, CLocale, Buffer, 0, FullWidthSpace);
    Tok(53, 0, CLocale, Buffer, 0, FullWidthSpace);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
