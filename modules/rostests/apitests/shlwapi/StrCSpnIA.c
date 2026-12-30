/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCSpnIA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCSpnIA)
{
    static const struct
    {
        PCSTR Text;
        PCSTR Set;
        int Expected;
    } Cases[] =
    {
        {"abc", "A", 0},
        {"ABC", "a", 0},
        {"abc", "CB", 1},
        {"baB", "A", 1},
        {"aBc", "CB", 1},
        {"abc", "Z", 3},
        {"abc", "", 3},
        {"", "A", 0},
        {"", "", 0},
        {"file7.TXT", "x7", 4},
        {"ab\0z", "Z", 2},
        {"abz", "q\0Z", 3},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCSpnIA(Cases[Index].Text, Cases[Index].Set);

        ok(Result == Cases[Index].Expected,
           "Case %u: expected index %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
