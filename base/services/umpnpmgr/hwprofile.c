/*
 * PROJECT:     LiberNT Plug and Play Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Describes the hardware profiles
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#include <stdlib.h>

/* Profile 0 is the template of new profiles and is not counted */
static
CONFIGRET
FindProfile(
    _In_ HKEY ProfilesKey,
    _In_ DWORD Index,
    _Out_ PDWORD Number)
{
    WCHAR Name[256];
    DWORD Key, Length;
    LONG Error;

    for (Key = 0;; ++Key)
    {
        Length = _countof(Name);
        Error = RegEnumKeyExW(ProfilesKey, Key, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            return CR_NO_MORE_HW_PROFILES;
        if (Error != ERROR_SUCCESS)
            return CR_REGISTRY_ERROR;
        *Number = wcstoul(Name, NULL, 10);
        if (*Number && !Index--)
            return CR_SUCCESS;
    }
}

/* Function 41 */
DWORD
WINAPI
PNP_GetHwProfInfo(
    handle_t hBinding,
    DWORD ulIndex,
    HWPROFILEINFO *pHWProfileInfo,
    DWORD ulProfileInfoSize,
    DWORD ulFlags)
{
    DWORD Number = 0, Size = sizeof(Number);
    CONFIGRET Result = CR_SUCCESS;
    HKEY ConfigKey, ProfilesKey;
    WCHAR Name[16];

    UNREFERENCED_PARAMETER(hBinding);

    if (ulProfileInfoSize == 0)
        return CR_INVALID_DATA;
    if (ulFlags != 0)
        return CR_INVALID_FLAG;
    ZeroMemory(pHWProfileInfo, sizeof(*pHWProfileInfo));

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, REGSTR_PATH_IDCONFIGDB, 0, KEY_QUERY_VALUE, &ConfigKey) != ERROR_SUCCESS)
        return CR_REGISTRY_ERROR;
    if (RegOpenKeyExW(ConfigKey, REGSTR_KEY_KNOWNDOCKINGSTATES, 0, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE, &ProfilesKey) != ERROR_SUCCESS)
    {
        RegCloseKey(ConfigKey);
        return CR_REGISTRY_ERROR;
    }

    if (ulIndex != MAXDWORD)
        Result = FindProfile(ProfilesKey, ulIndex, &Number);
    else if (RegGetValueW(ConfigKey, NULL, REGSTR_VAL_CURRENTCONFIG, RRF_RT_REG_DWORD, NULL, &Number, &Size) != ERROR_SUCCESS)
        Result = CR_REGISTRY_ERROR;
    if (Result == CR_SUCCESS)
    {
        pHWProfileInfo->HWPI_ulHWProfile = Number;
        _swprintf(Name, L"%04lu", Number);
        Size = sizeof(pHWProfileInfo->HWPI_szFriendlyName);
        if (RegGetValueW(ProfilesKey, Name, REGSTR_VAL_FRIENDLYNAME, RRF_RT_REG_SZ, NULL, pHWProfileInfo->HWPI_szFriendlyName, &Size) != ERROR_SUCCESS)
        {
            pHWProfileInfo->HWPI_szFriendlyName[0] = UNICODE_NULL;
            Result = CR_REGISTRY_ERROR;
        }
    }
    RegCloseKey(ProfilesKey);
    RegCloseKey(ConfigKey);
    return Result;
}
