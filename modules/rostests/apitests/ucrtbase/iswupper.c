/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide uppercase and lowercase classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswupper)
{
    static const struct
    {
        wint_t value;
        BOOL upper;
        BOOL lower;
    } cases[] =
    {
        {L'A', TRUE, FALSE},
        {L'Z', TRUE, FALSE},
        {L'a', FALSE, TRUE},
        {L'z', FALSE, TRUE},
        {L'0', FALSE, FALSE},
        {L'[', FALSE, FALSE},
        {L' ', FALSE, FALSE},
        {0xff21, TRUE, FALSE},
        {0xff41, FALSE, TRUE},
        {WEOF, FALSE, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int upper = (iswupper)(cases[i].value);
        int lower = (iswlower)(cases[i].value);
        ok((upper != 0) == cases[i].upper, "Case %u: iswupper returned %#x\n", i, (unsigned int)upper);
        ok((lower != 0) == cases[i].lower, "Case %u: iswlower returned %#x\n", i, (unsigned int)lower);
    }
}
