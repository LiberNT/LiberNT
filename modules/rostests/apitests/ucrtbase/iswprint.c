/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide printable and graphical characters
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wctype.h>

START_TEST(iswprint)
{
    static const struct
    {
        wint_t value;
        BOOL printable;
        BOOL graphical;
    } cases[] =
    {
        {L' ', TRUE, FALSE},
        {L'A', TRUE, TRUE},
        {L'0', TRUE, TRUE},
        {L'?', TRUE, TRUE},
        {L'~', TRUE, TRUE},
        {L'\0', FALSE, FALSE},
        {L'\t', FALSE, FALSE},
        {L'\n', FALSE, FALSE},
        {0x1b, FALSE, FALSE},
        {WEOF, FALSE, FALSE},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int printable = (iswprint)(cases[i].value);
        int graphical = (iswgraph)(cases[i].value);
        ok((printable != 0) == cases[i].printable, "Case %u: iswprint returned %#x\n", i, (unsigned int)printable);
        ok((graphical != 0) == cases[i].graphical, "Case %u: iswgraph returned %#x\n", i, (unsigned int)graphical);
    }
}
