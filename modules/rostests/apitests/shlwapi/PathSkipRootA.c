/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathSkipRootA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathSkipRootA)
{
    static const struct
    {
        PCSTR Input;
        int Offset;
    } Cases[] =
    {
        {"C:\\notes.txt", 3},
        {"d:\\work\\notes.txt", 3},
        {"X:\\folder\\leaf", 3},
        {"\\\\node\\team\\notes.txt", 12},
        {"\\\\host\\share\\folder\\leaf", 13},
        {"relative.txt", -1},
        {"folder\\relative.txt", -1},
        {"C:relative.txt", -1},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        PCSTR Expected = Cases[Index].Offset < 0 ? NULL : Cases[Index].Input + Cases[Index].Offset;
        PCSTR Result = PathSkipRootA(Cases[Index].Input);

        ok(Result == Expected, "Case %u: expected %p, got %p\n", Index, Expected, Result);
    }
}
