/*
 * PROJECT:     LiberNT GINA
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the sign-in screen asks a user for a password
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef MSGINA_LOGONUSER_HOST
#include "msgina.h"
#include <lmcons.h>
#endif

static VOID
LoadBlankDefaultUser(
    _Out_writes_(Count) PWSTR User,
    _In_ DWORD Count)
{
    HKEY Key;
    DWORD Value = 0, Type, Size = 2 * sizeof(WCHAR);
    WCHAR Password[2] = L"";

    User[0] = UNICODE_NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", 0,
                      KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return;
    if (ReadRegDwordValue(Key, L"AutoAdminLogon", &Value) == ERROR_SUCCESS && Value &&
        RegQueryValueExW(Key, L"DefaultPassword", NULL, &Type, (PBYTE)Password, &Size) == ERROR_SUCCESS &&
        Type == REG_SZ && !Password[0])
    {
        Size = (Count - 1) * sizeof(WCHAR);
        if (RegQueryValueExW(Key, L"DefaultUserName", NULL, &Type, (PBYTE)User, &Size) != ERROR_SUCCESS ||
            Type != REG_SZ)
            User[0] = UNICODE_NULL;
    }
    RegCloseKey(Key);
}

BOOL
IsLogonUserPasswordBlank(
    _In_ PCWSTR UserName)
{
    WCHAR Blank[UNLEN + 1];

    LoadBlankDefaultUser(Blank, ARRAYSIZE(Blank));
    return (Blank[0] && !_wcsicmp(UserName, Blank)) || IsUserPasswordBlank(UserName);
}
