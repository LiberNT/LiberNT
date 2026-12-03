/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpNICW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpNICW)
{
    static const struct
    {
        PCWSTR Left;
        PCWSTR Right;
        int Count;
        int Expected;
    } Cases[] =
    {
        {L"Alpha", L"alphabet", 5, 0},
        {L"ALPHA", L"alphabet", 6, -1},
        {L"ALPHABET", L"alpha", 6, 1},
        {L"ABC", L"abc", 3, 0},
        {L"ABCd", L"abCe", 3, 0},
        {L"ABCd", L"abCe", 4, -1},
        {L"Ab01", L"aB02", 4, -1},
        {L"a", L"B", 1, -1},
        {L"Z", L"b", 1, 1},
        {L"", L"", 1, 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpNICW(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
