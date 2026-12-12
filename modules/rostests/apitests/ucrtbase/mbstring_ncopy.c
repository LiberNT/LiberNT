/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte counted copies:     Test locale-aware multibyte counted copies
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
    int Same;
    int Error;
    const char *Hex;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    {"_mbsncpy_l", 30, 1, 1, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 31, 1, 1, 7, "61aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 32, 1, 1, 7, "6162aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 33, 1, 1, 7, "616263aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 34, 1, 1, 7, "61626300aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 35, 1, 1, 7, "616263000000000000000000000000000000000000000000"},
    {"_mbsncpy_l", 36, 1, 1, 7, "41aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 37, 1, 1, 7, "4182a0aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 38, 1, 1, 7, "4182a042aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 39, 1, 1, 7, "4182a04282a1aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 40, 1, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 41, 1, 1, 7, "4182a04282a1000000000000000000000000000000000000"},
    {"_mbsncpy_l", 42, 1, 1, 7, "61aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 43, 1, 1, 7, "610000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 44, 1, 1, 7, "61000000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 45, 1, 1, 7, "610000000000000000000000000000000000000000000000"},
    {"_mbsncpy_l", 46, 1, 1, 7, "618220aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 47, 1, 1, 7, "61822062aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 48, 0, 1, 7, "4182a0aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 49, 0, 1, 7, "4182a04282a1aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 50, 1, 1, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncpy_l", 51, 1, 1, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}
};

static unsigned int CheckedRows;

static void MakeHex(const unsigned char *Value, size_t Count, char *Out)
{
    size_t i;
    for (i = 0; i < Count; ++i)
        sprintf(Out + i * 2, "%02x", Value[i]);
    Out[Count * 2] = 0;
}

static void CheckRow(const char *Function, unsigned int Case, unsigned int Locale,
                     int Same, int Error, const char *Hex)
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
    ok(Same == Expected->Same, "Row %u: expected return equality %d, got %d\n",
       CheckedRows - 1, Expected->Same, Same);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
    ok(!strcmp(Hex, Expected->Hex), "Row %u: expected hex %s, got %s\n",
       CheckedRows - 1, Expected->Hex, Hex);
}

static void Ncpy(unsigned int Case, unsigned int Which, _locale_t Locale,
                 unsigned char *Dest, const unsigned char *Source, size_t Count)
{
    unsigned char Local[128];
    unsigned char *Result;
    int Error;
    char Text[49];

    memset(Local, 0xaa, sizeof(Local));
    errno = 7;
    Result = _mbsncpy_l(Dest, Source, Count, Locale);
    Error = errno;
    MakeHex(Dest == NULL ? Local : Dest, 24, Text);
    CheckRow("_mbsncpy_l", Case, Which, Result == Dest, Error, Text);
}

static void NcpyBuf(unsigned int Case, unsigned int Which, _locale_t Locale,
                    const unsigned char *Source, size_t Count)
{
    unsigned char Dest[128];

    memset(Dest, 0xaa, sizeof(Dest));
    Ncpy(Case, Which, Locale, Dest, Source, Count);
}

START_TEST(mbstring_ncopy)
{
    static const unsigned char Abc[] = "abc";
    static const unsigned char Mixed[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
    {
        if (Japanese)
            _free_locale(Japanese);
        if (CLocale)
            _free_locale(CLocale);
        return;
    }

    NcpyBuf(30, 1, Japanese, Abc, 0);
    NcpyBuf(31, 1, Japanese, Abc, 1);
    NcpyBuf(32, 1, Japanese, Abc, 2);
    NcpyBuf(33, 1, Japanese, Abc, 3);
    NcpyBuf(34, 1, Japanese, Abc, 4);
    NcpyBuf(35, 1, Japanese, Abc, 99);
    NcpyBuf(36, 1, Japanese, Mixed, 1);
    NcpyBuf(37, 1, Japanese, Mixed, 2);
    NcpyBuf(38, 1, Japanese, Mixed, 3);
    NcpyBuf(39, 1, Japanese, Mixed, 4);
    NcpyBuf(40, 1, Japanese, Mixed, 5);
    NcpyBuf(41, 1, Japanese, Mixed, 99);
    NcpyBuf(42, 1, Japanese, Dangling, 1);
    NcpyBuf(43, 1, Japanese, Dangling, 2);
    NcpyBuf(44, 1, Japanese, Dangling, 3);
    NcpyBuf(45, 1, Japanese, Dangling, 99);
    NcpyBuf(46, 1, Japanese, Invalid, 2);
    NcpyBuf(47, 1, Japanese, Invalid, 3);
    NcpyBuf(48, 0, CLocale, Mixed, 3);
    NcpyBuf(49, 0, CLocale, Mixed, 6);
    Ncpy(50, 1, Japanese, NULL, NULL, 0);
    Ncpy(51, 1, Japanese, NULL, Abc, 0);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
