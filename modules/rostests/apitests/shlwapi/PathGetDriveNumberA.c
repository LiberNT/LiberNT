/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathGetDriveNumberA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathGetDriveNumberA)
{
    static const struct
    {
        const char *Path;
        int Drive;
    } Cases[] =
    {
        {"B:", 1},
        {"z:child", 25},
        {"m:\\directory\\item", 12},
        {"R\\item", -1},
        {".\\R:\\item", -1},
        {"\\\\host\\share\\item", -1},
        {"\\\\?\\Z:\\item", -1},
        {"\\\\?\\UNC\\host\\share\\item", -1},
        {"1:\\item", -1},
    };

    for (UINT i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        int Drive = PathGetDriveNumberA(Cases[i].Path);
        ok(Drive == Cases[i].Drive, "Case %u returned %d, expected %d\n", i, Drive, Cases[i].Drive);
    }
}
