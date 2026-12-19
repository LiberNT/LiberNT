/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for setting and deleting registry properties of a device node
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <cfgmgr32.h>

START_TEST(CM_Set_DevNode_Registry_Property)
{
    static const WCHAR Description[] = L"A device that loses its description";
    WCHAR DeviceId[MAX_DEVICE_ID_LEN] = L"LNTPROPERTY";
    WCHAR Buffer[64];
    DEVINST Root, Phantom;
    CONFIGRET Result;
    ULONG Size;

    Result = CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL);
    ok(Result == CR_SUCCESS, "CM_Locate_DevNodeW failed: cr %lu\n", Result);
    Result = CM_Create_DevInstW(&Phantom, DeviceId, Root, CM_CREATE_DEVINST_PHANTOM | CM_CREATE_DEVINST_GENERATE_ID);
    ok(Result == CR_SUCCESS, "CM_Create_DevInstW failed: cr %lu\n", Result);
    if (Result != CR_SUCCESS)
        return;

    Result = CM_Set_DevNode_Registry_PropertyW(Phantom, CM_DRP_DEVICEDESC, Description, sizeof(Description), 0);
    ok(Result == CR_SUCCESS, "Setting failed: cr %lu\n", Result);
    Size = sizeof(Buffer);
    Result = CM_Get_DevNode_Registry_PropertyW(Phantom, CM_DRP_DEVICEDESC, NULL, Buffer, &Size, 0);
    ok(Result == CR_SUCCESS, "Reading failed: cr %lu\n", Result);
    ok(Size == sizeof(Description), "Size = %lu\n", Size);

    Result = CM_Set_DevNode_Registry_PropertyW(Phantom, CM_DRP_DEVICEDESC, NULL, 0, 0);
    ok(Result == CR_SUCCESS, "Deleting failed: cr %lu\n", Result);
    Size = sizeof(Buffer);
    Result = CM_Get_DevNode_Registry_PropertyW(Phantom, CM_DRP_DEVICEDESC, NULL, Buffer, &Size, 0);
    ok(Result == CR_NO_SUCH_VALUE, "Reading a deleted property: cr %lu\n", Result);

    Result = CM_Uninstall_DevNode(Phantom, 0);
    ok(Result == CR_SUCCESS, "CM_Uninstall_DevNode failed: cr %lu\n", Result);
}
