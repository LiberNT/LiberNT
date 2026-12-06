/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * Test locale-aware multibyte case-insensitive comparisons:     Test locale-aware multibyte case-insensitive comparisons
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
    {"_mbsicmp_l", 50, 1, 0, 7},
    {"_mbsicmp_l", 51, 1, -1, 7},
    {"_mbsicmp_l", 52, 1, 1, 7},
    {"_mbsicmp_l", 53, 1, 0, 7},
    {"_mbsicmp_l", 54, 1, 0, 7},
    {"_mbsicmp_l", 55, 1, -1, 7},
    {"_mbsicmp_l", 56, 1, -1, 7},
    {"_mbsicmp_l", 57, 0, -33, 7},
    {"_mbsicmp_l", 58, 0, 0, 7},
    {"_mbsnicmp_l", 60, 1, 0, 7},
    {"_mbsnicmp_l", 61, 1, 0, 7},
    {"_mbsnicmp_l", 62, 1, 0, 7},
    {"_mbsnicmp_l", 63, 1, -1, 7},
    {"_mbsnicmp_l", 64, 1, 0, 7},
    {"_mbsnicmp_l", 65, 1, -1, 7},
    {"_mbsnicmp_l", 66, 0, 0, 7},
    {"_mbsnicmp_l", 67, 0, 0, 7}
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

static void Icmp(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Left, const unsigned char *Right)
{
    int Result;
    int Error;
    errno = 7;
    Result = _mbsicmp_l(Left, Right, Locale);
    Error = errno;
    CheckRow("_mbsicmp_l", Case, Which, Result, Error);
}

static void Nicmp(unsigned int Case, unsigned int Which, _locale_t Locale,
                  const unsigned char *Left, const unsigned char *Right, size_t Count)
{
    int Result;
    int Error;
    errno = 7;
    Result = _mbsnicmp_l(Left, Right, Count, Locale);
    Error = errno;
    CheckRow("_mbsnicmp_l", Case, Which, Result, Error);
}

START_TEST(mbstring_casecompare)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Abc[] = "abc";
    static const unsigned char Abd[] = "abd";
    static const unsigned char aBc[] = "aBc";
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char PairB[] = {0x82, 0xa1, 0};
    static const unsigned char FullA[] = {0x82, 0x60, 0};
    static const unsigned char Fulla[] = {0x82, 0x81, 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Icmp(50, 1, Japanese, Abc, aBc);
    Icmp(51, 1, Japanese, Abc, Abd);
    Icmp(52, 1, Japanese, Abd, Abc);
    Icmp(53, 1, Japanese, FullA, Fulla);
    Icmp(54, 1, Japanese, FullA, FullA);
    Icmp(55, 1, Japanese, PairA, PairB);
    Icmp(56, 1, Japanese, Empty, Abc);
    Icmp(57, 0, CLocale, FullA, Fulla);
    Icmp(58, 0, CLocale, Abc, aBc);

    Nicmp(60, 1, Japanese, Abc, aBc, 0);
    Nicmp(61, 1, Japanese, Abc, aBc, 2);
    Nicmp(62, 1, Japanese, Abc, Abd, 2);
    Nicmp(63, 1, Japanese, Abc, Abd, 3);
    Nicmp(64, 1, Japanese, FullA, Fulla, 1);
    Nicmp(65, 1, Japanese, FullA, PairA, 1);
    Nicmp(66, 0, CLocale, FullA, Fulla, 1);
    Nicmp(67, 0, CLocale, Abc, aBc, 3);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
