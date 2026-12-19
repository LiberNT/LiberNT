/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpNCW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpNCW)
{
    static const struct
    {
        PCWSTR Left;
        PCWSTR Right;
        int Count;
        int Expected;
    } Cases[] =
    {
        {L"alpha", L"alphabet", 5, 0},
        {L"alpha", L"alphabet", 6, -1},
        {L"alphabet", L"alpha", 6, 1},
        {L"ABC", L"abc", 3, -1},
        {L"abc", L"ABC", 3, 1},
        {L"ab01", L"ab02", 3, 0},
        {L"ab01", L"ab02", 4, -1},
        {L"a", L"b", 1, -1},
        {L"xyz", L"xyz", 3, 0},
        {L"", L"", 1, 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpNCW(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
