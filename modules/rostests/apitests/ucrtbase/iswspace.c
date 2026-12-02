/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide character classification with iswspace
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswspace)
{
    static const struct
    {
        wint_t value;
        BOOL space;
    } cases[] =
    {
        {L' ', TRUE},
        {L'\t', TRUE},
        {L'\n', TRUE},
        {L'\v', TRUE},
        {L'\f', TRUE},
        {L'\r', TRUE},
        {L'A', FALSE},
        {L'_', FALSE},
        {L'\0', FALSE},
        {0x1b, FALSE},
        {WEOF, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int result = (iswspace)(cases[i].value);
        ok((result != 0) == cases[i].space, "Case %u returned %#x\n", i, (unsigned int)result);
    }
}
