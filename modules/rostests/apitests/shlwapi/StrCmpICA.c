/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpICA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpICA)
{
    static const struct
    {
        PCSTR Left;
        PCSTR Right;
        int Expected;
    } Cases[] =
    {
        {"AX", "ax", 0},
        {"ax", "AX", 0},
        {"Alp", "ALPHA", -1},
        {"ALPHA", "Alp", 1},
        {"cab", "cabinet", -1},
        {"cabinet", "cab", 1},
        {"Disk2", "dISK9", -1},
        {"Disk9", "dISK2", 1},
        {"alpha", "alpha", 0},
        {"", "", 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpICA(Cases[Index].Left, Cases[Index].Right);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
