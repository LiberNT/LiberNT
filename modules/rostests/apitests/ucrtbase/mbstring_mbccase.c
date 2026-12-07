/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test multibyte character case conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

typedef struct { unsigned int Locale; unsigned int Input; unsigned int Lower; unsigned int Upper; int Error; } CS_ROW;
static const CS_ROW Rows[] =
{
    { 0, 0x41, 0x61, 0x41, 7 },
    { 0, 0x5a, 0x7a, 0x5a, 7 },
    { 0, 0x61, 0x61, 0x41, 7 },
    { 0, 0x7a, 0x7a, 0x5a, 7 },
    { 0, 0x30, 0x30, 0x30, 7 },
    { 0, 0x8260, 0x8260, 0x8260, 7 },
    { 0, 0x8279, 0x8279, 0x8279, 7 },
    { 0, 0x8281, 0x8281, 0x8281, 7 },
    { 0, 0x829a, 0x829a, 0x829a, 7 },
    { 0, 0x8261, 0x8261, 0x8261, 7 },
    { 0, 0x829b, 0x829b, 0x829b, 7 },
    { 0, 0x8140, 0x8140, 0x8140, 7 },
    { 0, 0x82, 0x82, 0x82, 7 },
    { 0, 0x8200, 0x8200, 0x8200, 7 },
    { 0, 0xffff, 0xffff, 0xffff, 7 },
    { 1, 0x41, 0x61, 0x41, 7 },
    { 1, 0x5a, 0x7a, 0x5a, 7 },
    { 1, 0x61, 0x61, 0x41, 7 },
    { 1, 0x7a, 0x7a, 0x5a, 7 },
    { 1, 0x30, 0x30, 0x30, 7 },
    { 1, 0x8260, 0x8281, 0x8260, 7 },
    { 1, 0x8279, 0x829a, 0x8279, 7 },
    { 1, 0x8281, 0x8281, 0x8260, 7 },
    { 1, 0x829a, 0x829a, 0x8279, 7 },
    { 1, 0x8261, 0x8282, 0x8261, 7 },
    { 1, 0x829b, 0x829b, 0x829b, 7 },
    { 1, 0x8140, 0x8140, 0x8140, 7 },
    { 1, 0x82, 0x82, 0x82, 7 },
    { 1, 0x8200, 0x8200, 0x8200, 7 },
    { 1, 0xffff, 0xffff, 0xffff, 7 },
};
START_TEST(mbstring_mbccase)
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
        unsigned int Lower;
        unsigned int Upper;
        int Error;

        errno = 7;
        Lower = _mbctolower_l(Rows[Index].Input, Locales[Rows[Index].Locale]);
        Upper = _mbctoupper_l(Rows[Index].Input, Locales[Rows[Index].Locale]);
        Error = errno;
        ok(Lower == Rows[Index].Lower, "Row %u: expected lower %#x, got %#x\n", Index, Rows[Index].Lower, Lower);
        ok(Upper == Rows[Index].Upper, "Row %u: expected upper %#x, got %#x\n", Index, Rows[Index].Upper, Upper);
        ok(Error == Rows[Index].Error, "Row %u: expected errno %d, got %d\n", Index, Rows[Index].Error, Error);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
