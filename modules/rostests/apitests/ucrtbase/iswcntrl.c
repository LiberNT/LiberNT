/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide control and punctuation characters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswcntrl)
{
    static const struct
    {
        wint_t value;
        BOOL control;
        BOOL punctuation;
    } cases[] =
    {
        {L'\0', TRUE, FALSE},
        {L'\t', TRUE, FALSE},
        {L'\n', TRUE, FALSE},
        {0x1f, TRUE, FALSE},
        {L' ', FALSE, FALSE},
        {L'!', FALSE, TRUE},
        {L'.', FALSE, TRUE},
        {L'A', FALSE, FALSE},
        {0x7f, TRUE, FALSE},
        {0x2014, FALSE, TRUE},
        {0x3001, FALSE, TRUE},
        {WEOF, FALSE, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int control = (iswcntrl)(cases[i].value);
        int punctuation = (iswpunct)(cases[i].value);
        ok((control != 0) == cases[i].control, "Case %u: iswcntrl returned %#x\n", i, (unsigned int)control);
        ok((punctuation != 0) == cases[i].punctuation, "Case %u: iswpunct returned %#x\n", i, (unsigned int)punctuation);
    }
}
