/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCSpnA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCSpnA)
{
    static const struct
    {
        PCSTR Text;
        PCSTR Set;
        int Expected;
    } Cases[] =
    {
        {"abc", "ab", 0},
        {"abc", "xcb", 1},
        {"abc", "A", 3},
        {"abc", "aA", 0},
        {"abc", "z", 3},
        {"abc", "", 3},
        {"", "a", 0},
        {"", "", 0},
        {"red,blue:green", ":,", 3},
        {"folder/name", "/", 6},
        {"ab\0z", "z", 2},
        {"abz", "q\0z", 3},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCSpnA(Cases[Index].Text, Cases[Index].Set);

        ok(Result == Cases[Index].Expected,
           "Case %u: expected index %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
