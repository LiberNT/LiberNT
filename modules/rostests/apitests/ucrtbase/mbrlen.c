/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check multibyte character length with mbrlen
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(mbrlen)
{
    static const struct
    {
        const char *input;
        size_t available;
        size_t expected;
    } cases[] =
    {
        {"AZ", 1, 1},
        {"AZ", 2, 1},
        {"", 1, 0},
        {NULL, 0, 0},
    };
    mbstate_t state = {0};

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        size_t result = mbrlen(cases[i].input, cases[i].available, &state);
        ok(result == cases[i].expected, "Case %u returned %Iu\n", i, result);
    }
}
