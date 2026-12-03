/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrSpnW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrSpnW)
{
    static const struct
    {
        PCWSTR Text;
        PCWSTR Set;
        int Expected;
    } Cases[] =
    {
        {L"abc", L"abc", 3},
        {L"cbaX", L"abc", 3},
        {L"aaaX", L"a", 3},
        {L"abac", L"ab", 3},
        {L"abc", L"A", 0},
        {L"abc", L"", 0},
        {L"", L"a", 0},
        {L"", L"", 0},
        {L"978.txt", L"0123456789", 3},
        {L"\x03a9" L"x", L"\x03a9", 1},
        {L"ab\0a", L"ab", 2},
        {L"abz", L"ab\0z", 2},
        {L"a\xd83d\xde00" L"z", L"a\xd83d\xde00", 3},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrSpnW(Cases[Index].Text, Cases[Index].Set);

        ok(Result == Cases[Index].Expected,
           "Case %u: expected length %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
