/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpCW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpCW)
{
    static const struct
    {
        PCWSTR Left;
        PCWSTR Right;
        int Expected;
    } Cases[] =
    {
        {L"AX", L"ax", -1},
        {L"ax", L"AX", 1},
        {L"-x", L"_x", -1},
        {L"_x", L"-x", 1},
        {L"cab", L"cabinet", -1},
        {L"cabinet", L"cab", 1},
        {L"disk2", L"disk9", -1},
        {L"disk9", L"disk2", 1},
        {L"alpha", L"alpha", 0},
        {L"", L"", 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpCW(Cases[Index].Left, Cases[Index].Right);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
