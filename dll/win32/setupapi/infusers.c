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

/* Returns whether a device, present or not, records the INF; Replacement, when given, takes the place of the name */
static BOOL
FindInfUsers(
    _In_ PCWSTR InfFileName,
    _In_opt_ PCWSTR Replacement)
{
    SP_DEVINFO_DATA DeviceInfoData;
    HDEVINFO DeviceInfoSet;
    BOOL Found = FALSE;
    LSTATUS Error;
    HKEY DriverKey;
    DWORD Index;

    DeviceInfoSet = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (DeviceInfoSet == INVALID_HANDLE_VALUE)
        return FALSE;

    DeviceInfoData.cbSize = sizeof(DeviceInfoData);
    for (Index = 0;
         (Replacement || !Found) && SetupDiEnumDeviceInfo(DeviceInfoSet, Index, &DeviceInfoData);
         Index++)
    {
        DriverKey = SetupDiOpenDevRegKey(DeviceInfoSet, &DeviceInfoData, DICS_FLAG_GLOBAL, 0, DIREG_DRV,
                                         Replacement ? KEY_QUERY_VALUE | KEY_SET_VALUE : KEY_QUERY_VALUE);
        if (DriverKey == INVALID_HANDLE_VALUE)
            continue;

        if (DriverKeyRecordsInf(DriverKey, InfFileName))
        {
            Found = TRUE;
            if (Replacement)
            {
                Error = RegSetValueExW(DriverKey, REGSTR_VAL_INFPATH, 0, REG_SZ, (const BYTE *)Replacement,
                                       (wcslen(Replacement) + 1) * sizeof(WCHAR));
                if (Error != ERROR_SUCCESS)
                    ERR("A device still records the removed %s: %ld\n", debugstr_w(InfFileName), Error);
            }
        }
        RegCloseKey(DriverKey);
    }

    SetupDiDestroyDeviceInfoList(DeviceInfoSet);
    return Found;
}

BOOL
SETUPAPI_IsInfInUse(
    IN PCWSTR InfFileName)
{
    return FindInfUsers(InfFileName, NULL);
}

/* The name of a removed INF can be given to another package, so no device may go on recording it */
VOID
SETUPAPI_ForgetInf(
    IN PCWSTR InfFileName)
{
    WCHAR Replacement[MAX_PATH];
    PWSTR Extension;

    if (wcslen(InfFileName) >= ARRAY_SIZE(Replacement))
        return;

    wcscpy(Replacement, InfFileName);
    Extension = wcsrchr(Replacement, L'.');
    if (!Extension || wcslen(Extension) != wcslen(L".---"))
        return;

    wcscpy(Extension, L".---");
    /* FIXME: The InfPath value of the driver key changes too, only the device property should */
    FindInfUsers(InfFileName, Replacement);
}
