/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpCA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpCA)
{
    static const struct
    {
        PCSTR Left;
        PCSTR Right;
        int Expected;
    } Cases[] =
    {
        {"AX", "ax", -1},
        {"ax", "AX", 1},
        {"-x", "_x", -1},
        {"_x", "-x", 1},
        {"cab", "cabinet", -1},
        {"cabinet", "cab", 1},
        {"disk2", "disk9", -1},
        {"disk9", "disk2", 1},
        {"alpha", "alpha", 0},
        {"", "", 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpCA(Cases[Index].Left, Cases[Index].Right);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
