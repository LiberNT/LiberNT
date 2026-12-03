/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpLogicalW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpLogicalW)
{
    static const struct
    {
        PCWSTR Left;
        PCWSTR Right;
        int Expected;
    } Cases[] =
    {
        {L"file2", L"file10", -1},
        {L"file10", L"file2", 1},
        {L"File10", L"fILE10", 0},
        {L"", L"", 0},
        {L"a", L"aa", -1},
        {L"part2-item4", L"part2-item11", -1},
        {L"part2-item100", L"part2-item99", 1},
        {L"part2-item100", L"part10-item1", -1},
        {L"file9", L"file10", -1},
        {L"file10a", L"file10b", -1},
        {L"2-files", L"10-files", -1},
        {L"100a", L"99a", 1},
        {L"item12", L"item12a", -1},
        {L"ITEM12A", L"item12", 1},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpLogicalW(Cases[Index].Left, Cases[Index].Right);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
