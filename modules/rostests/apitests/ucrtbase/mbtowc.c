/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded conversion with mbtowc
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>

START_TEST(mbtowc)
{
    static const struct
    {
        const char *input;
        wchar_t expected;
        int bytes;
    } cases[] =
    {
        {"Q", L'Q', 1},
        {"\n", L'\n', 1},
        {"", L'\0', 0},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t output = L'#';
        int result = mbtowc(&output, cases[i].input, 1);
        ok(result == cases[i].bytes, "Case %u returned %d\n", i, result);
        ok(output == cases[i].expected, "Case %u stored %#x\n", i, (unsigned int)output);
    }
    int result = mbtowc(NULL, "Q", 1);
    ok(result == 1, "Null destination returned %d\n", result);
    result = mbtowc(NULL, NULL, 0);
    ok(result == 0, "Reset returned %d\n", result);
}
