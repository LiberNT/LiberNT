/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record the installation properties of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setupapi_private.h"
#include <devpkey.h>
#include <strsafe.h>

VOID
SETUPAPI_RecordDeviceInstall(HDEVINFO Set, PSP_DEVINFO_DATA Data, struct DriverInfoElement *Driver, PCWSTR Section)
{
    FILETIME Now, First;
    DEVPROPTYPE Type;
    WCHAR Id[2 * MAX_PATH + MAX_DEVICE_ID_LEN + 3];
    DWORD Size;

    GetSystemTimeAsFileTime(&Now);
    if (!SetupDiGetDevicePropertyW(Set, Data, &DEVPKEY_Device_FirstInstallDate, &Type, (BYTE *)&First, sizeof(First), NULL, 0) &&
        GetLastError() == ERROR_NOT_FOUND)
    {
        SetupDiSetDevicePropertyW(Set, Data, &DEVPKEY_Device_FirstInstallDate, DEVPROP_TYPE_FILETIME, (BYTE *)&Now, sizeof(Now), 0);
    }
    SetupDiSetDevicePropertyW(Set, Data, &DEVPKEY_Device_InstallDate, DEVPROP_TYPE_FILETIME, (BYTE *)&Now, sizeof(Now), 0);
    SetupDiSetDevicePropertyW(Set, Data, &DEVPKEY_Device_DriverRank, DEVPROP_TYPE_UINT32, (BYTE *)&Driver->Params.Rank, sizeof(DWORD), 0);
    if (SUCCEEDED(StringCchPrintfW(Id, ARRAYSIZE(Id), L"%s:%s,%s", Driver->InfFileDetails->FileName, Driver->MatchingId, Section)))
    {
        Size = (lstrlenW(Id) + 1) * sizeof(WCHAR);
        SetupDiSetDevicePropertyW(Set, Data, &DEVPKEY_Device_ConfigurationId, DEVPROP_TYPE_STRING, (BYTE *)Id, Size, 0);
    }
}
