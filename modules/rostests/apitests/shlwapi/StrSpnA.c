/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrSpnA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrSpnA)
{
    static const struct
    {
        PCSTR Text;
        PCSTR Set;
        int Expected;
    } Cases[] =
    {
        {"abc", "abc", 3},
        {"cbaX", "abc", 3},
        {"aaaX", "a", 3},
        {"abac", "ab", 3},
        {"abc", "A", 0},
        {"abc", "", 0},
        {"", "a", 0},
        {"", "", 0},
        {"978.txt", "0123456789", 3},
        {"ABC_def", "ABC_", 4},
        {"ab\0a", "ab", 2},
        {"abz", "ab\0z", 2},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrSpnA(Cases[Index].Text, Cases[Index].Set);

        ok(Result == Cases[Index].Expected,
           "Case %u: expected length %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
