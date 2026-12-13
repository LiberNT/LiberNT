/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpNCA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpNCA)
{
    static const struct
    {
        PCSTR Left;
        PCSTR Right;
        int Count;
        int Expected;
    } Cases[] =
    {
        {"CAB", "cab", 3, -1},
        {"cab", "CAB", 3, 1},
        {"pack", "packet", 4, 0},
        {"pack", "packet", 5, -1},
        {"packet", "pack", 5, 1},
        {"id1", "id2", 2, 0},
        {"id1", "id2", 3, -1},
        {"b", "a", 1, 1},
        {"-a", "_a", 2, -1},
        {"", "", 1, 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpNCA(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
