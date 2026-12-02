/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide alphabetic and alphanumeric characters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswalpha)
{
    static const struct
    {
        wint_t value;
        BOOL letter;
        BOOL alphanumeric;
    } cases[] =
    {
        {L'A', TRUE, TRUE},
        {L'z', TRUE, TRUE},
        {L'0', FALSE, TRUE},
        {L'9', FALSE, TRUE},
        {L'@', FALSE, FALSE},
        {L'[', FALSE, FALSE},
        {L' ', FALSE, FALSE},
        {0x03a9, TRUE, TRUE},
        {0x4e2d, TRUE, TRUE},
        {0x0660, FALSE, TRUE},
        {WEOF, FALSE, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int letter = (iswalpha)(cases[i].value);
        int alphanumeric = (iswalnum)(cases[i].value);
        ok((letter != 0) == cases[i].letter, "Case %u: iswalpha returned %#x\n", i, (unsigned int)letter);
        ok((alphanumeric != 0) == cases[i].alphanumeric, "Case %u: iswalnum returned %#x\n", i, (unsigned int)alphanumeric);
    }
}
