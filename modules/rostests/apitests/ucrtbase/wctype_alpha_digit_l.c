/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate alphabetic and numeric wide ctype locale functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <wctype.h>

#undef _iswalnum_l
#undef _iswalpha_l
#undef _iswdigit_l
#undef _iswlower_l
#undef _iswupper_l
#undef _iswxdigit_l

typedef int (__cdecl *ISW_L)(wint_t, _locale_t);

typedef struct
{
    const char *Name;
    ISW_L Function;
    int A;
    int a;
    int Digit0;
    int Underscore;
    int LatinUpper;
    int LatinLower;
    int GreekUpper;
    int GreekLower;
    int WEof;
} ALPHA_DIGIT_ROW;

static void RunRow(const ALPHA_DIGIT_ROW *Row, _locale_t Locale)
{
    static const struct
    {
        wint_t Input;
        size_t Offset;
    } Inputs[] =
    {
        {L'A', offsetof(ALPHA_DIGIT_ROW, A)},
        {L'a', offsetof(ALPHA_DIGIT_ROW, a)},
        {L'0', offsetof(ALPHA_DIGIT_ROW, Digit0)},
        {L'_', offsetof(ALPHA_DIGIT_ROW, Underscore)},
        {0x00c4, offsetof(ALPHA_DIGIT_ROW, LatinUpper)},
        {0x00e4, offsetof(ALPHA_DIGIT_ROW, LatinLower)},
        {0x0391, offsetof(ALPHA_DIGIT_ROW, GreekUpper)},
        {0x03b1, offsetof(ALPHA_DIGIT_ROW, GreekLower)},
        {WEOF, offsetof(ALPHA_DIGIT_ROW, WEof)},
    };
    size_t Index;

    for (Index = 0; Index < _countof(Inputs); ++Index)
    {
        int Expected = *(const int *)((const char *)Row + Inputs[Index].Offset);
        int Result;
        int Error;

        errno = 7;
        Result = Row->Function(Inputs[Index].Input, Locale);
        Error = errno;
        ok(Result == Expected, "%s U+%04X result %d expected %d\n",
           Row->Name, (unsigned int)Inputs[Index].Input, Result, Expected);
        ok(Error == 7, "%s U+%04X errno %d expected 7\n",
           Row->Name, (unsigned int)Inputs[Index].Input, Error);
    }
}

START_TEST(wctype_alpha_digit_l)
{
    static const ALPHA_DIGIT_ROW Rows[] =
    {
        {"_iswalpha_l", _iswalpha_l, 0x101, 0x102, 0, 0, 0x101, 0x102, 0x101, 0x102, 0},
        {"_iswupper_l", _iswupper_l, 1, 0, 0, 0, 1, 0, 1, 0, 0},
        {"_iswlower_l", _iswlower_l, 0, 2, 0, 0, 0, 2, 0, 2, 0},
        {"_iswdigit_l", _iswdigit_l, 0, 0, 4, 0, 0, 0, 0, 0, 0},
        {"_iswxdigit_l", _iswxdigit_l, 0x80, 0x80, 0x80, 0, 0, 0, 0, 0, 0},
        {"_iswalnum_l", _iswalnum_l, 0x101, 0x102, 4, 0, 0x101, 0x102, 0x101, 0x102, 0},
    };
    _locale_t Latin1 = _create_locale(LC_CTYPE, ".1252");
    size_t Index;

    ok(Latin1 != NULL, "Latin-1 locale creation failed\n");
    for (Index = 0; Index < _countof(Rows); ++Index)
        RunRow(&Rows[Index], NULL);
    if (Latin1)
    {
        RunRow(&Rows[0], Latin1);
        RunRow(&Rows[5], Latin1);
        _free_locale(Latin1);
    }
}
