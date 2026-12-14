/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the file name of the 3D Text screen saver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

static
BOOL
SystemFileExists(
    _In_z_ PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    GetSystemDirectoryW(Path, _countof(Path) - 32);
    lstrcatW(Path, L"\\");
    lstrcatW(Path, Name);
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

START_TEST(ScreenSaverNames)
{
    ok(!SystemFileExists(L"3dtext.scr"), "The screen saver has the name of a known malware file\n");

    if (!SystemFileExists(L"scrnsave.scr") && !SystemFileExists(L"logon.scr"))
    {
        skip("This system has no screen savers\n");
        return;
    }

    ok(SystemFileExists(L"ssText3d.scr"), "ssText3d.scr is missing\n");
}
