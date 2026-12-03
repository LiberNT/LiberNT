/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathIsSameRootA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathIsSameRootA)
{
    static const struct
    {
        PCSTR Path;
        PCSTR Right;
        BOOL Expected;
    } Cases[] =
    {
        {"C:\\work", "C:\\work\\docs", TRUE},
        {"C:\\work", "D:\\work", FALSE},
        {"C:\\one", "C:\\two", TRUE},
        {"C:\\", "C:\\work", TRUE},
        {"D:\\", "C:\\work", FALSE},
        {"X:\\data", "X:\\work\\docs", TRUE},
        {"C:\\Work", "c:\\work\\docs", TRUE},
        {"\\\\node\\team\\one", "\\\\node\\team\\two", TRUE},
        {"\\\\node\\other\\one", "\\\\node\\team\\docs", FALSE},
        {"\\\\node\\team\\one", "\\\\other\\team\\one", FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        BOOL Result = PathIsSameRootA(Cases[Index].Path, Cases[Index].Right);

        ok(!!Result == Cases[Index].Expected,
           "Case %u: expected %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
