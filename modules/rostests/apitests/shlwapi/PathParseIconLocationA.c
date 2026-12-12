/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathParseIconLocationA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>
#include <string.h>

START_TEST(PathParseIconLocationA)
{
    static const struct
    {
        PCSTR Input;
        PCSTR Path;
        int Icon;
    } Cases[] =
    {
        {"icons.dll,0", "icons.dll", 0},
        {"icons.dll,8", "icons.dll", 8},
        {"icons.dll,128", "icons.dll", 128},
        {"icons.dll,-1", "icons.dll", -1},
        {"icons.dll,-31", "icons.dll", -31},
        {"assets\\icons.dll,7", "assets\\icons.dll", 7},
        {"D:\\assets\\icons.dll,12", "D:\\assets\\icons.dll", 12},
        {"D:\\Test Assets\\icons.dll,6", "D:\\Test Assets\\icons.dll", 6},
        {"\"D:\\Test Assets\\icons.dll\",2", "D:\\Test Assets\\icons.dll", 2},
        {"\\\\host\\share\\icons.dll,-5", "\\\\host\\share\\icons.dll", -5},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        CHAR Path[MAX_PATH];
        int Icon;

        lstrcpynA(Path, Cases[Index].Input, ARRAY_SIZE(Path));
        Icon = PathParseIconLocationA(Path);
        ok(Icon == Cases[Index].Icon && strcmp(Path, Cases[Index].Path) == 0,
           "Case %u: expected path %s and index %d, got %s and %d\n",
           Index, Cases[Index].Path, Cases[Index].Icon, Path, Icon);
    }
}
