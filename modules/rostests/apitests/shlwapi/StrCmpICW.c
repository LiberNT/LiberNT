/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrCmpICW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrCmpICW)
{
    static const struct
    {
        PCWSTR Left;
        PCWSTR Right;
        int Expected;
    } Cases[] =
    {
        {L"AX", L"ax", 0},
        {L"ax", L"AX", 0},
        {L"Alp", L"ALPHA", -1},
        {L"ALPHA", L"Alp", 1},
        {L"cab", L"cabinet", -1},
        {L"cabinet", L"cab", 1},
        {L"Disk2", L"dISK9", -1},
        {L"Disk9", L"dISK2", 1},
        {L"alpha", L"alpha", 0},
        {L"", L"", 0},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = StrCmpICW(Cases[Index].Left, Cases[Index].Right);

        ok((Result > 0) - (Result < 0) == Cases[Index].Expected,
           "Case %u: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
