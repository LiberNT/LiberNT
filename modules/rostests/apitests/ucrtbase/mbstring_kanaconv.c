/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test hiragana and katakana conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

typedef struct { unsigned int Locale; unsigned int Input; unsigned int Hira; unsigned int Kata; int Error; } KA_ROW;
static const KA_ROW Rows[] =
{
    { 0, 0x41, 0x41, 0x41, 7 },
    { 0, 0xb6, 0xb6, 0xb6, 7 },
    { 0, 0x829f, 0x829f, 0x829f, 7 },
    { 0, 0x82a0, 0x82a0, 0x82a0, 7 },
    { 0, 0x82aa, 0x82aa, 0x82aa, 7 },
    { 0, 0x82cc, 0x82cc, 0x82cc, 7 },
    { 0, 0x82ee, 0x82ee, 0x82ee, 7 },
    { 0, 0x82f1, 0x82f1, 0x82f1, 7 },
    { 0, 0x82f2, 0x82f2, 0x82f2, 7 },
    { 0, 0x8340, 0x8340, 0x8340, 7 },
    { 0, 0x8341, 0x8341, 0x8341, 7 },
    { 0, 0x834b, 0x834b, 0x834b, 7 },
    { 0, 0x836d, 0x836d, 0x836d, 7 },
    { 0, 0x837e, 0x837e, 0x837e, 7 },
    { 0, 0x837f, 0x837f, 0x837f, 7 },
    { 0, 0x8390, 0x8390, 0x8390, 7 },
    { 0, 0x8393, 0x8393, 0x8393, 7 },
    { 0, 0x8394, 0x8394, 0x8394, 7 },
    { 1, 0x41, 0x41, 0x41, 7 },
    { 1, 0xb6, 0xb6, 0xb6, 7 },
    { 1, 0x829f, 0x829f, 0x8340, 7 },
    { 1, 0x82a0, 0x82a0, 0x8341, 7 },
    { 1, 0x82aa, 0x82aa, 0x834b, 7 },
    { 1, 0x82cc, 0x82cc, 0x836d, 7 },
    { 1, 0x82ee, 0x82ee, 0x8390, 7 },
    { 1, 0x82f1, 0x82f1, 0x8393, 7 },
    { 1, 0x82f2, 0x82f2, 0x82f2, 7 },
    { 1, 0x8340, 0x829f, 0x8340, 7 },
    { 1, 0x8341, 0x82a0, 0x8341, 7 },
    { 1, 0x834b, 0x82aa, 0x834b, 7 },
    { 1, 0x836d, 0x82cc, 0x836d, 7 },
    { 1, 0x837e, 0x82dd, 0x837e, 7 },
    { 1, 0x837f, 0x837f, 0x837f, 7 },
    { 1, 0x8390, 0x82ee, 0x8390, 7 },
    { 1, 0x8393, 0x82f1, 0x8393, 7 },
    { 1, 0x8394, 0x8394, 0x8394, 7 },
};
START_TEST(mbstring_kanaconv)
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
        unsigned int Hira;
        unsigned int Kata;
        int Error;

        errno = 7;
        Hira = _mbctohira_l(Rows[Index].Input, Locales[Rows[Index].Locale]);
        Kata = _mbctokata_l(Rows[Index].Input, Locales[Rows[Index].Locale]);
        Error = errno;
        ok(Hira == Rows[Index].Hira, "Row %u: expected hira %#x, got %#x\n", Index, Rows[Index].Hira, Hira);
        ok(Kata == Rows[Index].Kata, "Row %u: expected kata %#x, got %#x\n", Index, Rows[Index].Kata, Kata);
        ok(Error == Rows[Index].Error, "Row %u: expected errno %d, got %d\n", Index, Rows[Index].Error, Error);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
