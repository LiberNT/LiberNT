/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test backward multibyte string traversal
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

static unsigned char Inputs[][32] =
{
    { 0 },
    { 'a', 'Z', '0', 0 },
    { 0x82, 0x60, 'A', 0 },
    { 'a', 0x82, 0x81, 'Z', 0 },
    { 0xa1, 0xb1, 'A', 0 },
    { 0x82, 0 },
    { 0x82, 0x20, 'A', 0 },
    { 0xa0, 0x82, 0xa0, 0 },
    { 0x82, 0x82, 0x41, 0x42, 0 },
    { 0x82, 0x7a, 0x82, 0x80, 0x82, 0x9f, 0 }
};

typedef struct { unsigned char Locale; unsigned char Input; unsigned char Position; int Value; } TRAV_ROW;
static const TRAV_ROW Rows[] =
{
    { 0, 0, 0, -1 },
    { 0, 0, 1, 0 },
    { 0, 0, 2, 1 },
    { 0, 0, 3, 2 },
    { 0, 0, 4, 3 },
    { 0, 0, 5, 4 },
    { 0, 0, 6, 5 },
    { 0, 0, 7, 6 },
    { 0, 1, 0, -1 },
    { 0, 1, 1, 0 },
    { 0, 1, 2, 1 },
    { 0, 1, 3, 2 },
    { 0, 1, 4, 3 },
    { 0, 1, 5, 4 },
    { 0, 1, 6, 5 },
    { 0, 1, 7, 6 },
    { 0, 2, 0, -1 },
    { 0, 2, 1, 0 },
    { 0, 2, 2, 1 },
    { 0, 2, 3, 2 },
    { 0, 2, 4, 3 },
    { 0, 2, 5, 4 },
    { 0, 2, 6, 5 },
    { 0, 2, 7, 6 },
    { 0, 3, 0, -1 },
    { 0, 3, 1, 0 },
    { 0, 3, 2, 1 },
    { 0, 3, 3, 2 },
    { 0, 3, 4, 3 },
    { 0, 3, 5, 4 },
    { 0, 3, 6, 5 },
    { 0, 3, 7, 6 },
    { 0, 4, 0, -1 },
    { 0, 4, 1, 0 },
    { 0, 4, 2, 1 },
    { 0, 4, 3, 2 },
    { 0, 4, 4, 3 },
    { 0, 4, 5, 4 },
    { 0, 4, 6, 5 },
    { 0, 4, 7, 6 },
    { 0, 5, 0, -1 },
    { 0, 5, 1, 0 },
    { 0, 5, 2, 1 },
    { 0, 5, 3, 2 },
    { 0, 5, 4, 3 },
    { 0, 5, 5, 4 },
    { 0, 5, 6, 5 },
    { 0, 5, 7, 6 },
    { 0, 6, 0, -1 },
    { 0, 6, 1, 0 },
    { 0, 6, 2, 1 },
    { 0, 6, 3, 2 },
    { 0, 6, 4, 3 },
    { 0, 6, 5, 4 },
    { 0, 6, 6, 5 },
    { 0, 6, 7, 6 },
    { 0, 7, 0, -1 },
    { 0, 7, 1, 0 },
    { 0, 7, 2, 1 },
    { 0, 7, 3, 2 },
    { 0, 7, 4, 3 },
    { 0, 7, 5, 4 },
    { 0, 7, 6, 5 },
    { 0, 7, 7, 6 },
    { 0, 8, 0, -1 },
    { 0, 8, 1, 0 },
    { 0, 8, 2, 1 },
    { 0, 8, 3, 2 },
    { 0, 8, 4, 3 },
    { 0, 8, 5, 4 },
    { 0, 8, 6, 5 },
    { 0, 8, 7, 6 },
    { 0, 9, 0, -1 },
    { 0, 9, 1, 0 },
    { 0, 9, 2, 1 },
    { 0, 9, 3, 2 },
    { 0, 9, 4, 3 },
    { 0, 9, 5, 4 },
    { 0, 9, 6, 5 },
    { 0, 9, 7, 6 },
    { 1, 0, 0, -1 },
    { 1, 0, 1, 0 },
    { 1, 0, 2, 1 },
    { 1, 0, 3, 2 },
    { 1, 0, 4, 3 },
    { 1, 0, 5, 4 },
    { 1, 0, 6, 5 },
    { 1, 0, 7, 6 },
    { 1, 1, 0, -1 },
    { 1, 1, 1, 0 },
    { 1, 1, 2, 1 },
    { 1, 1, 3, 2 },
    { 1, 1, 4, 3 },
    { 1, 1, 5, 4 },
    { 1, 1, 6, 5 },
    { 1, 1, 7, 6 },
    { 1, 2, 0, -1 },
    { 1, 2, 1, 0 },
    { 1, 2, 2, 0 },
    { 1, 2, 3, 2 },
    { 1, 2, 4, 3 },
    { 1, 2, 5, 4 },
    { 1, 2, 6, 5 },
    { 1, 2, 7, 6 },
    { 1, 3, 0, -1 },
    { 1, 3, 1, 0 },
    { 1, 3, 2, 1 },
    { 1, 3, 3, 1 },
    { 1, 3, 4, 3 },
    { 1, 3, 5, 4 },
    { 1, 3, 6, 5 },
    { 1, 3, 7, 6 },
    { 1, 4, 0, -1 },
    { 1, 4, 1, 0 },
    { 1, 4, 2, 1 },
    { 1, 4, 3, 2 },
    { 1, 4, 4, 3 },
    { 1, 4, 5, 4 },
    { 1, 4, 6, 5 },
    { 1, 4, 7, 6 },
    { 1, 5, 0, -1 },
    { 1, 5, 1, 0 },
    { 1, 5, 2, 0 },
    { 1, 5, 3, 2 },
    { 1, 5, 4, 3 },
    { 1, 5, 5, 4 },
    { 1, 5, 6, 5 },
    { 1, 5, 7, 6 },
    { 1, 6, 0, -1 },
    { 1, 6, 1, 0 },
    { 1, 6, 2, 0 },
    { 1, 6, 3, 2 },
    { 1, 6, 4, 3 },
    { 1, 6, 5, 4 },
    { 1, 6, 6, 5 },
    { 1, 6, 7, 6 },
    { 1, 7, 0, -1 },
    { 1, 7, 1, 0 },
    { 1, 7, 2, 1 },
    { 1, 7, 3, 1 },
    { 1, 7, 4, 3 },
    { 1, 7, 5, 4 },
    { 1, 7, 6, 5 },
    { 1, 7, 7, 6 },
    { 1, 8, 0, -1 },
    { 1, 8, 1, 0 },
    { 1, 8, 2, 0 },
    { 1, 8, 3, 2 },
    { 1, 8, 4, 3 },
    { 1, 8, 5, 4 },
    { 1, 8, 6, 5 },
    { 1, 8, 7, 6 },
    { 1, 9, 0, -1 },
    { 1, 9, 1, 0 },
    { 1, 9, 2, 0 },
    { 1, 9, 3, 2 },
    { 1, 9, 4, 2 },
    { 1, 9, 5, 4 },
    { 1, 9, 6, 4 },
    { 1, 9, 7, 6 },
};

static void CheckBackward(unsigned int Row, const TRAV_ROW *Entry, _locale_t Locale)
{
    unsigned char *Base = Inputs[Entry->Input];
    unsigned char *Result;
    long Value;
    int Error;

    errno = 7;
    Result = _mbsdec_l(Base, Base + Entry->Position, Locale);
    Error = errno;
    Value = Result ? (long)(Result - Base) : -1L;
    ok(Value == Entry->Value, "Row %u: expected offset %d, got %ld\n", Row, Entry->Value, Value);
    ok(Error == 7, "Row %u: expected errno 7, got %d\n", Row, Error);
}

START_TEST(mbstring_backward)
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
        CheckBackward(Index, &Rows[Index], Locales[Rows[Index].Locale]);
    _free_locale(Japanese);
    _free_locale(CLocale);
}
