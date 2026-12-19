/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the dynamic time zone query when TimeZoneKeyName is not a string
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(TimeZoneKeyNameType)
{
    static const WCHAR KeyPath[] = L"SYSTEM\\CurrentControlSet\\Control\\TimeZoneInformation";
    RTL_DYNAMIC_TIME_ZONE_INFORMATION Dynamic;
    BYTE Original[512], Binary[512];
    DWORD OriginalType, OriginalSize = sizeof(Original);
    ULONG Index, Length;
    NTSTATUS Status;
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyPath, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Writing the time zone key needs an administrator\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW returned %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    Error = RegQueryValueExW(Key, L"TimeZoneKeyName", NULL, &OriginalType, Original, &OriginalSize);
    ok(Error == ERROR_SUCCESS, "RegQueryValueExW returned %ld\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        return;
    }

    FillMemory(Binary, sizeof(Binary), 0x41);
    Error = RegSetValueExW(Key, L"TimeZoneKeyName", 0, REG_BINARY, Binary, sizeof(Binary));
    ok(Error == ERROR_SUCCESS, "RegSetValueExW returned %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        FillMemory(&Dynamic, sizeof(Dynamic), 0);
        Status = NtQuerySystemInformation(SystemDynamicTimeZoneInformation, &Dynamic, sizeof(Dynamic), &Length);
        for (Index = 0; Index < RTL_NUMBER_OF(Dynamic.TimeZoneKeyName) && Dynamic.TimeZoneKeyName[Index] != 0x4141; Index++);
        ok(!NT_SUCCESS(Status) || Index == RTL_NUMBER_OF(Dynamic.TimeZoneKeyName),
           "a REG_BINARY TimeZoneKeyName was returned as the key name (status 0x%lx)\n", Status);
    }

    Error = RegSetValueExW(Key, L"TimeZoneKeyName", 0, OriginalType, Original, OriginalSize);
    ok(Error == ERROR_SUCCESS, "restoring TimeZoneKeyName returned %ld\n", Error);
    RegCloseKey(Key);
}
