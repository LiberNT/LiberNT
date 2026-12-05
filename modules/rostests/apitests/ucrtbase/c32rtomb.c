/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check UTF-32 to UTF-8 conversion widths
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <uchar.h>

START_TEST(c32rtomb)
{
    static const struct
    {
        char32_t Input;
        size_t Length;
        unsigned char Output[4];
    } Cases[] =
    {
        {L'A', 1, {'A'}},
        {0x00a2, 2, {0xc2, 0xa2}},
        {0x20ac, 3, {0xe2, 0x82, 0xac}},
        {0x10fffd, 4, {0xf4, 0x8f, 0xbf, 0xbd}},
        {0, 1, {0}},
    };
    mbstate_t State = {0};

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        unsigned char Output[5];
        memset(Output, 0x55, sizeof(Output));
        size_t Length = c32rtomb((char *)Output, Cases[i].Input, &State);
        ok(Length == Cases[i].Length, "Case %u: returned %Iu\n", i, Length);
        ok(memcmp(Output, Cases[i].Output, Cases[i].Length) == 0, "Case %u: unexpected UTF-8 sequence\n", i);
        ok(Output[Cases[i].Length] == 0x55, "Case %u: modified the byte after the UTF-8 sequence\n", i);
    }
}
