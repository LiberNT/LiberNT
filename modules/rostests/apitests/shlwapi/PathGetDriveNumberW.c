/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathGetDriveNumberW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(PathGetDriveNumberW)
{
    static const struct
    {
        const WCHAR *Path;
        int Drive;
    } Cases[] =
    {
        {L"B:", 1},
        {L"z:child", 25},
        {L"m:\\directory\\item", 12},
        {L"R\\item", -1},
        {L".\\R:\\item", -1},
        {L"\\\\host\\share\\item", -1},
        {L"\\\\?\\Z:\\item", 25},
        {L"\\\\?\\UNC\\host\\share\\item", -1},
        {L"1:\\item", -1},
        {L"\x017d:\\item", -1},
    };

    for (UINT i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        int Drive = PathGetDriveNumberW(Cases[i].Path);
        ok(Drive == Cases[i].Drive, "Case %u returned %d, expected %d\n", i, Drive, Cases[i].Drive);
    }
}
