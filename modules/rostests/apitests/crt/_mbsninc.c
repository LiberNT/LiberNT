/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _mbsninc
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef unsigned char *(__cdecl *PFN_mbsninc_l)(const unsigned char *, size_t, _locale_t);
static PFN_mbsninc_l p_mbsninc_l;

static void
CheckIncrement(const unsigned char *Source, size_t Count, size_t ExpectedOffset,
               _locale_t Locale)
{
    unsigned char *Result;

    errno = 0xdead;
    Result = p_mbsninc_l(Source, Count, Locale);
    ok(Result == Source + ExpectedOffset, "Wrong offset %ld, expected %ld\n",
       (long)(Result - Source), (long)ExpectedOffset);
    ok_int(errno, 0xdead);
}

START_TEST(_mbsninc)
{
    static const unsigned char Text[] = { 'A', 0x82, 0xa0, 'B', 0x00 };
    static const unsigned char DanglingText[] = { 'A', 0x82, 0x00 };
    static const unsigned char Dangling[] = { 0x82, 0x00 };
    unsigned char *Result;
    _locale_t JapaneseLocale;
    _locale_t CLocale;

    int originalCodePage = _getmbcp();

    p_mbsninc_l = (PFN_mbsninc_l)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_mbsninc_l");
    ok(p_mbsninc_l != NULL, "_mbsninc_l is not exported\n");
    if (!p_mbsninc_l)
        return;

    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (!JapaneseLocale || !CLocale)
    {
        if (JapaneseLocale) _free_locale(JapaneseLocale);
        if (CLocale) _free_locale(CLocale);
        return;
    }

    errno = 0xdead;
    Result = p_mbsninc_l(NULL, 3, JapaneseLocale);
    ok(Result == NULL, "Wrong null result %p\n", Result);
    ok_int(errno, 0xdead);

    CheckIncrement(Text, 0, 0, JapaneseLocale);
    CheckIncrement(Text, 1, 1, JapaneseLocale);
    CheckIncrement(Text, 2, 3, JapaneseLocale);
    CheckIncrement(Text, 3, 4, JapaneseLocale);
    CheckIncrement(Text, 9, 4, JapaneseLocale);
    CheckIncrement(DanglingText, 1, 1, JapaneseLocale);
    CheckIncrement(DanglingText, 2, 1, JapaneseLocale);
    CheckIncrement(Dangling, 1, 0, JapaneseLocale);
    CheckIncrement(Text, 1, 1, CLocale);
    CheckIncrement(Text, 2, 2, CLocale);
    CheckIncrement(Text, 3, 3, CLocale);
    CheckIncrement(Text, 4, 4, CLocale);

    ok_int(_setmbcp(932), 0);
    CheckIncrement(Text, 2, 3, NULL);
    CheckIncrement(DanglingText, 2, 1, NULL);
    ok_int(_setmbcp(1252), 0);
    CheckIncrement(Text, 2, 2, NULL);
    CheckIncrement(DanglingText, 2, 2, NULL);
    ok_int(_setmbcp(originalCodePage), 0);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
