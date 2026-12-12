/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte counted concatenation:     Test locale-aware multibyte counted concatenation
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
    {"_mbsncat_l", 60, 1, 1, 7, "00aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 61, 1, 1, 7, "616200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 62, 1, 1, 7, "61626100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 63, 1, 1, 7, "6162616200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 64, 1, 1, 7, "616261626300aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 65, 1, 1, 7, "61626162630000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 66, 1, 1, 7, "4100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 67, 1, 1, 7, "4182a000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 68, 1, 1, 7, "4182a04200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 69, 1, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 70, 1, 1, 7, "4182a04282a10000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 71, 1, 1, 7, "4182a04282a10000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 72, 1, 1, 7, "82a082a100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 73, 1, 1, 7, "82a082a10000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 74, 1, 1, 7, "618282a000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 75, 1, 1, 7, "618282a00000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 76, 1, 1, 7, "61626100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 79, 1, 1, 7, "616261822000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 80, 1, 1, 7, "61626182206200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 81, 0, 1, 7, "4182a000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"},
    {"_mbsncat_l", 82, 0, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}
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

static void Ncat(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Initial, size_t InitialLength,
                 const unsigned char *Source, size_t Count)
{
    unsigned char Dest[128];
    unsigned char *Result;
    int Error;
    char Text[49];

    memset(Dest, 0xaa, sizeof(Dest));
    memcpy(Dest, Initial, InitialLength + 1);
    errno = 7;
    Result = _mbsncat_l(Dest, Source, Count, Locale);
    Error = errno;
    MakeHex(Dest, 24, Text);
    CheckRow("_mbsncat_l", Case, Which, Result == Dest, Error, Text);
}

START_TEST(mbstring_ncat)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Abc[] = "abc";
    static const unsigned char Ab[] = "ab";
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char PairB[] = {0x82, 0xa1, 0};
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

    Ncat(60, 1, Japanese, Empty, 0, Abc, 0);
    Ncat(61, 1, Japanese, Ab, 2, Abc, 0);
    Ncat(62, 1, Japanese, Ab, 2, Abc, 1);
    Ncat(63, 1, Japanese, Ab, 2, Abc, 2);
    Ncat(64, 1, Japanese, Ab, 2, Abc, 3);
    Ncat(65, 1, Japanese, Ab, 2, Abc, 99);
    Ncat(66, 1, Japanese, Empty, 0, Mixed, 1);
    Ncat(67, 1, Japanese, Empty, 0, Mixed, 2);
    Ncat(68, 1, Japanese, Empty, 0, Mixed, 3);
    Ncat(69, 1, Japanese, Empty, 0, Mixed, 4);
    Ncat(70, 1, Japanese, Empty, 0, Mixed, 5);
    Ncat(71, 1, Japanese, Empty, 0, Mixed, 99);
    Ncat(72, 1, Japanese, PairA, 2, PairB, 1);
    Ncat(73, 1, Japanese, PairA, 2, PairB, 99);
    Ncat(74, 1, Japanese, Dangling, 2, PairA, 1);
    Ncat(75, 1, Japanese, Dangling, 2, PairA, 99);
    Ncat(76, 1, Japanese, Ab, 2, Dangling, 1);
    Ncat(79, 1, Japanese, Ab, 2, Invalid, 2);
    Ncat(80, 1, Japanese, Ab, 2, Invalid, 3);
    Ncat(81, 0, CLocale, Empty, 0, Mixed, 3);
    Ncat(82, 0, CLocale, Empty, 0, Mixed, 6);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
