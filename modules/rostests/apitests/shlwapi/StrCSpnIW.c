/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCSpnIW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCSpnIW)
{
    static const struct
    {
        PCWSTR Text;
        PCWSTR Set;
        int Expected;
    } Cases[] =
    {
        {L"abc", L"A", 0},
        {L"ABC", L"a", 0},
        {L"abc", L"CB", 1},
        {L"baB", L"A", 1},
        {L"aBc", L"CB", 1},
        {L"abc", L"Z", 3},
        {L"abc", L"", 3},
        {L"", L"A", 0},
        {L"", L"", 0},
        {L"file7.TXT", L"x7", 4},
        {L"ab\0z", L"Z", 2},
        {L"abz", L"q\0Z", 3},
        {L"a\xd83d\xde00" L"z", L"Z", 3},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCSpnIW(Cases[Index].Text, Cases[Index].Set);

        ok(Result == Cases[Index].Expected,
           "Case %u: expected index %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
