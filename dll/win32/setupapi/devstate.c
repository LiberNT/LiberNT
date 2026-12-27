/*
 * PROJECT:     LiberNT Setup API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Enable, disable and remove a device for every hardware profile
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setupapi_private.h"

static DWORD
StateChangeError(CONFIGRET Result)
{
    switch (Result)
    {
        case CR_NOT_DISABLEABLE: return ERROR_NOT_DISABLEABLE;
        case CR_REMOVE_VETOED:   return ERROR_INVALID_DATA;
        default:                 return GetErrorCodeFromCrCode(Result);
    }
}

BOOL
SETUPAPI_ChangeGlobalState(struct DeviceInfoSet *Set, struct DeviceInfo *Device, DWORD Change)
{
    ULONG Status, Problem;
    CONFIGRET Result;

    if (Change == DICS_DISABLE)
        Result = CM_Disable_DevNode_Ex(Device->dnDevInst, CM_DISABLE_PERSIST, Set->hMachine);
    else
        Result = CM_Enable_DevNode_Ex(Device->dnDevInst, 0, Set->hMachine);
    if (Result != CR_SUCCESS)
    {
        SetLastError(StateChangeError(Result));
        return FALSE;
    }

    if (Change == DICS_ENABLE &&
        CM_Get_DevNode_Status_Ex(&Status, &Problem, Device->dnDevInst, 0, Set->hMachine) == CR_SUCCESS &&
        (Status & DN_NEED_RESTART))
    {
        Device->InstallParams.Flags |= DI_NEEDREBOOT;
    }
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

/***********************************************************************
 *              SetupDiRemoveDevice (SETUPAPI.@)
 */
BOOL WINAPI
SetupDiRemoveDevice(HDEVINFO DeviceInfoSet, PSP_DEVINFO_DATA DeviceInfoData)
{
    struct DeviceInfoSet *Set = (struct DeviceInfoSet *)DeviceInfoSet;
    struct DeviceInfo *Device;
    PLIST_ENTRY ListEntry;
    CONFIGRET cr;
    PNP_VETO_TYPE VetoType;
    WCHAR VetoName[MAX_PATH];
    ULONG Status, Problem;

    if (!Set || DeviceInfoSet == INVALID_HANDLE_VALUE || Set->magic != SETUP_DEVICE_INFO_SET_MAGIC)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (!DeviceInfoData || DeviceInfoData->cbSize != sizeof(*DeviceInfoData) || !DeviceInfoData->Reserved)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Device = (struct DeviceInfo *)DeviceInfoData->Reserved;
    if (Device->set != Set || !Device->dnDevInst)
    {
        SetLastError(ERROR_NO_SUCH_DEVINST);
        return FALSE;
    }
    if (!pSetupIsUserAdmin())
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    if (CM_Get_DevNode_Status_Ex(&Status, &Problem, Device->dnDevInst, 0, Set->hMachine) == CR_SUCCESS &&
        !(Status & DN_DISABLEABLE))
    {
        SetLastError(ERROR_NOT_DISABLEABLE);
        return FALSE;
    }

    cr = CM_Query_And_Remove_SubTree_ExW(Device->dnDevInst, &VetoType, VetoName,
                                       ARRAYSIZE(VetoName), CM_REMOVE_UI_NOT_OK, Set->hMachine);
    if (cr == CR_REMOVE_VETOED)
        Device->InstallParams.Flags |= DI_NEEDREBOOT;
    else if (cr != CR_SUCCESS && cr != CR_NO_SUCH_DEVNODE)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }
    cr = CM_Uninstall_DevNode_Ex(Device->dnDevInst, 0, Set->hMachine);
    if (cr != CR_SUCCESS)
    {
        SetLastError(GetErrorCodeFromCrCode(cr));
        return FALSE;
    }
    for (ListEntry = Device->InterfaceListHead.Flink; ListEntry != &Device->InterfaceListHead; ListEntry = ListEntry->Flink)
        CONTAINING_RECORD(ListEntry, struct DeviceInterface, ListEntry)->Flags |= SPINT_REMOVED;
    Device->dnDevInst = 0;
    DeviceInfoData->DevInst = 0;
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}
