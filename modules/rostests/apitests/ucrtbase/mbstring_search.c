/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte string search behavior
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
    {"_mbschr_l", 0, 1, 3, 7},
    {"_mbschr_l", 1, 1, 1, 7},
    {"_mbschr_l", 2, 1, -1, 7},
    {"_mbschr_l", 3, 1, 6, 7},
    {"_mbschr_l", 4, 1, 3, 7},
    {"_mbschr_l", 5, 1, -1, 7},
    {"_mbschr_l", 6, 1, 3, 7},
    {"_mbschr_l", 7, 0, 3, 7},
    {"_mbschr_l", 8, 0, 2, 7},
    {"_mbschr_l", 9, 0, 2, 7},
    {"_mbschr_l", 10, 0, 6, 7},
    {"_mbsrchr_l", 0, 1, 4, 7},
    {"_mbsrchr_l", 1, 1, 6, 7},
    {"_mbsrchr_l", 2, 1, -1, 7},
    {"_mbsrchr_l", 3, 1, 7, 7},
    {"_mbsrchr_l", 4, 1, 4, 7},
    {"_mbsrchr_l", 5, 1, 2, 7},
    {"_mbsrchr_l", 6, 0, 5, 7},
    {"_mbsrchr_l", 7, 0, 5, 7},
    {"_mbsstr_l", 0, 1, 0, 7},
    {"_mbsstr_l", 1, 1, 0, 7},
    {"_mbsstr_l", 2, 1, 3, 7},
    {"_mbsstr_l", 3, 1, 1, 7},
    {"_mbsstr_l", 4, 1, -1, 7},
    {"_mbsstr_l", 5, 1, 1, 7},
    {"_mbsstr_l", 6, 1, -1, 7},
    {"_mbsstr_l", 7, 1, -1, 7},
    {"_mbsstr_l", 8, 1, -1, 7},
    {"_mbsstr_l", 9, 0, 1, 7},
    {"_mbsstr_l", 10, 0, 2, 7},
    {"_mbsstr_l", 11, 0, 0, 7},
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

static int Offset(const unsigned char *Base, const unsigned char *Result)
{
    return Result ? (int)(Result - Base) : -1;
}

static void Chr(unsigned int Case, unsigned int Which, _locale_t Locale,
                const unsigned char *Text, unsigned int Value)
{
    const unsigned char *Result;
    errno = 7;
    Result = _mbschr_l(Text, Value, Locale);
    CheckRow("_mbschr_l", Case, Which, Offset(Text, Result), errno);
}

static void Rchr(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Text, unsigned int Value)
{
    const unsigned char *Result;
    errno = 7;
    Result = _mbsrchr_l(Text, Value, Locale);
    CheckRow("_mbsrchr_l", Case, Which, Offset(Text, Result), errno);
}

static void Str(unsigned int Case, unsigned int Which, _locale_t Locale,
                const unsigned char *Text, const unsigned char *Needle)
{
    const unsigned char *Result;
    errno = 7;
    Result = _mbsstr_l(Text, Needle, Locale);
    CheckRow("_mbsstr_l", Case, Which, Offset(Text, Result), errno);
}

START_TEST(mbstring_search)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Repeat[] = {'x', 0x82, 0xa0, 'y', 0x82, 0xa0, 'z', 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char TrailA0[] = {0xa0, 0};
    static const unsigned char AsciiB[] = "B";
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Chr(0, 1, Japanese, Valid, 'B');
    Chr(1, 1, Japanese, Valid, 0x82a0);
    Chr(2, 1, Japanese, Valid, 0xa0);
    Chr(3, 1, Japanese, Valid, 0);
    Chr(4, 1, Japanese, Repeat, 'y');
    Chr(5, 1, Japanese, Dangling, 0x82a0);
    Chr(6, 1, Japanese, Invalid, 'b');
    Chr(7, 0, CLocale, Valid, 'B');
    Chr(8, 0, CLocale, Valid, 0x82a0);
    Chr(9, 0, CLocale, Valid, 0xa0);
    Chr(10, 0, CLocale, Valid, 0);

    Rchr(0, 1, Japanese, Repeat, 0x82a0);
    Rchr(1, 1, Japanese, Repeat, 'z');
    Rchr(2, 1, Japanese, Repeat, 0xa0);
    Rchr(3, 1, Japanese, Repeat, 0);
    Rchr(4, 1, Japanese, Valid, 0x82a1);
    Rchr(5, 1, Japanese, Dangling, 0x82a0);
    Rchr(6, 0, CLocale, Repeat, 0x82a0);
    Rchr(7, 0, CLocale, Repeat, 0xa0);

    Str(0, 1, Japanese, Valid, Empty);
    Str(1, 1, Japanese, Empty, Empty);
    Str(2, 1, Japanese, Valid, AsciiB);
    Str(3, 1, Japanese, Valid, PairA);
    Str(4, 1, Japanese, Valid, TrailA0);
    Str(5, 1, Japanese, Repeat, PairA);
    Str(6, 1, Japanese, Empty, PairA);
    Str(7, 1, Japanese, Dangling, PairA);
    Str(8, 1, Japanese, Invalid, AsciiB);
    Str(9, 0, CLocale, Valid, PairA);
    Str(10, 0, CLocale, Valid, TrailA0);
    Str(11, 0, CLocale, Empty, Empty);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
