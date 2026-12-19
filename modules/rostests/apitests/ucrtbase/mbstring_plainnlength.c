/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain counted multibyte string length
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include "mbstring_locale_testlib.h"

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

typedef struct { unsigned int String; size_t Count; size_t Result; int Error; } PNL_ROW;
static const PNL_ROW Rows[] =
{
    { 0, 0, 0, 7 },
    { 0, 1, 1, 7 },
    { 0, 2, 2, 7 },
    { 0, 3, 3, 7 },
    { 0, 4, 3, 7 },
    { 0, 5, 3, 7 },
    { 0, 6, 3, 7 },
    { 0, 99, 3, 7 },
    { 1, 0, 0, 7 },
    { 1, 1, 0, 7 },
    { 1, 2, 0, 7 },
    { 1, 3, 0, 7 },
    { 1, 4, 0, 7 },
    { 1, 5, 0, 7 },
    { 1, 6, 0, 7 },
    { 1, 99, 0, 7 },
    { 2, 0, 0, 7 },
    { 2, 1, 1, 7 },
    { 2, 2, 2, 7 },
    { 2, 3, 3, 7 },
    { 2, 4, 4, 7 },
    { 2, 5, 5, 7 },
    { 2, 6, 5, 7 },
    { 2, 99, 5, 7 },
    { 3, 0, 0, 7 },
    { 3, 1, 1, 7 },
    { 3, 2, 2, 7 },
    { 3, 3, 2, 7 },
    { 3, 4, 2, 7 },
    { 3, 5, 2, 7 },
    { 3, 6, 2, 7 },
    { 3, 99, 2, 7 },
    { 4, 0, 0, 7 },
    { 4, 1, 1, 7 },
    { 4, 2, 2, 7 },
    { 4, 3, 3, 7 },
    { 4, 4, 3, 7 },
    { 4, 5, 3, 7 },
    { 4, 6, 3, 7 },
    { 4, 99, 3, 7 },
    { 5, 0, 0, 7 },
    { 5, 1, 1, 7 },
    { 5, 2, 2, 7 },
    { 5, 3, 3, 7 },
    { 5, 4, 3, 7 },
    { 5, 5, 3, 7 },
    { 5, 6, 3, 7 },
    { 5, 99, 3, 7 },
    { 6, 0, 0, 7 },
    { 6, 1, 1, 7 },
    { 6, 2, 2, 7 },
    { 6, 3, 2, 7 },
    { 6, 4, 2, 7 },
    { 6, 5, 2, 7 },
    { 6, 6, 2, 7 },
    { 6, 99, 2, 7 },
};

static void TestLengths(const char *LocaleLabel)
{
    unsigned int i;

    for (i = 0; i < sizeof(Rows) / sizeof(Rows[0]); ++i)
    {
        size_t Result;
        int Error;

        errno = 7;
        Result = _mbsnlen(Strings[Rows[i].String], Rows[i].Count);
        Error = errno;
        ok(Result == Rows[i].Result, "%s row %u length %llu expected %llu\n",
           LocaleLabel, i, (unsigned long long)Result, (unsigned long long)Rows[i].Result);
        ok(Error == Rows[i].Error, "%s row %u errno %d expected %d\n",
           LocaleLabel, i, Error, Rows[i].Error);
    }
}

START_TEST(mbstring_plainnlength)
{
    char *SavedLocale = SaveCTypeLocale();
    int CLocaleSet;
    int JapaneseLocaleSet;

    ok(SavedLocale != NULL, "failed to save the incoming LC_CTYPE locale\n");
    if (SavedLocale)
    {
        CLocaleSet = setlocale(LC_CTYPE, "C") != NULL;
        ok(CLocaleSet, "C locale is unavailable\n");
        if (CLocaleSet)
            TestLengths("C");

        JapaneseLocaleSet = setlocale(LC_CTYPE, ".932") != NULL;
        ok(JapaneseLocaleSet, "CP932 locale is unavailable\n");
        if (JapaneseLocaleSet)
            TestLengths("CP932");

        ok(RestoreCTypeLocale(SavedLocale), "incoming LC_CTYPE locale restoration failed\n");
        free(SavedLocale);
    }
}
