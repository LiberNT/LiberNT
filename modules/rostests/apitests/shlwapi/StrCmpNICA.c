/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpNICA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpNICA)
{
    static const struct
    {
        PCSTR Left;
        PCSTR Right;
        int Count;
        int Expected;
    } Cases[] =
    {
        {"CAB", "cab", 3, 0},
        {"cab", "CAB", 3, 0},
        {"PACK", "packet", 4, 0},
        {"pack", "PACKET", 5, -1},
        {"PACKET", "pack", 5, 1},
        {"Id1", "iD2", 2, 0},
        {"Id1", "iD2", 3, -1},
        {"a", "B", 1, -1},
        {"Z", "b", 1, 1},
        {"", "", 1, 0},
        {"first", "second", 0, 0},
        {"", "A", 1, -1},
        {"a", "", 1, 1},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpNICA(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
