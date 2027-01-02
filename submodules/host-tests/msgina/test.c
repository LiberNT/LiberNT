/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sign-in screen asks for a password whenever the account has one
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "dll/win32/msgina/logonuser.c"
#include <hostcheck.h>

static HKEY const WinlogonKey = (HKEY)(LONG_PTR)0x1234;
static DWORD AutoAdminLogon;
static PCWSTR DefaultUserName;
static PCWSTR DefaultPassword;
static PCWSTR BlankUsers[4];

LSTATUS WINAPI
RegOpenKeyExW(HKEY Key, PCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    (void)Options;
    (void)Access;
    if (Key != HKEY_LOCAL_MACHINE || wcscmp(SubKey, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"))
        return ERROR_FILE_NOT_FOUND;
    *Result = WinlogonKey;
    return ERROR_SUCCESS;
}

static LONG
ReturnString(PCWSTR Value, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    DWORD Needed;

    if (!Value)
        return ERROR_FILE_NOT_FOUND;
    Needed = (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR));
    *Type = REG_SZ;
    if (*Size < Needed)
    {
        *Size = Needed;
        return ERROR_MORE_DATA;
    }
    memcpy(Data, Value, Needed);
    *Size = Needed;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI
RegQueryValueExW(HKEY Key, PCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    (void)Reserved;
    HOST_CHECK(Key == WinlogonKey);
    if (!wcscmp(Name, L"DefaultUserName"))
        return ReturnString(DefaultUserName, Type, Data, Size);
    if (!wcscmp(Name, L"DefaultPassword"))
        return ReturnString(DefaultPassword, Type, Data, Size);
    return ERROR_FILE_NOT_FOUND;
}

LSTATUS WINAPI
RegCloseKey(HKEY Key)
{
    HOST_CHECK(Key == WinlogonKey);
    return ERROR_SUCCESS;
}

LONG
ReadRegDwordValue(HKEY Key, PCWSTR Name, PDWORD Value)
{
    HOST_CHECK(Key == WinlogonKey);
    if (wcscmp(Name, L"AutoAdminLogon"))
        return ERROR_FILE_NOT_FOUND;
    *Value = AutoAdminLogon;
    return ERROR_SUCCESS;
}

BOOL
IsUserPasswordBlank(PCWSTR UserName)
{
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(BlankUsers) && BlankUsers[Index]; Index++)
    {
        if (!_wcsicmp(BlankUsers[Index], UserName))
            return TRUE;
    }
    return FALSE;
}

static void
Configure(DWORD AutoLogon, PCWSTR User, PCWSTR Password, PCWSTR Blank)
{
    AutoAdminLogon = AutoLogon;
    DefaultUserName = User;
    DefaultPassword = Password;
    memset(BlankUsers, 0, sizeof(BlankUsers));
    BlankUsers[0] = Blank;
}

int
main(void)
{
    Configure(1, L"Administrator", L"", NULL);
    HOST_CHECK(!IsLogonUserPasswordBlank(L"Administrator"));
    HOST_CHECK(!IsLogonUserPasswordBlank(L"administrator"));
    HOST_CHECK(!IsLogonUserPasswordBlank(L"Guest"));

    Configure(1, L"Administrator", L"", L"Administrator");
    HOST_CHECK(IsLogonUserPasswordBlank(L"Administrator"));
    HOST_CHECK(!IsLogonUserPasswordBlank(L"Guest"));

    Configure(1, L"Administrator", L"secret", NULL);
    HOST_CHECK(!IsLogonUserPasswordBlank(L"Administrator"));

    Configure(0, L"Administrator", L"", L"Guest");
    HOST_CHECK(!IsLogonUserPasswordBlank(L"Administrator"));
    HOST_CHECK(IsLogonUserPasswordBlank(L"Guest"));

    Configure(1, NULL, NULL, NULL);
    HOST_CHECK(!IsLogonUserPasswordBlank(L"Administrator"));

    return HOST_CHECK_DONE();
}
