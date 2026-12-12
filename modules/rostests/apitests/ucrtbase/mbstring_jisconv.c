/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test JIS and Microsoft Kanji conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

typedef struct { unsigned int Kind; unsigned int Locale; unsigned int Input; unsigned int Result; int Error; } CV_ROW;
static const CV_ROW Rows[] =
{
    { 0, 0, 0x2121, 0x2121, 7 },
    { 0, 0, 0x2122, 0x2122, 7 },
    { 0, 0, 0x215f, 0x215f, 7 },
    { 0, 0, 0x2160, 0x2160, 7 },
    { 0, 0, 0x217e, 0x217e, 7 },
    { 0, 0, 0x2221, 0x2221, 7 },
    { 0, 0, 0x225f, 0x225f, 7 },
    { 0, 0, 0x2260, 0x2260, 7 },
    { 0, 0, 0x227e, 0x227e, 7 },
    { 0, 0, 0x7e21, 0x7e21, 7 },
    { 0, 0, 0x7e7e, 0x7e7e, 7 },
    { 0, 0, 0x2021, 0x2021, 7 },
    { 0, 0, 0x7f21, 0x7f21, 7 },
    { 0, 0, 0x2120, 0x2120, 7 },
    { 0, 0, 0x217f, 0x217f, 7 },
    { 0, 0, 0x8140, 0x8140, 7 },
    { 1, 0, 0x8140, 0x8140, 7 },
    { 1, 0, 0x8141, 0x8141, 7 },
    { 1, 0, 0x815f, 0x815f, 7 },
    { 1, 0, 0x8160, 0x8160, 7 },
    { 1, 0, 0x817e, 0x817e, 7 },
    { 1, 0, 0x817f, 0x817f, 7 },
    { 1, 0, 0x8180, 0x8180, 7 },
    { 1, 0, 0x819f, 0x819f, 7 },
    { 1, 0, 0x81a0, 0x81a0, 7 },
    { 1, 0, 0x81fc, 0x81fc, 7 },
    { 1, 0, 0x9ffc, 0x9ffc, 7 },
    { 1, 0, 0xe0a4, 0xe0a4, 7 },
    { 1, 0, 0xeaa4, 0xeaa4, 7 },
    { 1, 0, 0x40, 0x40, 7 },
    { 1, 0, 0x8100, 0x8100, 7 },
    { 1, 0, 0x817d, 0x817d, 7 },
    { 1, 0, 0x81fd, 0x81fd, 7 },
    { 0, 1, 0x2121, 0x8140, 7 },
    { 0, 1, 0x2122, 0x8141, 7 },
    { 0, 1, 0x215f, 0x817e, 7 },
    { 0, 1, 0x2160, 0x8180, 7 },
    { 0, 1, 0x217e, 0x819e, 7 },
    { 0, 1, 0x2221, 0x819f, 7 },
    { 0, 1, 0x225f, 0x81dd, 7 },
    { 0, 1, 0x2260, 0x81de, 7 },
    { 0, 1, 0x227e, 0x81fc, 7 },
    { 0, 1, 0x7e21, 0xef9f, 7 },
    { 0, 1, 0x7e7e, 0xeffc, 7 },
    { 0, 1, 0x2021, 0x0, 42 },
    { 0, 1, 0x7f21, 0x0, 42 },
    { 0, 1, 0x2120, 0x0, 42 },
    { 0, 1, 0x217f, 0x0, 42 },
    { 0, 1, 0x8140, 0x0, 42 },
    { 1, 1, 0x8140, 0x2121, 7 },
    { 1, 1, 0x8141, 0x2122, 7 },
    { 1, 1, 0x815f, 0x2140, 7 },
    { 1, 1, 0x8160, 0x2141, 7 },
    { 1, 1, 0x817e, 0x215f, 7 },
    { 1, 1, 0x817f, 0x0, 42 },
    { 1, 1, 0x8180, 0x2160, 7 },
    { 1, 1, 0x819f, 0x2221, 7 },
    { 1, 1, 0x81a0, 0x2222, 7 },
    { 1, 1, 0x81fc, 0x227e, 7 },
    { 1, 1, 0x9ffc, 0x5e7e, 7 },
    { 1, 1, 0xe0a4, 0x6026, 7 },
    { 1, 1, 0xeaa4, 0x7426, 7 },
    { 1, 1, 0x40, 0x0, 42 },
    { 1, 1, 0x8100, 0x0, 42 },
    { 1, 1, 0x817d, 0x215e, 7 },
    { 1, 1, 0x81fd, 0x0, 42 },
};
START_TEST(mbstring_jisconv)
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
    {
        unsigned int Result;
        int Error;

        errno = 7;
        if (Rows[Index].Kind == 0)
            Result = _mbcjistojms_l(Rows[Index].Input, Locales[Rows[Index].Locale]);
        else
            Result = _mbcjmstojis_l(Rows[Index].Input, Locales[Rows[Index].Locale]);
        Error = errno;
        ok(Result == Rows[Index].Result, "Row %u: expected result %#x, got %#x\n", Index, Rows[Index].Result, Result);
        ok(Error == Rows[Index].Error, "Row %u: expected errno %d, got %d\n", Index, Rows[Index].Error, Error);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
