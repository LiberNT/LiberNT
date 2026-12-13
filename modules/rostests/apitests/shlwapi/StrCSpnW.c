/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCSpnW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCSpnW)
{
    static const struct
    {
        PCWSTR Text;
        PCWSTR Set;
        int Expected;
    } Cases[] =
    {
        {L"abc", L"ab", 0},
        {L"abc", L"xcb", 1},
        {L"abc", L"A", 3},
        {L"abc", L"aA", 0},
        {L"abc", L"z", 3},
        {L"abc", L"", 3},
        {L"", L"a", 0},
        {L"", L"", 0},
        {L"red,blue:green", L":,", 3},
        {L"ab\x03a9", L"\x03a9", 2},
        {L"ab\0z", L"z", 2},
        {L"abz", L"q\0z", 3},
        {L"a\xd83d\xde00" L"z", L"z", 3},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCSpnW(Cases[Index].Text, Cases[Index].Set);

        ok(Result == Cases[Index].Expected,
           "Case %u: expected index %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
