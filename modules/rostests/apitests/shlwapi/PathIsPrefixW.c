/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathIsPrefixW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathIsPrefixW)
{
    static const struct
    {
        PCWSTR Path;
        PCWSTR Right;
        BOOL Expected;
    } Cases[] =
    {
        {L"C:\\work", L"C:\\work\\docs", TRUE},
        {L"C:\\work\\docs", L"C:\\work", FALSE},
        {L"C:\\work", L"C:\\work", TRUE},
        {L"C:\\", L"C:\\work", TRUE},
        {L"D:\\", L"C:\\work", FALSE},
        {L"C:\\data", L"C:\\work\\docs", FALSE},
        {L"C:\\Work", L"c:\\work\\docs", TRUE},
        {L"\\\\node\\team", L"\\\\node\\team\\docs", TRUE},
        {L"\\\\node\\other", L"\\\\node\\team\\docs", FALSE},
        {L"C:\\a b", L"C:\\a b\\notes", TRUE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        BOOL Result = PathIsPrefixW(Cases[Index].Path, Cases[Index].Right);

        ok(!!Result == Cases[Index].Expected,
           "Case %u: expected %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
