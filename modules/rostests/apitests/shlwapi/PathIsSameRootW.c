/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathIsSameRootW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathIsSameRootW)
{
    static const struct
    {
        PCWSTR Path;
        PCWSTR Right;
        BOOL Expected;
    } Cases[] =
    {
        {L"C:\\work", L"C:\\work\\docs", TRUE},
        {L"C:\\work", L"D:\\work", FALSE},
        {L"C:\\one", L"C:\\two", TRUE},
        {L"C:\\", L"C:\\work", TRUE},
        {L"D:\\", L"C:\\work", FALSE},
        {L"X:\\data", L"X:\\work\\docs", TRUE},
        {L"C:\\Work", L"c:\\work\\docs", TRUE},
        {L"\\\\node\\team\\one", L"\\\\node\\team\\two", TRUE},
        {L"\\\\node\\other\\one", L"\\\\node\\team\\docs", FALSE},
        {L"\\\\node\\team\\one", L"\\\\other\\team\\one", FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        BOOL Result = PathIsSameRootW(Cases[Index].Path, Cases[Index].Right);

        ok(!!Result == Cases[Index].Expected,
           "Case %u: expected %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
