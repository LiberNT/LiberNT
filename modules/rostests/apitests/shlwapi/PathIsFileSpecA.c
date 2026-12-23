/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathIsFileSpecA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathIsFileSpecA)
{
    static const struct
    {
        PCSTR Path;
        BOOL Expected;
    } Cases[] =
    {
        {"readme.txt", TRUE},
        {"README", TRUE},
        {"project notes.txt", TRUE},
        {"file.name.ext", TRUE},
        {"C:\\readme.txt", FALSE},
        {"C:readme.txt", FALSE},
        {"doc\\readme.txt", FALSE},
        {"\\readme.txt", FALSE},
        {"\\\\node\\team\\readme.txt", FALSE},
        {"C:\\", FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        BOOL Result = PathIsFileSpecA(Cases[Index].Path);

        ok(!!Result == Cases[Index].Expected,
           "Case %u: expected %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
