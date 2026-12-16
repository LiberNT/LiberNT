/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test multibyte blank character classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef struct { unsigned int Locale; unsigned int Input; int Result; int Error; } BL_ROW;
static const BL_ROW Rows[] =
{
    { 0, 0x0, 0, 7 },
    { 0, 0x1, 0, 7 },
    { 0, 0x9, 64, 7 },
    { 0, 0x20, 1, 7 },
    { 0, 0x21, 0, 7 },
    { 0, 0x30, 0, 7 },
    { 0, 0x39, 0, 7 },
    { 0, 0x41, 0, 7 },
    { 0, 0x5a, 0, 7 },
    { 0, 0x61, 0, 7 },
    { 0, 0x7a, 0, 7 },
    { 0, 0x7e, 0, 7 },
    { 0, 0x7f, 0, 7 },
    { 0, 0xa1, 0, 7 },
    { 0, 0xdf, 0, 7 },
    { 0, 0x8100, 0, 7 },
    { 0, 0x813f, 0, 7 },
    { 0, 0x8140, 0, 7 },
    { 0, 0x8141, 0, 7 },
    { 0, 0x815f, 0, 7 },
    { 0, 0x8160, 0, 7 },
    { 0, 0x817e, 0, 7 },
    { 0, 0x817f, 0, 7 },
    { 0, 0x8180, 0, 7 },
    { 0, 0x81ff, 0, 7 },
    { 0, 0x8200, 0, 7 },
    { 0, 0x824f, 0, 7 },
    { 0, 0x8258, 0, 7 },
    { 0, 0x8260, 0, 7 },
    { 0, 0x8279, 0, 7 },
    { 0, 0x8281, 0, 7 },
    { 0, 0x829a, 0, 7 },
    { 0, 0x829f, 0, 7 },
    { 0, 0x8340, 0, 7 },
    { 0, 0x889d, 0, 7 },
    { 0, 0x889e, 0, 7 },
    { 0, 0x889f, 0, 7 },
    { 0, 0x88a0, 0, 7 },
    { 0, 0x88ff, 0, 7 },
    { 0, 0x8900, 0, 7 },
    { 0, 0x9871, 0, 7 },
    { 0, 0x9872, 0, 7 },
    { 0, 0x9873, 0, 7 },
    { 0, 0x989e, 0, 7 },
    { 0, 0x989f, 0, 7 },
    { 0, 0x98a0, 0, 7 },
    { 0, 0x98ff, 0, 7 },
    { 0, 0x9900, 0, 7 },
    { 0, 0xea9d, 0, 7 },
    { 0, 0xea9e, 0, 7 },
    { 0, 0xea9f, 0, 7 },
    { 0, 0xeaa4, 0, 7 },
    { 0, 0xeaa5, 0, 7 },
    { 0, 0xe0a4, 0, 7 },
    { 0, 0xffff, 0, 7 },
    { 1, 0x0, 0, 7 },
    { 1, 0x1, 0, 7 },
    { 1, 0x9, 64, 7 },
    { 1, 0x20, 1, 7 },
    { 1, 0x21, 0, 7 },
    { 1, 0x30, 0, 7 },
    { 1, 0x39, 0, 7 },
    { 1, 0x41, 0, 7 },
    { 1, 0x5a, 0, 7 },
    { 1, 0x61, 0, 7 },
    { 1, 0x7a, 0, 7 },
    { 1, 0x7e, 0, 7 },
    { 1, 0x7f, 0, 7 },
    { 1, 0xa1, 1, 7 },
    { 1, 0xdf, 0, 7 },
    { 1, 0x8100, 0, 7 },
    { 1, 0x813f, 0, 7 },
    { 1, 0x8140, 1, 7 },
    { 1, 0x8141, 0, 7 },
    { 1, 0x815f, 0, 7 },
    { 1, 0x8160, 0, 7 },
    { 1, 0x817e, 0, 7 },
    { 1, 0x817f, 0, 7 },
    { 1, 0x8180, 0, 7 },
    { 1, 0x81ff, 0, 7 },
    { 1, 0x8200, 0, 7 },
    { 1, 0x824f, 0, 7 },
    { 1, 0x8258, 0, 7 },
    { 1, 0x8260, 0, 7 },
    { 1, 0x8279, 0, 7 },
    { 1, 0x8281, 0, 7 },
    { 1, 0x829a, 0, 7 },
    { 1, 0x829f, 0, 7 },
    { 1, 0x8340, 0, 7 },
    { 1, 0x889d, 0, 7 },
    { 1, 0x889e, 0, 7 },
    { 1, 0x889f, 0, 7 },
    { 1, 0x88a0, 0, 7 },
    { 1, 0x88ff, 0, 7 },
    { 1, 0x8900, 0, 7 },
    { 1, 0x9871, 0, 7 },
    { 1, 0x9872, 0, 7 },
    { 1, 0x9873, 0, 7 },
    { 1, 0x989e, 0, 7 },
    { 1, 0x989f, 0, 7 },
    { 1, 0x98a0, 0, 7 },
    { 1, 0x98ff, 0, 7 },
    { 1, 0x9900, 0, 7 },
    { 1, 0xea9d, 0, 7 },
    { 1, 0xea9e, 0, 7 },
    { 1, 0xea9f, 0, 7 },
    { 1, 0xeaa4, 0, 7 },
    { 1, 0xeaa5, 0, 7 },
    { 1, 0xe0a4, 0, 7 },
    { 1, 0xffff, 0, 7 },
};

START_TEST(mbstring_mbcblank)
{
    _locale_t CLocale;
    _locale_t Japanese;
    int i;

    CLocale = _create_locale(LC_CTYPE, "C");
    Japanese = _create_locale(LC_CTYPE, ".932");
    ok(CLocale != NULL, "C locale is null\n");
    ok(Japanese != NULL, "Japanese locale is null\n");
    if (!CLocale || !Japanese)
        return;
    for (i = 0; i < (int)(sizeof(Rows) / sizeof(Rows[0])); ++i)
    {
        int Result;

        errno = 7;
        Result = _ismbcblank_l(Rows[i].Input, Rows[i].Locale ? Japanese : CLocale);
        ok(Result == Rows[i].Result, "row %d input 0x%x result %d expected %d\n", i, Rows[i].Input, Result, Rows[i].Result);
        ok(errno == Rows[i].Error, "row %d input 0x%x errno %d expected %d\n", i, Rows[i].Input, errno, Rows[i].Error);
    }
    _free_locale(Japanese);
    _free_locale(CLocale);
}
