/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     %s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#include "mbstring_locale_testlib.h"

static const unsigned char Strings[][12] =
{
    { 0x00 },
    { 'a', 'b', 'c', 0x00 },
    { 'a', 0x82, 0xa0, 'b', 0x82, 0xa1, 'c', 0x00 },
    { 'a', 0x82, 0x00 },
    { 0x81, 0x20, 'a', 0x00 },
    { 0xa1, 0xdf, 'a', 0x00 },
    { 0x40, 0x7e, 'a', 0x00 },
    { 0xe0, 0xfc, 'a', 0x00 },
    { 0xfd, 0xfe, 'a', 0x00 }
};

typedef struct { unsigned int String; unsigned int Count; unsigned int IsNull; size_t ByteCount; size_t CharCount; int ByteError; int CharError; } PCT_ROW;
static const PCT_ROW Rows[] =
{
    { 0, 0, 0, 0, 0, 7, 7 },
    { 0, 1, 0, 0, 0, 7, 7 },
    { 0, 2, 0, 0, 0, 7, 7 },
    { 0, 3, 0, 0, 0, 7, 7 },
    { 0, 4, 0, 0, 0, 7, 7 },
    { 0, 5, 0, 0, 0, 7, 7 },
    { 0, 6, 0, 0, 0, 7, 7 },
    { 0, 7, 0, 0, 0, 7, 7 },
    { 0, 8, 0, 0, 0, 7, 7 },
    { 0, 10, 0, 0, 0, 7, 7 },
    { 1, 0, 0, 0, 0, 7, 7 },
    { 1, 1, 0, 1, 1, 7, 7 },
    { 1, 2, 0, 2, 2, 7, 7 },
    { 1, 3, 0, 3, 3, 7, 7 },
    { 1, 4, 0, 3, 3, 7, 7 },
    { 1, 5, 0, 3, 3, 7, 7 },
    { 1, 6, 0, 3, 3, 7, 7 },
    { 1, 7, 0, 3, 3, 7, 7 },
    { 1, 8, 0, 3, 3, 7, 7 },
    { 1, 10, 0, 3, 3, 7, 7 },
    { 2, 0, 0, 0, 0, 7, 7 },
    { 2, 1, 0, 1, 1, 7, 7 },
    { 2, 2, 0, 2, 2, 7, 7 },
    { 2, 3, 0, 3, 3, 7, 7 },
    { 2, 4, 0, 4, 4, 7, 7 },
    { 2, 5, 0, 5, 5, 7, 7 },
    { 2, 6, 0, 6, 6, 7, 7 },
    { 2, 7, 0, 7, 7, 7, 7 },
    { 2, 8, 0, 7, 7, 7, 7 },
    { 2, 10, 0, 7, 7, 7, 7 },
    { 3, 0, 0, 0, 0, 7, 7 },
    { 3, 1, 0, 1, 1, 7, 7 },
    { 3, 2, 0, 2, 2, 7, 7 },
    { 3, 3, 0, 2, 2, 7, 7 },
    { 3, 4, 0, 2, 2, 7, 7 },
    { 3, 5, 0, 2, 2, 7, 7 },
    { 3, 6, 0, 2, 2, 7, 7 },
    { 3, 7, 0, 2, 2, 7, 7 },
    { 3, 8, 0, 2, 2, 7, 7 },
    { 3, 10, 0, 2, 2, 7, 7 },
    { 4, 0, 0, 0, 0, 7, 7 },
    { 4, 1, 0, 1, 1, 7, 7 },
    { 4, 2, 0, 2, 2, 7, 7 },
    { 4, 3, 0, 3, 3, 7, 7 },
    { 4, 4, 0, 3, 3, 7, 7 },
    { 4, 5, 0, 3, 3, 7, 7 },
    { 4, 6, 0, 3, 3, 7, 7 },
    { 4, 7, 0, 3, 3, 7, 7 },
    { 4, 8, 0, 3, 3, 7, 7 },
    { 4, 10, 0, 3, 3, 7, 7 },
    { 5, 0, 0, 0, 0, 7, 7 },
    { 5, 1, 0, 1, 1, 7, 7 },
    { 5, 2, 0, 2, 2, 7, 7 },
    { 5, 3, 0, 3, 3, 7, 7 },
    { 5, 4, 0, 3, 3, 7, 7 },
    { 5, 5, 0, 3, 3, 7, 7 },
    { 5, 6, 0, 3, 3, 7, 7 },
    { 5, 7, 0, 3, 3, 7, 7 },
    { 5, 8, 0, 3, 3, 7, 7 },
    { 5, 10, 0, 3, 3, 7, 7 },
    { 6, 0, 0, 0, 0, 7, 7 },
    { 6, 1, 0, 1, 1, 7, 7 },
    { 6, 2, 0, 2, 2, 7, 7 },
    { 6, 3, 0, 3, 3, 7, 7 },
    { 6, 4, 0, 3, 3, 7, 7 },
    { 6, 5, 0, 3, 3, 7, 7 },
    { 6, 6, 0, 3, 3, 7, 7 },
    { 6, 7, 0, 3, 3, 7, 7 },
    { 6, 8, 0, 3, 3, 7, 7 },
    { 6, 10, 0, 3, 3, 7, 7 },
    { 7, 0, 0, 0, 0, 7, 7 },
    { 7, 1, 0, 1, 1, 7, 7 },
    { 7, 2, 0, 2, 2, 7, 7 },
    { 7, 3, 0, 3, 3, 7, 7 },
    { 7, 4, 0, 3, 3, 7, 7 },
    { 7, 5, 0, 3, 3, 7, 7 },
    { 7, 6, 0, 3, 3, 7, 7 },
    { 7, 7, 0, 3, 3, 7, 7 },
    { 7, 8, 0, 3, 3, 7, 7 },
    { 7, 10, 0, 3, 3, 7, 7 },
    { 8, 0, 0, 0, 0, 7, 7 },
    { 8, 1, 0, 1, 1, 7, 7 },
    { 8, 2, 0, 2, 2, 7, 7 },
    { 8, 3, 0, 3, 3, 7, 7 },
    { 8, 4, 0, 3, 3, 7, 7 },
    { 8, 5, 0, 3, 3, 7, 7 },
    { 8, 6, 0, 3, 3, 7, 7 },
    { 8, 7, 0, 3, 3, 7, 7 },
    { 8, 8, 0, 3, 3, 7, 7 },
    { 8, 10, 0, 3, 3, 7, 7 },
    { 0, 0, 1, 0, 0, 7, 7 },
};

START_TEST(mbstring_plaincount)
{
    char *SavedLocale = SaveCTypeLocale();
    int OriginalMbcp = _getmbcp();
    int OriginalLower = _mbctolower(0xc4);
    int RestoreMbcp;
    int LocaleSet = 0;
    int MbcpSet = 0;
    int MbcpRestored = 1;
    int i;

    ok(SavedLocale != NULL, "failed to save the incoming LC_CTYPE locale\n");
    if (SavedLocale)
    {
        LocaleSet = setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL;
        ok(LocaleSet, "Japanese locale is unavailable\n");
        MbcpSet = _setmbcp(0) == 0;
        ok(MbcpSet, "single-byte multibyte code page selection failed\n");
        if (LocaleSet && MbcpSet)
        {
            ok(_getmbcp() == 0, "_getmbcp returned %d\n", _getmbcp());
            ok(_ismbblead(0x82) == 0, "plain lead classification changed\n");
            for (i = 0; i < (int)(sizeof(Rows) / sizeof(Rows[0])); ++i)
            {
                const unsigned char *String;
                size_t ByteCount;
                size_t CharCount;
                int ByteError;
                int CharError;

                String = Rows[i].IsNull ? NULL : Strings[Rows[i].String];
                errno = 7;
                ByteCount = _mbsnbcnt(String, Rows[i].Count);
                ByteError = errno;
                errno = 7;
                CharCount = _mbsnccnt(String, Rows[i].Count);
                CharError = errno;
                ok(ByteCount == Rows[i].ByteCount, "row %d byte count %u expected %u\n", i, (unsigned int)ByteCount, (unsigned int)Rows[i].ByteCount);
                ok(ByteError == Rows[i].ByteError, "row %d byte errno %d expected %d\n", i, ByteError, Rows[i].ByteError);
                ok(CharCount == Rows[i].CharCount, "row %d char count %u expected %u\n", i, (unsigned int)CharCount, (unsigned int)Rows[i].CharCount);
                ok(CharError == Rows[i].CharError, "row %d char errno %d expected %d\n", i, CharError, Rows[i].CharError);
            }
        }

        ok(RestoreCTypeLocale(SavedLocale), "incoming LC_CTYPE locale restoration failed\n");
        free(SavedLocale);
    }
    if (MbcpSet)
    {
        RestoreMbcp = OriginalMbcp == 0 ? _MB_CP_ANSI : OriginalMbcp;
        MbcpRestored = _setmbcp(RestoreMbcp) == 0;
    }
    ok(MbcpRestored, "incoming multibyte code page restoration failed\n");
    ok(_mbctolower(0xc4) == OriginalLower,
       "incoming single-byte mapping changed from 0x%x to 0x%x\n",
       OriginalLower, _mbctolower(0xc4));
}
