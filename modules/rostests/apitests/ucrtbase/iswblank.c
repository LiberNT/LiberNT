/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide character classification with iswblank
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswblank)
{
    static const struct
    {
        wint_t value;
        BOOL blank;
    } cases[] =
    {
        {L' ', TRUE},
        {L'\t', TRUE},
        {L'\v', FALSE},
        {L'\f', FALSE},
        {L'\r', FALSE},
        {L'\n', FALSE},
        {L'A', FALSE},
        {L'\0', FALSE},
        {WEOF, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int result = (iswblank)(cases[i].value);
        ok((result != 0) == cases[i].blank, "Case %u returned %#x\n", i, (unsigned int)result);
    }
}
