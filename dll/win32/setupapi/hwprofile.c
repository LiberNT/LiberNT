/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists the hardware profiles
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "setupapi_private.h"

static BOOL
ListProfiles(PDWORD List, DWORD Size, PDWORD Required, PDWORD Active, CONFIGRET Result, HMACHINE Machine)
{
    HWPROFILEINFO_W Current, Info;
    DWORD Count = 0, Error;

    if (Result == CR_SUCCESS)
        Result = CM_Get_Hardware_Profile_Info_ExW(MAXDWORD, &Current, 0, Machine);
    while (Result == CR_SUCCESS && (Result = CM_Get_Hardware_Profile_Info_ExW(Count, &Info, 0, Machine)) == CR_SUCCESS)
    {
        if (Count < Size)
            List[Count] = Info.HWPI_ulHWProfile;
        if (Active && Info.HWPI_ulHWProfile == Current.HWPI_ulHWProfile)
            *Active = Count;
        ++Count;
    }
    if (Machine)
        CM_Disconnect_Machine(Machine);

    if (Result == CR_REGISTRY_ERROR)
        Error = ERROR_PNP_REGISTRY_ERROR;
    else if (Result != CR_NO_MORE_HW_PROFILES)
        Error = GetErrorCodeFromCrCode(Result);
    else
    {
        *Required = Count;
        Error = Count > Size ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS;
    }
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static BOOL
CheckParameters(PDWORD List, DWORD Size, PDWORD Required, PVOID Reserved)
{
    if (!Reserved && Required && (List || !Size))
        return TRUE;
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

BOOL
WINAPI
SetupDiGetHwProfileListExW(
    _Out_writes_to_(HwProfileListSize, *RequiredSize) PDWORD HwProfileList,
    _In_ DWORD HwProfileListSize,
    _Out_ PDWORD RequiredSize,
    _Out_opt_ PDWORD CurrentlyActiveIndex,
    _In_opt_ PCWSTR MachineName,
    _Reserved_ PVOID Reserved)
{
    HMACHINE Machine = NULL;
    CONFIGRET Result = CR_SUCCESS;

    if (!CheckParameters(HwProfileList, HwProfileListSize, RequiredSize, Reserved))
        return FALSE;
    if (MachineName)
        Result = CM_Connect_MachineW(MachineName, &Machine);
    return ListProfiles(HwProfileList, HwProfileListSize, RequiredSize, CurrentlyActiveIndex, Result, Machine);
}

BOOL
WINAPI
SetupDiGetHwProfileListExA(
    _Out_writes_to_(HwProfileListSize, *RequiredSize) PDWORD HwProfileList,
    _In_ DWORD HwProfileListSize,
    _Out_ PDWORD RequiredSize,
    _Out_opt_ PDWORD CurrentlyActiveIndex,
    _In_opt_ PCSTR MachineName,
    _Reserved_ PVOID Reserved)
{
    HMACHINE Machine = NULL;
    CONFIGRET Result = CR_SUCCESS;

    if (!CheckParameters(HwProfileList, HwProfileListSize, RequiredSize, Reserved))
        return FALSE;
    if (MachineName)
        Result = CM_Connect_MachineA(MachineName, &Machine);
    return ListProfiles(HwProfileList, HwProfileListSize, RequiredSize, CurrentlyActiveIndex, Result, Machine);
}

BOOL
WINAPI
SetupDiGetHwProfileList(
    _Out_writes_to_(HwProfileListSize, *RequiredSize) PDWORD HwProfileList,
    _In_ DWORD HwProfileListSize,
    _Out_ PDWORD RequiredSize,
    _Out_opt_ PDWORD CurrentlyActiveIndex)
{
    return SetupDiGetHwProfileListExW(HwProfileList, HwProfileListSize, RequiredSize, CurrentlyActiveIndex, NULL, NULL);
}
