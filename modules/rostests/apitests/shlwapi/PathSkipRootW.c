/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathSkipRootW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathSkipRootW)
{
    static const struct
    {
        PCWSTR Input;
        int Offset;
    } Cases[] =
    {
        {L"C:\\notes.txt", 3},
        {L"d:\\work\\notes.txt", 3},
        {L"X:\\folder\\leaf", 3},
        {L"\\\\node\\team\\notes.txt", 12},
        {L"\\\\host\\share\\folder\\leaf", 13},
        {L"relative.txt", -1},
        {L"folder\\relative.txt", -1},
        {L"C:relative.txt", -1},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        PCWSTR Expected = Cases[Index].Offset < 0 ? NULL : Cases[Index].Input + Cases[Index].Offset;
        PCWSTR Result = PathSkipRootW(Cases[Index].Input);

        ok(Result == Expected, "Case %u: expected %p, got %p\n", Index, Expected, Result);
    }
}
