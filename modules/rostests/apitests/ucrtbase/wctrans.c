/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide character transformation descriptors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(wctrans)
{
    static const struct
    {
        const char *property;
        wint_t input;
        wint_t expected;
    } cases[] =
    {
        {"tolower", L'Z', L'z'},
        {"toupper", L'a', L'A'},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wctrans_t descriptor = wctrans(cases[i].property);
        ok(descriptor != 0, "No mapping for %s\n", cases[i].property);
        if (descriptor)
        {
            wint_t output = towctrans(cases[i].input, descriptor);
            ok(output == cases[i].expected, "%s mapped the character to %#x\n", cases[i].property, (unsigned int)output);
            ok(towctrans(L'?', descriptor) == L'?', "%s changed punctuation\n", cases[i].property);
            ok(towctrans(WEOF, descriptor) == WEOF, "%s changed WEOF\n", cases[i].property);
        }
    }
    ok(wctrans("") == 0, "An empty name returned a mapping\n");
    ok(wctrans("unknown-property") == 0, "An unknown name returned a mapping\n");
}
