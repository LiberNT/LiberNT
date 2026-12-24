/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WNetSetConnection: whether a connected drive comes back at the next sign-in
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#include <uncshare.h>
#include <winreg.h>
#include <winnetwk.h>

#define PROPERTY_PERSISTENT 1 /* the only one Windows 11 accepts */

static WCHAR Local[] = L"Z:", Key[] = L"Network\\?", Root[MAX_PATH];

static VOID
CheckRemembered(int Line, BOOL Expected)
{
    static const WCHAR Provider[] = L"Microsoft Windows Network";
    WCHAR Text[MAX_PATH] = L"";
    DWORD Size = sizeof(Text), Number = 0;
    LONG Error = RegGetValueW(HKEY_CURRENT_USER, Key, L"RemotePath", RRF_RT_REG_SZ, NULL, Text, &Size);

    ok_(__FILE__, Line)(Error == (Expected ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND), "RemotePath: %ld\n", Error);
    if (!Expected || Error != ERROR_SUCCESS)
        return;
    ok_(__FILE__, Line)(!lstrcmpiW(Text, Root), "RemotePath is '%ls'\n", Text);
    Size = sizeof(Text);
    Error = RegGetValueW(HKEY_CURRENT_USER, Key, L"ProviderName", RRF_RT_REG_SZ, NULL, Text, &Size);
    ok_(__FILE__, Line)(Error == ERROR_SUCCESS && !lstrcmpW(Text, Provider), "ProviderName: %ld '%ls'\n", Error, Text);
    Size = sizeof(Number);
    Error = RegGetValueW(HKEY_CURRENT_USER, Key, L"ConnectionType", RRF_RT_REG_DWORD, NULL, &Number, &Size);
    ok_(__FILE__, Line)(Error == ERROR_SUCCESS && Number == RESOURCETYPE_DISK, "ConnectionType: %ld %lu\n", Error, Number);
}

static VOID
CheckSet(int Line, PCWSTR Name, DWORD Property, DWORD Value, DWORD Expected, BOOL Remembered)
{
    DWORD Error = WNetSetConnectionW(Name, Property, &Value);

    ok_(__FILE__, Line)(Error == Expected, "'%ls', %lu, %lu: %lu, expected %lu\n", Name, Property, Value, Error, Expected);
    CheckRemembered(Line, Remembered);
}
#define CHECK_SET(...) CheckSet(__LINE__, __VA_ARGS__)

START_TEST(WNetSetConnection)
{
    WCHAR User[64], Password[64], Name[8];
    NETRESOURCEW Resource = { 0 };
    DWORD Error, On = 1;
    CHAR NameA[] = "z:";

    Local[0] = UncFreeLetter();
    if (Local[0] == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    Key[8] = Local[0];
    NameA[0] = (CHAR)(Local[0] - L'A' + L'a');

    Error = WNetSetConnectionW(NULL, PROPERTY_PERSISTENT, &On);
    ok(Error == ERROR_INVALID_ADDRESS, "no name: %lu\n", Error);
    Error = WNetSetConnectionW(Local, PROPERTY_PERSISTENT, NULL);
    ok(Error == ERROR_INVALID_ADDRESS, "no value: %lu\n", Error);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 1, ERROR_NOT_CONNECTED, FALSE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 0, ERROR_NOT_CONNECTED, FALSE);
    CHECK_SET(L"C:", PROPERTY_PERSISTENT, 1, ERROR_NOT_CONNECTED, FALSE);
    CHECK_SET(L"", PROPERTY_PERSISTENT, 1, ERROR_BAD_DEVICE, FALSE);

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!GetEnvironmentVariableW(L"LNT_SMB_USER", User, _countof(User)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password)))
    {
        skip("Set LNT_SMB_USER and LNT_SMB_PASSWORD to an account of the server\n");
        return;
    }
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Local;
    Resource.lpRemoteName = Root;
    Error = WNetAddConnection2W(&Resource, Password, User, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W: %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    CheckRemembered(__LINE__, FALSE);

    CHECK_SET(Local, PROPERTY_PERSISTENT, 1, NO_ERROR, TRUE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 1, NO_ERROR, TRUE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 0, NO_ERROR, FALSE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 0, NO_ERROR, FALSE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 0x80000002, NO_ERROR, TRUE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 0, NO_ERROR, FALSE);
    CHECK_SET(Local, 0, 1, ERROR_INVALID_PARAMETER, FALSE);
    CHECK_SET(Local, 2, 1, ERROR_INVALID_PARAMETER, FALSE);
    CHECK_SET(Root, PROPERTY_PERSISTENT, 1, ERROR_BAD_DEVICE, FALSE);
    Name[0] = Local[0];
    Name[1] = 0;
    CHECK_SET(Name, PROPERTY_PERSISTENT, 1, ERROR_BAD_DEVICE, FALSE);
    lstrcpyW(Name, Local);
    lstrcatW(Name, L"\\");
    CHECK_SET(Name, PROPERTY_PERSISTENT, 1, ERROR_BAD_DEVICE, FALSE);

    Error = WNetSetConnectionA(NameA, PROPERTY_PERSISTENT, &On);
    ok(Error == NO_ERROR, "ANSI: %lu\n", Error);
    CheckRemembered(__LINE__, TRUE);

    Error = WNetCancelConnection2W(Local, 0, TRUE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W: %lu\n", Error);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 1, NO_ERROR, TRUE);
    CHECK_SET(Local, PROPERTY_PERSISTENT, 0, NO_ERROR, TRUE);
    Error = WNetCancelConnection2W(Local, CONNECT_UPDATE_PROFILE, TRUE);
    ok(Error == NO_ERROR, "forgotten: %lu\n", Error);
    CheckRemembered(__LINE__, FALSE);
}
