/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check single wide character conversion with wctob
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <wchar.h>

START_TEST(wctob)
{
    static const struct
    {
        wint_t character;
        int expected;
    } cases[] =
    {
        {L'A', 'A'},
        {L'\n', '\n'},
        {L'\0', '\0'},
        {WEOF, EOF},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int result = wctob(cases[i].character);
        ok(result == cases[i].expected, "Case %u returned %d\n", i, result);
    }
}
