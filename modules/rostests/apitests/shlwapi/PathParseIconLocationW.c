/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PathParseIconLocationW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>
#include <wchar.h>

START_TEST(PathParseIconLocationW)
{
    static const struct
    {
        PCWSTR Input;
        PCWSTR Path;
        int Index;
    } Cases[] =
    {
        {L"sample.dll,0", L"sample.dll", 0},
        {L"sample.dll,1", L"sample.dll", 1},
        {L"sample.dll,127", L"sample.dll", 127},
        {L"sample.dll,-1", L"sample.dll", -1},
        {L"sample.dll,-42", L"sample.dll", -42},
        {L"icons\\sample.dll,3", L"icons\\sample.dll", 3},
        {L"C:\\icons\\sample.dll,4", L"C:\\icons\\sample.dll", 4},
        {L"C:\\Program Files\\sample.dll,7", L"C:\\Program Files\\sample.dll", 7},
        {L"\"C:\\Program Files\\sample.dll\",4", L"C:\\Program Files\\sample.dll", 4},
        {L"\\\\server\\share\\sample.dll,-5", L"\\\\server\\share\\sample.dll", -5},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        WCHAR Path[MAX_PATH];
        int Icon;

        lstrcpynW(Path, Cases[Index].Input, ARRAY_SIZE(Path));
        Icon = PathParseIconLocationW(Path);
        ok(Icon == Cases[Index].Index && wcscmp(Path, Cases[Index].Path) == 0,
           "Case %u: expected path %s and index %d, got %s and %d\n",
           Index, wine_dbgstr_w(Cases[Index].Path), Cases[Index].Index,
           wine_dbgstr_w(Path), Icon);
    }
}
