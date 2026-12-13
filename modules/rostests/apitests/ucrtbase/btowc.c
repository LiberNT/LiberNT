/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check single byte conversion with btowc
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <wchar.h>

START_TEST(btowc)
{
    static const struct
    {
        int byte;
        wint_t expected;
    } cases[] =
    {
        {'A', L'A'},
        {'\n', L'\n'},
        {'\0', L'\0'},
        {EOF, WEOF},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wint_t result = btowc(cases[i].byte);
        ok(result == cases[i].expected, "Case %u returned %#x\n", i, (unsigned int)result);
    }
}
