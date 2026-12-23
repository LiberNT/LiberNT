/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide character classification with wctype
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(wctype)
{
    static const struct
    {
        const char *property;
        wint_t matching;
        wint_t different;
    } cases[] =
    {
        {"alpha", L'Z', L'1'},
        {"digit", L'9', L'A'},
        {"space", L'\n', L'X'},
        {"xdigit", L'F', L'G'},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wctype_t descriptor = wctype(cases[i].property);
        ok(descriptor != 0, "No descriptor for %s\n", cases[i].property);
        if (descriptor)
        {
            ok(iswctype(cases[i].matching, descriptor), "%s rejected its example\n", cases[i].property);
            ok(!iswctype(cases[i].different, descriptor), "%s accepted a different character\n", cases[i].property);
        }
    }
    ok(wctype("") == 0, "An empty property returned a descriptor\n");
    ok(wctype("unknown-property") == 0, "An unknown property returned a descriptor\n");
}
