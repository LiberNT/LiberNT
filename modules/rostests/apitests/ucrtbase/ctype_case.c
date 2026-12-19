/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow character case conversion and ASCII helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>

#undef _tolower
#undef _toupper
#undef __isascii
#undef __toascii

static void CheckConversion(int C, int Lower, int Upper)
{
    errno = 7;
    ok(tolower(C) == Lower, "tolower(%d)\n", C);
    ok(errno == 7, "tolower(%d) errno\n", C);
    errno = 7;
    ok(toupper(C) == Upper, "toupper(%d)\n", C);
    ok(errno == 7, "toupper(%d) errno\n", C);
}

static void CheckRawConversion(int C, int Lower, int Upper)
{
    ok(_tolower(C) == Lower, "_tolower(%d)\n", C);
    ok(_toupper(C) == Upper, "_toupper(%d)\n", C);
}

static void CheckAscii(int C, int IsAscii, int ToAscii)
{
    ok(__isascii(C) == IsAscii, "__isascii(%d)\n", C);
    ok(__toascii(C) == ToAscii, "__toascii(%d)\n", C);
}

START_TEST(ctype_case)
{
    static const struct
    {
        int C;
        int Lower;
        int Upper;
    } Cases[] =
    {
        { EOF, EOF, EOF },
        { -2, -2, -2 },
        { 0, 0, 0 },
        { ' ', ' ', ' ' },
        { '0', '0', '0' },
        { '@', '@', '@' },
        { 'A', 'a', 'A' },
        { 'M', 'm', 'M' },
        { 'Z', 'z', 'Z' },
        { '[', '[', '[' },
        { '`', '`', '`' },
        { 'a', 'a', 'A' },
        { 'm', 'm', 'M' },
        { 'z', 'z', 'Z' },
        { 0x7f, 0x7f, 0x7f },
        { 0xc4, 0xc4, 0xc4 },
        { 0xdf, 0xdf, 0xdf },
        { 0xe4, 0xe4, 0xe4 },
        { 256, 256, 256 },
        { 300, 300, 300 },
    };

    for (unsigned int i = 0; i < _countof(Cases); ++i)
        CheckConversion(Cases[i].C, Cases[i].Lower, Cases[i].Upper);

    CheckRawConversion('A', 97, 33);
    CheckRawConversion('Z', 122, 58);
    CheckRawConversion('a', 129, 65);
    CheckRawConversion('z', 154, 90);
    CheckRawConversion('0', 80, 16);
    CheckRawConversion(EOF, 31, -33);

    CheckAscii(0, 1, 0);
    CheckAscii(0x7f, 1, 0x7f);
    CheckAscii(0x80, 0, 0);
    CheckAscii(0xff, 0, 0x7f);
    CheckAscii(0x100, 0, 0);
    CheckAscii(-1, 0, 0x7f);
}
