/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The devices whose driver came from a published INF
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setupapi_private.h"

static BOOL
DriverKeyRecordsInf(
    _In_ HKEY DriverKey,
    _In_ PCWSTR InfFileName)
{
    WCHAR InfPath[MAX_PATH];
    DWORD Size = sizeof(InfPath) - sizeof(WCHAR), Type;

    if (RegQueryValueExW(DriverKey, REGSTR_VAL_INFPATH, NULL, &Type, (LPBYTE)InfPath, &Size) != ERROR_SUCCESS ||
        Type != REG_SZ)
    {
        return FALSE;
    }

    InfPath[Size / sizeof(WCHAR)] = UNICODE_NULL;
    return !_wcsicmp(InfPath, InfFileName);
}

static LSTATUS
RecordInf(
    _In_ HKEY DriverKey,
    _In_ PCWSTR InfFileName)
{
    return RegSetValueExW(DriverKey, REGSTR_VAL_INFPATH, 0, REG_SZ, (const BYTE *)InfFileName,
                          (wcslen(InfFileName) + 1) * sizeof(WCHAR));
}

BOOL
SETUPAPI_IsInfInUse(
    IN PCWSTR InfFileName)
{
    SP_DEVINFO_DATA DeviceInfoData;
    HDEVINFO DeviceInfoSet;
    BOOL InUse = FALSE;
    HKEY DriverKey;
    DWORD Index;

    DeviceInfoSet = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (DeviceInfoSet == INVALID_HANDLE_VALUE)
        return FALSE;

    DeviceInfoData.cbSize = sizeof(DeviceInfoData);
    for (Index = 0; !InUse && SetupDiEnumDeviceInfo(DeviceInfoSet, Index, &DeviceInfoData); Index++)
    {
        DriverKey = SetupDiOpenDevRegKey(DeviceInfoSet, &DeviceInfoData, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        if (DriverKey == INVALID_HANDLE_VALUE)
            continue;

        InUse = DriverKeyRecordsInf(DriverKey, InfFileName);
        RegCloseKey(DriverKey);
    }

    SetupDiDestroyDeviceInfoList(DeviceInfoSet);
    return InUse;
}

/*
 * Makes every device of an INF stop recording its name, which another package can get once the INF is deleted.
 * An error leaves the devices already changed as they are; the INF is not to be deleted then.
 */
DWORD
SETUPAPI_DetachInf(
    IN PCWSTR InfFileName)
{
    WCHAR Removed[MAX_PATH];
    SP_DEVINFO_DATA DeviceInfoData;
    HDEVINFO DeviceInfoSet;
    DWORD Error = ERROR_SUCCESS, Index;
    PWSTR Extension;
    HKEY DriverKey;

    if (wcslen(InfFileName) >= ARRAY_SIZE(Removed))
        return ERROR_INVALID_NAME;
    wcscpy(Removed, InfFileName);
    Extension = wcsrchr(Removed, L'.');
    ASSERT(Extension && wcslen(Extension) == wcslen(L".---"));
    wcscpy(Extension, L".---");

    DeviceInfoSet = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (DeviceInfoSet == INVALID_HANDLE_VALUE)
        return GetLastError();

    DeviceInfoData.cbSize = sizeof(DeviceInfoData);
    for (Index = 0;
         Error == ERROR_SUCCESS && SetupDiEnumDeviceInfo(DeviceInfoSet, Index, &DeviceInfoData);
         Index++)
    {
        BOOL Matches;

        DriverKey = SetupDiOpenDevRegKey(DeviceInfoSet, &DeviceInfoData, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
        if (DriverKey == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
            if (Error == ERROR_KEY_DOES_NOT_EXIST)
                Error = ERROR_SUCCESS;
            continue;
        }

        Matches = DriverKeyRecordsInf(DriverKey, InfFileName);
        RegCloseKey(DriverKey);
        if (!Matches)
            continue;

        DriverKey = SetupDiOpenDevRegKey(DeviceInfoSet, &DeviceInfoData, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE | KEY_SET_VALUE);
        if (DriverKey == INVALID_HANDLE_VALUE)
        {
            Error = GetLastError();
            break;
        }

        /* FIXME: The InfPath value of the driver key changes too, only the device property should */
        if (DriverKeyRecordsInf(DriverKey, InfFileName))
            Error = RecordInf(DriverKey, Removed);
        RegCloseKey(DriverKey);
    }

    SetupDiDestroyDeviceInfoList(DeviceInfoSet);
    return Error;
}
