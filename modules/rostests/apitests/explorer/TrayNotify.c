/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check access to the notification area settings of the signed-in user.
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

START_TEST(TrayNotifyRegistry)
{
    static const WCHAR KeyName[] = L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\TrayNotify";
    HKEY Key;
    LSTATUS Status;

    if (!GetShellWindow())
    {
        skip("No desktop shell in this session\n");
        return;
    }

    Status = RegOpenKeyExW(HKEY_CURRENT_USER, KeyName, 0, KEY_QUERY_VALUE, &Key);
    ok(Status == ERROR_SUCCESS, "Opening the current user's TrayNotify key returned %ld\n", Status);
    if (Status == ERROR_SUCCESS)
        RegCloseKey(Key);
}
