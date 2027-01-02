/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display device of a session that does not own the console is installed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>

START_TEST(DisconnectedDisplay)
{
    static const WCHAR Drivers[] = L"TSDDD\0";
    WCHAR Data[32];
    DWORD Type, Size, Value;
    HKEY Key;
    LONG Error;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\TSDDD\\Device0", 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "opening the disconnected display device key failed with %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    RtlFillMemory(Data, sizeof(Data), 0xCC);
    Size = sizeof(Data);
    Error = RegQueryValueExW(Key, L"InstalledDisplayDrivers", NULL, &Type, (PBYTE)Data, &Size);
    ok(Error == ERROR_SUCCESS, "InstalledDisplayDrivers: error %ld\n", Error);
    ok(Type == REG_MULTI_SZ, "InstalledDisplayDrivers has type %lu\n", Type);
    ok(Size == sizeof(Drivers), "InstalledDisplayDrivers has %lu bytes\n", Size);
    ok(Size == sizeof(Drivers) && memcmp(Data, Drivers, sizeof(Drivers)) == 0, "InstalledDisplayDrivers is %ls\n", Data);

    Value = 0xCCCCCCCC;
    Size = sizeof(Value);
    Error = RegQueryValueExW(Key, L"VgaCompatible", NULL, &Type, (PBYTE)&Value, &Size);
    ok(Error == ERROR_SUCCESS, "VgaCompatible: error %ld\n", Error);
    ok(Type == REG_DWORD, "VgaCompatible has type %lu\n", Type);
    ok(Size == sizeof(Value), "VgaCompatible has %lu bytes\n", Size);
    ok(Value == 0, "VgaCompatible is %lu\n", Value);

    RegCloseKey(Key);
}
