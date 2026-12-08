/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate whitespace and printable wide ctype locale functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <wctype.h>

#undef _iswblank_l
#undef _iswcntrl_l
#undef _iswgraph_l
#undef _iswprint_l
#undef _iswpunct_l
#undef _iswspace_l

typedef int (__cdecl *ISW_L)(wint_t, _locale_t);

typedef struct
{
    const char *Name;
    ISW_L Function;
    int Nul;
    int Tab;
    int Newline;
    int Space;
    int Exclaim;
    int Underscore;
    int A;
    int Digit0;
    int Nbsp;
    int WEof;
} SPACE_PRINT_ROW;

static void RunRow(const SPACE_PRINT_ROW *Row, _locale_t Locale)
{
    static const struct
    {
        wint_t Input;
        size_t Offset;
    } Inputs[] =
    {
        {0x0000, offsetof(SPACE_PRINT_ROW, Nul)},
        {L'\t', offsetof(SPACE_PRINT_ROW, Tab)},
        {L'\n', offsetof(SPACE_PRINT_ROW, Newline)},
        {L' ', offsetof(SPACE_PRINT_ROW, Space)},
        {L'!', offsetof(SPACE_PRINT_ROW, Exclaim)},
        {L'_', offsetof(SPACE_PRINT_ROW, Underscore)},
        {L'A', offsetof(SPACE_PRINT_ROW, A)},
        {L'0', offsetof(SPACE_PRINT_ROW, Digit0)},
        {0x00a0, offsetof(SPACE_PRINT_ROW, Nbsp)},
        {WEOF, offsetof(SPACE_PRINT_ROW, WEof)},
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

START_TEST(wctype_space_print_l)
{
    static const SPACE_PRINT_ROW Rows[] =
    {
        {"_iswspace_l", _iswspace_l, 0, 8, 8, 8, 0, 0, 0, 0, 8, 0},
        {"_iswblank_l", _iswblank_l, 0, 0x40, 0, 0x40, 0, 0, 0, 0, 0, 0},
        {"_iswcntrl_l", _iswcntrl_l, 0x20, 0x20, 0x20, 0, 0, 0, 0, 0, 0, 0},
        {"_iswpunct_l", _iswpunct_l, 0, 0, 0, 0, 0x10, 0x10, 0, 0, 0, 0},
        {"_iswprint_l", _iswprint_l, 0, 0, 0, 0x40, 0x10, 0x10, 0x101, 4, 0, 0},
        {"_iswgraph_l", _iswgraph_l, 0, 0, 0, 0, 0x10, 0x10, 0x101, 4, 0, 0},
    };
    _locale_t Latin1 = _create_locale(LC_CTYPE, ".1252");
    size_t Index;

    ok(Latin1 != NULL, "Latin-1 locale creation failed\n");
    for (Index = 0; Index < _countof(Rows); ++Index)
        RunRow(&Rows[Index], NULL);
    if (Latin1)
    {
        RunRow(&Rows[1], Latin1);
        RunRow(&Rows[4], Latin1);
        _free_locale(Latin1);
    }
}
