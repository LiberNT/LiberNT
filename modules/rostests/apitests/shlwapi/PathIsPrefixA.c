/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathIsPrefixA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathIsPrefixA)
{
    static const struct
    {
        PCSTR Path;
        PCSTR Right;
        BOOL Expected;
    } Cases[] =
    {
        {"C:\\work", "C:\\work\\docs", TRUE},
        {"C:\\work\\docs", "C:\\work", FALSE},
        {"C:\\work", "C:\\work", TRUE},
        {"C:\\", "C:\\work", TRUE},
        {"D:\\", "C:\\work", FALSE},
        {"C:\\data", "C:\\work\\docs", FALSE},
        {"C:\\Work", "c:\\work\\docs", TRUE},
        {"\\\\node\\team", "\\\\node\\team\\docs", TRUE},
        {"\\\\node\\other", "\\\\node\\team\\docs", FALSE},
        {"C:\\a b", "C:\\a b\\notes", TRUE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        BOOL Result = PathIsPrefixA(Cases[Index].Path, Cases[Index].Right);

        ok(!!Result == Cases[Index].Expected,
           "Case %u: expected %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
