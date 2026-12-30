/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathIsFileSpecW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathIsFileSpecW)
{
    static const struct
    {
        PCWSTR Path;
        BOOL Expected;
    } Cases[] =
    {
        {L"readme.txt", TRUE},
        {L"README", TRUE},
        {L"project notes.txt", TRUE},
        {L"file.name.ext", TRUE},
        {L"C:\\readme.txt", FALSE},
        {L"C:readme.txt", FALSE},
        {L"doc\\readme.txt", FALSE},
        {L"\\readme.txt", FALSE},
        {L"\\\\node\\team\\readme.txt", FALSE},
        {L"C:\\", FALSE},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        BOOL Result = PathIsFileSpecW(Cases[Index].Path);

        ok(!!Result == Cases[Index].Expected,
           "Case %u: expected %d, got %d\n", Index, Cases[Index].Expected, Result);
    }
}
