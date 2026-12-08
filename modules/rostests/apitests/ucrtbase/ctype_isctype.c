/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test explicit narrow character-type masks
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <stdio.h>

static void CheckMasks(int C,
                       int Upper,
                       int Lower,
                       int Alpha,
                       int Alnum,
                       int Xdigit,
                       int Space,
                       int Print)
{
    ok((_isctype(C, _UPPER) != 0) == Upper, "%d upper mask\n", C);
    ok((_isctype(C, _LOWER) != 0) == Lower, "%d lower mask\n", C);
    ok((_isctype(C, _ALPHA) != 0) == Alpha, "%d alpha mask\n", C);
    ok((_isctype(C, _ALPHA | _DIGIT) != 0) == Alnum, "%d alnum mask\n", C);
    ok((_isctype(C, _HEX) != 0) == Xdigit, "%d xdigit mask\n", C);
    ok((_isctype(C, _SPACE) != 0) == Space, "%d space mask\n", C);
    ok((_isctype(C, _BLANK | _PUNCT | _ALPHA | _DIGIT) != 0) == Print, "%d print mask\n", C);
}

START_TEST(ctype_isctype)
{
    static const struct
    {
        int C;
        int Upper;
        int Lower;
        int Alpha;
        int Alnum;
        int Xdigit;
        int Space;
        int Print;
    } Cases[] =
    {
        { -2, 0, 0, 0, 0, 0, 0, 0 },
        { EOF, 0, 0, 0, 0, 0, 0, 0 },
        { 0, 0, 0, 0, 0, 0, 0, 0 },
        { '\t', 0, 0, 0, 0, 0, 1, 0 },
        { ' ', 0, 0, 0, 0, 0, 1, 1 },
        { '!', 0, 0, 0, 0, 0, 0, 1 },
        { '0', 0, 0, 0, 1, 1, 0, 1 },
        { '9', 0, 0, 0, 1, 1, 0, 1 },
        { 'A', 1, 0, 1, 1, 1, 0, 1 },
        { 'F', 1, 0, 1, 1, 1, 0, 1 },
        { 'G', 1, 0, 1, 1, 0, 0, 1 },
        { 'Z', 1, 0, 1, 1, 0, 0, 1 },
        { '_', 0, 0, 0, 0, 0, 0, 1 },
        { 'a', 0, 1, 1, 1, 1, 0, 1 },
        { 'f', 0, 1, 1, 1, 1, 0, 1 },
        { 'g', 0, 1, 1, 1, 0, 0, 1 },
        { 'z', 0, 1, 1, 1, 0, 0, 1 },
        { 0x7f, 0, 0, 0, 0, 0, 0, 0 },
        { 0xc4, 0, 0, 0, 0, 0, 0, 0 },
        { 0xe4, 0, 0, 0, 0, 0, 0, 0 },
        { 256, 0, 0, 0, 0, 0, 0, 0 },
        { 300, 0, 0, 0, 0, 0, 0, 0 },
    };

    for (unsigned int i = 0; i < _countof(Cases); ++i)
        CheckMasks(Cases[i].C, Cases[i].Upper, Cases[i].Lower, Cases[i].Alpha,
                   Cases[i].Alnum, Cases[i].Xdigit, Cases[i].Space, Cases[i].Print);

    ok(_isctype('A', 0) == 0, "zero mask accepted A\n");
    ok(_isctype(' ', 0) == 0, "zero mask accepted space\n");
    ok(_isctype(0, 0) == 0, "zero mask accepted NUL\n");
}
