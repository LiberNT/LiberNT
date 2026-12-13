/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware multibyte string span behavior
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
    {"_mbspbrk_l", 0, 1, 3, 7},
    {"_mbspbrk_l", 1, 1, 4, 7},
    {"_mbspbrk_l", 2, 1, -1, 7},
    {"_mbspbrk_l", 3, 1, -1, 7},
    {"_mbspbrk_l", 4, 1, -1, 7},
    {"_mbspbrk_l", 5, 1, -1, 7},
    {"_mbspbrk_l", 6, 0, 1, 7},
    {"_mbspbrk_l", 7, 0, 2, 7},
    {"_mbsspn_l", 0, 1, 3, 7},
    {"_mbsspn_l", 1, 1, 0, 7},
    {"_mbsspn_l", 2, 1, 3, 7},
    {"_mbsspn_l", 3, 1, 0, 7},
    {"_mbsspn_l", 4, 1, 0, 7},
    {"_mbsspn_l", 5, 1, 1, 7},
    {"_mbsspn_l", 6, 1, 1, 7},
    {"_mbsspn_l", 7, 0, 3, 7},
    {"_mbscspn_l", 0, 1, 4, 7},
    {"_mbscspn_l", 1, 1, 3, 7},
    {"_mbscspn_l", 2, 1, 4, 7},
    {"_mbscspn_l", 3, 1, 0, 7},
    {"_mbscspn_l", 4, 1, 0, 7},
    {"_mbscspn_l", 5, 1, 4, 7},
    {"_mbscspn_l", 6, 1, 0, 7},
    {"_mbscspn_l", 7, 0, 1, 7},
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

static void Pbrk(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Text, const unsigned char *Control)
{
    const unsigned char *Result;
    errno = 7;
    Result = _mbspbrk_l(Text, Control, Locale);
    CheckRow("_mbspbrk_l", Case, Which, Offset(Text, Result), errno);
}

static void Spn(unsigned int Case, unsigned int Which, _locale_t Locale,
                const unsigned char *Text, const unsigned char *Control)
{
    int Result;
    errno = 7;
    Result = (int)_mbsspn_l(Text, Control, Locale);
    CheckRow("_mbsspn_l", Case, Which, Result, errno);
}

static void Cspn(unsigned int Case, unsigned int Which, _locale_t Locale,
                 const unsigned char *Text, const unsigned char *Control)
{
    int Result;
    errno = 7;
    Result = (int)_mbscspn_l(Text, Control, Locale);
    CheckRow("_mbscspn_l", Case, Which, Result, errno);
}

START_TEST(mbstring_span)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Ascii[] = "abcz";
    static const unsigned char Valid[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    static const unsigned char PairA[] = {0x82, 0xa0, 0};
    static const unsigned char PairB[] = {0x82, 0xa1, 0};
    static const unsigned char TrailA0[] = {0xa0, 0};
    static const unsigned char AsciiB[] = "B";
    static const unsigned char AsciiQ[] = "q";
    static const unsigned char AsciiABC[] = "abc";
    static const unsigned char ControlAPairA[] = {'A', 0x82, 0xa0, 0};
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    Pbrk(0, 1, Japanese, Valid, AsciiB);
    Pbrk(1, 1, Japanese, Valid, PairB);
    Pbrk(2, 1, Japanese, Valid, TrailA0);
    Pbrk(3, 1, Japanese, Valid, AsciiQ);
    Pbrk(4, 1, Japanese, Valid, Empty);
    Pbrk(5, 1, Japanese, Empty, AsciiB);
    Pbrk(6, 0, CLocale, Valid, PairB);
    Pbrk(7, 0, CLocale, Valid, TrailA0);

    Spn(0, 1, Japanese, Valid, ControlAPairA);
    Spn(1, 1, Japanese, Valid, PairA);
    Spn(2, 1, Japanese, Ascii, AsciiABC);
    Spn(3, 1, Japanese, Empty, AsciiABC);
    Spn(4, 1, Japanese, Ascii, Empty);
    Spn(5, 1, Japanese, Dangling, AsciiABC);
    Spn(6, 1, Japanese, Invalid, AsciiABC);
    Spn(7, 0, CLocale, Valid, ControlAPairA);

    Cspn(0, 1, Japanese, Valid, PairB);
    Cspn(1, 1, Japanese, Valid, AsciiB);
    Cspn(2, 1, Japanese, Ascii, AsciiQ);
    Cspn(3, 1, Japanese, Ascii, AsciiABC);
    Cspn(4, 1, Japanese, Empty, AsciiABC);
    Cspn(5, 1, Japanese, Ascii, Empty);
    Cspn(6, 1, Japanese, Dangling, AsciiABC);
    Cspn(7, 0, CLocale, Valid, PairB);

    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
    _free_locale(CLocale);
    _free_locale(Japanese);
}
