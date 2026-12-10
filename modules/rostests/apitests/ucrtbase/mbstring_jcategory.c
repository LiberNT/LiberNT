/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test Japanese multibyte character category classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

static const unsigned int Values[] =
{
    0x0000, 0x0009, 0x000a, 0x000d, 0x0020, 0x0021, 0x002f,
    0x0030, 0x0039, 0x003a, 0x0041, 0x005a, 0x005f, 0x0061,
    0x007a, 0x007e, 0x007f, 0x00a0, 0x00a1, 0x00b1, 0x00ff,
    0x0100, 0x8140, 0x8141, 0x817e, 0x817f, 0x8180, 0x81ac,
    0x81ad, 0x824f, 0x8258, 0x8260, 0x8279, 0x8281, 0x829a,
    0x829f, 0x8340, 0x837e, 0x837f, 0x8380, 0x8396, 0x8397,
    0x8200, 0x82ff, 0xffff
};

typedef struct { unsigned char Locale; unsigned char Function; unsigned char Input; int Result; } CAT_ROW;
static const CAT_ROW Rows[] =
{
    { 0, 0, 0, 0 },
    { 0, 0, 1, 0 },
    { 0, 0, 2, 0 },
    { 0, 0, 3, 0 },
    { 0, 0, 4, 0 },
    { 0, 0, 5, 0 },
    { 0, 0, 6, 0 },
    { 0, 0, 7, 0 },
    { 0, 0, 8, 0 },
    { 0, 0, 9, 0 },
    { 0, 0, 10, 0 },
    { 0, 0, 11, 0 },
    { 0, 0, 12, 0 },
    { 0, 0, 13, 0 },
    { 0, 0, 14, 0 },
    { 0, 0, 15, 0 },
    { 0, 0, 16, 0 },
    { 0, 0, 17, 0 },
    { 0, 0, 18, 0 },
    { 0, 0, 19, 0 },
    { 0, 0, 20, 0 },
    { 0, 0, 21, 0 },
    { 0, 0, 22, 0 },
    { 0, 0, 23, 0 },
    { 0, 0, 24, 0 },
    { 0, 0, 25, 0 },
    { 0, 0, 26, 0 },
    { 0, 0, 27, 0 },
    { 0, 0, 28, 0 },
    { 0, 0, 29, 0 },
    { 0, 0, 30, 0 },
    { 0, 0, 31, 0 },
    { 0, 0, 32, 0 },
    { 0, 0, 33, 0 },
    { 0, 0, 34, 0 },
    { 0, 0, 35, 0 },
    { 0, 0, 36, 0 },
    { 0, 0, 37, 0 },
    { 0, 0, 38, 0 },
    { 0, 0, 39, 0 },
    { 0, 0, 40, 0 },
    { 0, 0, 41, 0 },
    { 0, 0, 42, 0 },
    { 0, 0, 43, 0 },
    { 0, 0, 44, 0 },
    { 0, 1, 0, 0 },
    { 0, 1, 1, 0 },
    { 0, 1, 2, 0 },
    { 0, 1, 3, 0 },
    { 0, 1, 4, 0 },
    { 0, 1, 5, 0 },
    { 0, 1, 6, 0 },
    { 0, 1, 7, 0 },
    { 0, 1, 8, 0 },
    { 0, 1, 9, 0 },
    { 0, 1, 10, 0 },
    { 0, 1, 11, 0 },
    { 0, 1, 12, 0 },
    { 0, 1, 13, 0 },
    { 0, 1, 14, 0 },
    { 0, 1, 15, 0 },
    { 0, 1, 16, 0 },
    { 0, 1, 17, 0 },
    { 0, 1, 18, 0 },
    { 0, 1, 19, 0 },
    { 0, 1, 20, 0 },
    { 0, 1, 21, 0 },
    { 0, 1, 22, 0 },
    { 0, 1, 23, 0 },
    { 0, 1, 24, 0 },
    { 0, 1, 25, 0 },
    { 0, 1, 26, 0 },
    { 0, 1, 27, 0 },
    { 0, 1, 28, 0 },
    { 0, 1, 29, 0 },
    { 0, 1, 30, 0 },
    { 0, 1, 31, 0 },
    { 0, 1, 32, 0 },
    { 0, 1, 33, 0 },
    { 0, 1, 34, 0 },
    { 0, 1, 35, 0 },
    { 0, 1, 36, 0 },
    { 0, 1, 37, 0 },
    { 0, 1, 38, 0 },
    { 0, 1, 39, 0 },
    { 0, 1, 40, 0 },
    { 0, 1, 41, 0 },
    { 0, 1, 42, 0 },
    { 0, 1, 43, 0 },
    { 0, 1, 44, 0 },
    { 1, 0, 0, 0 },
    { 1, 0, 1, 0 },
    { 1, 0, 2, 0 },
    { 1, 0, 3, 0 },
    { 1, 0, 4, 0 },
    { 1, 0, 5, 0 },
    { 1, 0, 6, 0 },
    { 1, 0, 7, 0 },
    { 1, 0, 8, 0 },
    { 1, 0, 9, 0 },
    { 1, 0, 10, 0 },
    { 1, 0, 11, 0 },
    { 1, 0, 12, 0 },
    { 1, 0, 13, 0 },
    { 1, 0, 14, 0 },
    { 1, 0, 15, 0 },
    { 1, 0, 16, 0 },
    { 1, 0, 17, 0 },
    { 1, 0, 18, 0 },
    { 1, 0, 19, 0 },
    { 1, 0, 20, 0 },
    { 1, 0, 21, 0 },
    { 1, 0, 22, 0 },
    { 1, 0, 23, 0 },
    { 1, 0, 24, 0 },
    { 1, 0, 25, 0 },
    { 1, 0, 26, 0 },
    { 1, 0, 27, 0 },
    { 1, 0, 28, 0 },
    { 1, 0, 29, 0 },
    { 1, 0, 30, 0 },
    { 1, 0, 31, 0 },
    { 1, 0, 32, 0 },
    { 1, 0, 33, 0 },
    { 1, 0, 34, 0 },
    { 1, 0, 35, 0 },
    { 1, 0, 36, 1 },
    { 1, 0, 37, 1 },
    { 1, 0, 38, 0 },
    { 1, 0, 39, 1 },
    { 1, 0, 40, 1 },
    { 1, 0, 41, 0 },
    { 1, 0, 42, 0 },
    { 1, 0, 43, 0 },
    { 1, 0, 44, 0 },
    { 1, 1, 0, 0 },
    { 1, 1, 1, 0 },
    { 1, 1, 2, 0 },
    { 1, 1, 3, 0 },
    { 1, 1, 4, 0 },
    { 1, 1, 5, 0 },
    { 1, 1, 6, 0 },
    { 1, 1, 7, 0 },
    { 1, 1, 8, 0 },
    { 1, 1, 9, 0 },
    { 1, 1, 10, 0 },
    { 1, 1, 11, 0 },
    { 1, 1, 12, 0 },
    { 1, 1, 13, 0 },
    { 1, 1, 14, 0 },
    { 1, 1, 15, 0 },
    { 1, 1, 16, 0 },
    { 1, 1, 17, 0 },
    { 1, 1, 18, 0 },
    { 1, 1, 19, 0 },
    { 1, 1, 20, 0 },
    { 1, 1, 21, 0 },
    { 1, 1, 22, 0 },
    { 1, 1, 23, 1 },
    { 1, 1, 24, 1 },
    { 1, 1, 25, 0 },
    { 1, 1, 26, 1 },
    { 1, 1, 27, 1 },
    { 1, 1, 28, 0 },
    { 1, 1, 29, 0 },
    { 1, 1, 30, 0 },
    { 1, 1, 31, 0 },
    { 1, 1, 32, 0 },
    { 1, 1, 33, 0 },
    { 1, 1, 34, 0 },
    { 1, 1, 35, 0 },
    { 1, 1, 36, 0 },
    { 1, 1, 37, 0 },
    { 1, 1, 38, 0 },
    { 1, 1, 39, 0 },
    { 1, 1, 40, 0 },
    { 1, 1, 41, 0 },
    { 1, 1, 42, 0 },
    { 1, 1, 43, 0 },
    { 1, 1, 44, 0 },
};

static void CheckJapaneseCategory(unsigned int Row, const CAT_ROW *Entry, _locale_t Locale)
{
    int Result, Error;

    errno = 7;
    Result = Entry->Function == 0 ? _ismbckata_l(Values[Entry->Input], Locale)
                                  : _ismbcsymbol_l(Values[Entry->Input], Locale);
    Error = errno;
    ok(Result == Entry->Result, "Row %u: expected result %d, got %d\n", Row, Entry->Result, Result);
    ok(Error == 7, "Row %u: expected errno 7, got %d\n", Row, Error);
}

START_TEST(mbstring_jcategory)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");
    _locale_t Locales[2] = { CLocale, Japanese };
    unsigned int Index;

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;
    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
        CheckJapaneseCategory(Index, &Rows[Index], Locales[Rows[Index].Locale]);
    _free_locale(Japanese);
    _free_locale(CLocale);
}
