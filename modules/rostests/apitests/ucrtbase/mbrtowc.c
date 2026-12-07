/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover single multibyte-character conversion with mbrtowc
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(mbrtowc)
{
    static const struct
    {
        const char *input;
        size_t capacity;
        size_t consumed;
        wchar_t converted;
    } cases[] =
    {
        {"X", 1, 1, L'X'},
        {"", 1, 0, L'\0'},
        {NULL, 0, 0, L'?'},
    };
    mbstate_t state = {0};

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[] = {L'#', L'?', L'#'};
        size_t result = mbrtowc(storage + 1, cases[i].input, cases[i].capacity, &state);
        ok(result == cases[i].consumed, "Case %u returned %Iu\n", i, result);
        ok(storage[1] == cases[i].converted, "Case %u produced %#x\n", i, storage[1]);
        ok(storage[0] == L'#' && storage[2] == L'#', "Case %u changed the buffer boundary\n", i);
    }
}
