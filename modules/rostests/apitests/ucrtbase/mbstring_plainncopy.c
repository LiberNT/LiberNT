/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain multibyte counted copies and concatenation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    unsigned int Case;
    int Same;
    int Error;
    const char *Hex;
} EXPECTED_ROW;

static const EXPECTED_ROW ExpectedRows[] =
{
    { 1, 1, 7, "4182a0aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 2, 1, 7, "4182a04282a1aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 3, 1, 7, "4182a000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 4, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 5, 1, 7, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 6, 1, 7, "616263aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 7, 1, 7, "61626300aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 8, 1, 7, "41aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 9, 1, 7, "4182aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 10, 1, 7, "4182a0aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 11, 1, 7, "4182a042aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 12, 1, 7, "4182a04282aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 13, 1, 7, "4182a04282a1aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 14, 1, 7, "6182aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 15, 1, 7, "618200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 16, 1, 7, "6182aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 17, 1, 7, "618220aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 18, 1, 7, "616200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 19, 1, 7, "61626100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 20, 1, 7, "616261626300aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 21, 1, 7, "4100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 22, 1, 7, "418200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 23, 1, 7, "4182a000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 24, 1, 7, "4182a04200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 25, 1, 7, "4182a0428200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 26, 1, 7, "4182a04282a100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 27, 1, 7, "61626100aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 28, 1, 7, "6162618200aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
    { 29, 1, 7, "616261822000aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" },
};

static unsigned int CheckedRows;

static void MakeHex(const unsigned char *Value, size_t Count, char *Out)
{
    size_t i;
    for (i = 0; i < Count; ++i)
        sprintf(Out + i * 2, "%02x", Value[i]);
    Out[Count * 2] = 0;
}

static void CheckRow(unsigned int Case, int Same, int Error, const char *Hex)
{
    const EXPECTED_ROW *Expected;

    ok(CheckedRows < ARRAYSIZE(ExpectedRows), "Unexpected extra row %u\n", CheckedRows);
    if (CheckedRows >= ARRAYSIZE(ExpectedRows))
        return;

    Expected = &ExpectedRows[CheckedRows++];
    ok(Case == Expected->Case, "Row %u: expected case %u, got %u\n",
       CheckedRows - 1, Expected->Case, Case);
    ok(Same == Expected->Same, "Row %u: expected return equality %d, got %d\n",
       CheckedRows - 1, Expected->Same, Same);
    ok(Error == Expected->Error, "Row %u: expected errno %d, got %d\n",
       CheckedRows - 1, Expected->Error, Error);
    ok(!strcmp(Hex, Expected->Hex), "Row %u: expected hex %s, got %s\n",
       CheckedRows - 1, Expected->Hex, Hex);
}

static char *SaveCTypeLocale(void)
{
    const char *Current = setlocale(LC_CTYPE, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static int RestoreCTypeLocale(const char *Saved)
{
    return setlocale(LC_CTYPE, Saved) != NULL;
}

static void Copy(unsigned int Case, const unsigned char *Source, size_t Count)
{
    unsigned char Dest[256];
    const unsigned char *Result;
    int Error;
    char Text[65];

    memset(Dest, 0xaa, sizeof(Dest));
    errno = 7;
    Result = _mbsncpy(Dest, Source, Count);
    Error = errno;
    MakeHex(Dest, 32, Text);
    CheckRow(Case, Result == Dest, Error, Text);
}

static void Cat(unsigned int Case, const unsigned char *Initial, size_t InitialLength,
                const unsigned char *Source, size_t Count)
{
    unsigned char Dest[256];
    const unsigned char *Result;
    int Error;
    char Text[65];

    memset(Dest, 0xaa, sizeof(Dest));
    memcpy(Dest, Initial, InitialLength + 1);
    errno = 7;
    Result = _mbsncat(Dest, Source, Count);
    Error = errno;
    MakeHex(Dest, 32, Text);
    CheckRow(Case, Result == Dest, Error, Text);
}

START_TEST(mbstring_plainncopy)
{
    static const unsigned char Empty[] = {0};
    static const unsigned char Abc[] = "abc";
    static const unsigned char Ab[] = "ab";
    static const unsigned char Mixed[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa1, 0};
    static const unsigned char Dangling[] = {'a', 0x82, 0};
    static const unsigned char Invalid[] = {'a', 0x82, 0x20, 'b', 0};
    char *SavedLocale = SaveCTypeLocale();
    int PreviousThreadLocale = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    int ThreadLocaleSet = PreviousThreadLocale != -1;
    int CLocaleSet;
    int JapaneseLocaleSet;

    ok(SavedLocale != NULL, "failed to save the incoming LC_CTYPE locale\n");
    ok(ThreadLocaleSet, "per-thread locale selection failed\n");
    if (SavedLocale && ThreadLocaleSet)
    {
        CLocaleSet = setlocale(LC_CTYPE, "C") != NULL;
        ok(CLocaleSet, "C locale selection failed\n");
        if (CLocaleSet)
        {
            Copy(1, Mixed, 3);
            Copy(2, Mixed, 6);
            Cat(3, Empty, 0, Mixed, 3);
            Cat(4, Empty, 0, Mixed, 6);
        }

        JapaneseLocaleSet = setlocale(LC_CTYPE, ".932") != NULL;
        ok(JapaneseLocaleSet, "CP932 locale selection failed\n");
        if (JapaneseLocaleSet)
        {
            Copy(5, Abc, 0);
            Copy(6, Abc, 3);
            Copy(7, Abc, 4);
            Copy(8, Mixed, 1);
            Copy(9, Mixed, 2);
            Copy(10, Mixed, 3);
            Copy(11, Mixed, 4);
            Copy(12, Mixed, 5);
            Copy(13, Mixed, 6);
            Copy(14, Dangling, 2);
            Copy(15, Dangling, 3);
            Copy(16, Invalid, 2);
            Copy(17, Invalid, 3);

            Cat(18, Ab, 2, Abc, 0);
            Cat(19, Ab, 2, Abc, 1);
            Cat(20, Ab, 2, Abc, 3);
            Cat(21, Empty, 0, Mixed, 1);
            Cat(22, Empty, 0, Mixed, 2);
            Cat(23, Empty, 0, Mixed, 3);
            Cat(24, Empty, 0, Mixed, 4);
            Cat(25, Empty, 0, Mixed, 5);
            Cat(26, Empty, 0, Mixed, 6);
            Cat(27, Ab, 2, Dangling, 1);
            Cat(28, Ab, 2, Invalid, 2);
            Cat(29, Ab, 2, Invalid, 3);
        }

        ok(RestoreCTypeLocale(SavedLocale), "incoming LC_CTYPE locale restoration failed\n");
    }
    if (SavedLocale)
        free(SavedLocale);
    if (ThreadLocaleSet)
        ok(_configthreadlocale(PreviousThreadLocale) != -1, "thread-locale mode restoration failed\n");
    ok(CheckedRows == ARRAYSIZE(ExpectedRows), "Expected %u rows, checked %u\n",
       (unsigned int)ARRAYSIZE(ExpectedRows), CheckedRows);
}
