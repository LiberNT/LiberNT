/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover ASCII and Unicode decimal classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswdigit)
{
    static const struct
    {
        wint_t value;
        BOOL digit;
    } cases[] =
    {
        {L'0', TRUE},
        {L'9', TRUE},
        {L'/', FALSE},
        {L':', FALSE},
        {L'A', FALSE},
        {L'\0', FALSE},
        {0x0660, TRUE},
        {0x06f9, TRUE},
        {0x0967, TRUE},
        {0xff19, TRUE},
        {WEOF, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int result = (iswdigit)(cases[i].value);
        ok((result != 0) == cases[i].digit, "Case %u returned %#x\n", i, (unsigned int)result);
    }
}
