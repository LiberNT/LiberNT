/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registers the ODBC test driver and a data source for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <sqlucode.h>
#include "driver.h"

#define DRIVER_KEY L"Software\\ODBC\\ODBCINST.INI\\LiberNT wide test"
#define SOURCE_KEY L"Software\\ODBC\\ODBC.INI\\lntwide"
#define SOURCES_KEY L"Software\\ODBC\\ODBC.INI\\ODBC Data Sources"

static LONG
SetText(const WCHAR *Path, const WCHAR *Name, const WCHAR *Text)
{
    LONG Error;
    HKEY Key;

    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    return Error;
}

static DRIVER_CALL *
Register(const WCHAR *File)
{
    GET_DRIVER_CALL GetDriverCall;
    WCHAR Path[MAX_PATH];
    HMODULE Driver;
    LONG Error;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wcscpy(wcsrchr(Path, L'\\') + 1, File);
    Driver = LoadLibraryW(Path);
    GetDriverCall = Driver ? (GET_DRIVER_CALL)GetProcAddress(Driver, "GetDriverCall") : NULL;
    ok(GetDriverCall != NULL, "The test driver is missing, %lu\n", GetLastError());
    if (!GetDriverCall)
        return NULL;
    Error = SetText(DRIVER_KEY, L"Driver", Path);
    ok(Error == ERROR_SUCCESS, "The driver key returned %ld\n", Error);
    Error = SetText(SOURCES_KEY, L"lntwide", L"LiberNT wide test");
    ok(Error == ERROR_SUCCESS, "The source list returned %ld\n", Error);
    Error = SetText(SOURCE_KEY, L"Driver", Path);
    ok(Error == ERROR_SUCCESS, "The source key returned %ld\n", Error);
    return GetDriverCall();
}

DRIVER_CALL *
RegisterDriver(void)
{
    return Register(L"odbc32_widedrv.dll");
}

DRIVER_CALL *
RegisterAnsiDriver(void)
{
    return Register(L"odbc32_ansidrv.dll");
}

void
UnregisterDriver(void)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SOURCES_KEY, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        RegDeleteValueW(Key, L"lntwide");
        RegCloseKey(Key);
    }
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, SOURCE_KEY);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, DRIVER_KEY);
}
