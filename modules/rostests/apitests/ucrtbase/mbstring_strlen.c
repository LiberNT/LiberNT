/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test validating multibyte string length helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

static const unsigned char Ascii[] = "abc";
static const unsigned char Empty[] = "";
static const unsigned char Valid[] = { 0x82, 0xa0, 0x82, 0xa1, 0x41, 0 };
static const unsigned char Orphan[] = { 0x41, 0x82, 0 };
static const unsigned char BadTrail[] = { 0x82, 0x20, 0x41, 0 };
static const unsigned char TrailFirst[] = { 0xa0, 0x82, 0xa0, 0 };
static const unsigned char HalfWidth[] = { 0xa1, 0xb1, 0 };
static const unsigned char *const Strings[] =
{
    Ascii, Empty, Valid, Orphan, BadTrail, TrailFirst, HalfWidth
};

typedef struct { unsigned int Locale; unsigned int String; size_t Count; size_t Result; int Error; } SL_ROW;
static const SL_ROW CountedRows[] =
{
    { 0, 0, 0, 0, 7 },
    { 0, 0, 1, 1, 7 },
    { 0, 0, 2, 2, 7 },
    { 0, 0, 3, 3, 7 },
    { 0, 0, 4, 3, 7 },
    { 0, 0, 5, 3, 7 },
    { 0, 0, 6, 3, 7 },
    { 0, 0, 99, 3, 7 },
    { 0, 1, 0, 0, 7 },
    { 0, 1, 1, 0, 7 },
    { 0, 1, 2, 0, 7 },
    { 0, 1, 3, 0, 7 },
    { 0, 1, 4, 0, 7 },
    { 0, 1, 5, 0, 7 },
    { 0, 1, 6, 0, 7 },
    { 0, 1, 99, 0, 7 },
    { 0, 2, 0, 0, 7 },
    { 0, 2, 1, 1, 7 },
    { 0, 2, 2, 2, 7 },
    { 0, 2, 3, 3, 7 },
    { 0, 2, 4, 4, 7 },
    { 0, 2, 5, 5, 7 },
    { 0, 2, 6, 5, 7 },
    { 0, 2, 99, 5, 7 },
    { 0, 3, 0, 0, 7 },
    { 0, 3, 1, 1, 7 },
    { 0, 3, 2, 2, 7 },
    { 0, 3, 3, 2, 7 },
    { 0, 3, 4, 2, 7 },
    { 0, 3, 5, 2, 7 },
    { 0, 3, 6, 2, 7 },
    { 0, 3, 99, 2, 7 },
    { 0, 4, 0, 0, 7 },
    { 0, 4, 1, 1, 7 },
    { 0, 4, 2, 2, 7 },
    { 0, 4, 3, 3, 7 },
    { 0, 4, 4, 3, 7 },
    { 0, 4, 5, 3, 7 },
    { 0, 4, 6, 3, 7 },
    { 0, 4, 99, 3, 7 },
    { 0, 5, 0, 0, 7 },
    { 0, 5, 1, 1, 7 },
    { 0, 5, 2, 2, 7 },
    { 0, 5, 3, 3, 7 },
    { 0, 5, 4, 3, 7 },
    { 0, 5, 5, 3, 7 },
    { 0, 5, 6, 3, 7 },
    { 0, 5, 99, 3, 7 },
    { 0, 6, 0, 0, 7 },
    { 0, 6, 1, 1, 7 },
    { 0, 6, 2, 2, 7 },
    { 0, 6, 3, 2, 7 },
    { 0, 6, 4, 2, 7 },
    { 0, 6, 5, 2, 7 },
    { 0, 6, 6, 2, 7 },
    { 0, 6, 99, 2, 7 },
    { 1, 0, 0, (size_t)-1, 42 },
    { 1, 0, 1, 1, 7 },
    { 1, 0, 2, 2, 7 },
    { 1, 0, 3, 3, 7 },
    { 1, 0, 4, 3, 7 },
    { 1, 0, 5, 3, 7 },
    { 1, 0, 6, 3, 7 },
    { 1, 0, 99, (size_t)-1, 42 },
    { 1, 1, 0, (size_t)-1, 42 },
    { 1, 1, 1, 0, 7 },
    { 1, 1, 2, 0, 7 },
    { 1, 1, 3, 0, 7 },
    { 1, 1, 4, 0, 7 },
    { 1, 1, 5, 0, 7 },
    { 1, 1, 6, 0, 7 },
    { 1, 1, 99, (size_t)-1, 42 },
    { 1, 2, 0, (size_t)-1, 42 },
    { 1, 2, 1, (size_t)-1, 42 },
    { 1, 2, 2, 2, 7 },
    { 1, 2, 3, (size_t)-1, 42 },
    { 1, 2, 4, 4, 7 },
    { 1, 2, 5, 5, 7 },
    { 1, 2, 6, 3, 7 },
    { 1, 2, 99, (size_t)-1, 42 },
    { 1, 3, 0, (size_t)-1, 42 },
    { 1, 3, 1, 1, 7 },
    { 1, 3, 2, (size_t)-1, 42 },
    { 1, 3, 3, (size_t)-1, 42 },
    { 1, 3, 4, (size_t)-1, 42 },
    { 1, 3, 5, (size_t)-1, 42 },
    { 1, 3, 6, (size_t)-1, 42 },
    { 1, 3, 99, (size_t)-1, 42 },
    { 1, 4, 0, (size_t)-1, 42 },
    { 1, 4, 1, (size_t)-1, 42 },
    { 1, 4, 2, (size_t)-1, 42 },
    { 1, 4, 3, (size_t)-1, 42 },
    { 1, 4, 4, (size_t)-1, 42 },
    { 1, 4, 5, (size_t)-1, 42 },
    { 1, 4, 6, (size_t)-1, 42 },
    { 1, 4, 99, (size_t)-1, 42 },
    { 1, 5, 0, (size_t)-1, 42 },
    { 1, 5, 1, (size_t)-1, 42 },
    { 1, 5, 2, (size_t)-1, 42 },
    { 1, 5, 3, (size_t)-1, 42 },
    { 1, 5, 4, (size_t)-1, 42 },
    { 1, 5, 5, (size_t)-1, 42 },
    { 1, 5, 6, (size_t)-1, 42 },
    { 1, 5, 99, (size_t)-1, 42 },
    { 1, 6, 0, (size_t)-1, 42 },
    { 1, 6, 1, 1, 7 },
    { 1, 6, 2, 2, 7 },
    { 1, 6, 3, 2, 7 },
    { 1, 6, 4, 2, 7 },
    { 1, 6, 5, 2, 7 },
    { 1, 6, 6, 2, 7 },
    { 1, 6, 99, (size_t)-1, 42 },
};
static const SL_ROW WholeRows[] =
{
    { 0, 0, 0, 3, 7 },
    { 0, 1, 0, 0, 7 },
    { 0, 2, 0, 5, 7 },
    { 0, 3, 0, 2, 7 },
    { 0, 4, 0, 3, 7 },
    { 0, 5, 0, 3, 7 },
    { 0, 6, 0, 2, 7 },
    { 1, 0, 0, 3, 7 },
    { 1, 1, 0, 0, 7 },
    { 1, 2, 0, 3, 7 },
    { 1, 3, 0, (size_t)-1, 42 },
    { 1, 4, 0, (size_t)-1, 42 },
    { 1, 5, 0, (size_t)-1, 42 },
    { 1, 6, 0, 2, 7 },
};

static void CheckCounted(unsigned int Row, const SL_ROW *Entry, _locale_t Locale)
{
    size_t Result;
    int Error;

    errno = 7;
    Result = _mbstrnlen_l((const char *)Strings[Entry->String], Entry->Count, Locale);
    Error = errno;
    ok(Result == Entry->Result, "Counted row %u: expected length %llu, got %llu\n",
       Row, (unsigned long long)Entry->Result, (unsigned long long)Result);
    ok(Error == Entry->Error, "Counted row %u: expected errno %d, got %d\n", Row, Entry->Error, Error);
}

static void CheckWhole(unsigned int Row, const SL_ROW *Entry, _locale_t Locale)
{
    size_t Result;
    int Error;

    errno = 7;
    Result = _mbstrlen_l((const char *)Strings[Entry->String], Locale);
    Error = errno;
    ok(Result == Entry->Result, "Whole row %u: expected length %llu, got %llu\n",
       Row, (unsigned long long)Entry->Result, (unsigned long long)Result);
    ok(Error == Entry->Error, "Whole row %u: expected errno %d, got %d\n", Row, Entry->Error, Error);
}

START_TEST(mbstring_strlen)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");
    _locale_t Locales[2] = { CLocale, Japanese };
    unsigned int Index;

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    if (!CLocale || !Japanese)
        return;

    for (Index = 0; Index < ARRAYSIZE(CountedRows); ++Index)
        CheckCounted(Index, &CountedRows[Index], Locales[CountedRows[Index].Locale]);
    for (Index = 0; Index < ARRAYSIZE(WholeRows); ++Index)
        CheckWhole(Index, &WholeRows[Index], Locales[WholeRows[Index].Locale]);

    _free_locale(Japanese);
    _free_locale(CLocale);
}
