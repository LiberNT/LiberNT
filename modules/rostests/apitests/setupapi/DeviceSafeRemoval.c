/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the devices of a USB stick that Plug and Play marks for safe removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>

static ULONG
GetCapabilities(DEVINST Node)
{
    ULONG Capabilities = 0, Size = sizeof(Capabilities);
    CONFIGRET Result;

    Result = CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_CAPABILITIES, NULL, &Capabilities, &Size, 0);
    ok(Result == CR_SUCCESS, "CM_DRP_CAPABILITIES: cr %lu\n", Result);
    return Capabilities;
}

static int
GetSafeRemovalRequired(DEVINST Node)
{
    DEVPROP_BOOLEAN Required = DEVPROP_FALSE;
    DEVPROPTYPE Type = DEVPROP_TYPE_EMPTY;
    ULONG Size = sizeof(Required);
    CONFIGRET Result;

    Result = CM_Get_DevNode_PropertyW(Node, &DEVPKEY_Device_SafeRemovalRequired, &Type, (PBYTE)&Required, &Size, 0);
    if (Result != CR_SUCCESS)
        return -(int)Result;
    ok(Type == DEVPROP_TYPE_BOOLEAN, "SafeRemovalRequired type 0x%lx\n", Type);
    ok(Size == sizeof(Required), "SafeRemovalRequired size %lu\n", Size);
    return Required != DEVPROP_FALSE;
}

START_TEST(DeviceSafeRemoval)
{
    SP_DEVINFO_DATA Info;
    WCHAR Id[MAX_DEVICE_ID_LEN], VetoName[MAX_PATH];
    DEVINST Device = 0, Disk = 0, Root = 0;
    ULONG Capabilities, Policy = 0, Size, Volumes = 0;
    PNP_VETO_TYPE Veto;
    CONFIGRET Result;
    HDEVINFO Set;
    DWORD Index;
    int Required;

    if (CM_Locate_DevNodeW(&Device, (DEVINSTID_W)L"USB\\VID_46F4&PID_0001\\STICK01", CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    {
        skip("No USB stick with serial number STICK01\n");
        return;
    }

    Capabilities = GetCapabilities(Device);
    ok(Capabilities & CM_DEVCAP_REMOVABLE, "The USB device is not removable: 0x%lx\n", Capabilities);
    ok(Capabilities & CM_DEVCAP_SURPRISEREMOVALOK, "The USB device does not allow surprise removal: 0x%lx\n", Capabilities);
    Required = GetSafeRemovalRequired(Device);
    ok(Required == 0, "The USB device: SafeRemovalRequired %d\n", Required);

    ok(CM_Get_Child(&Disk, Device, 0) == CR_SUCCESS, "The USB device has no disk\n");
    if (!Disk)
        return;
    Capabilities = GetCapabilities(Disk);
    ok(!(Capabilities & CM_DEVCAP_REMOVABLE), "The disk is removable: 0x%lx\n", Capabilities);
    ok(!(Capabilities & CM_DEVCAP_SURPRISEREMOVALOK), "The disk allows surprise removal: 0x%lx\n", Capabilities);
    Size = sizeof(Policy);
    ok(CM_Get_DevNode_Registry_PropertyW(Disk, CM_DRP_REMOVAL_POLICY, NULL, &Policy, &Size, 0) == CR_SUCCESS, "No removal policy\n");
    ok(Policy == CM_REMOVAL_POLICY_EXPECT_SURPRISE_REMOVAL, "The disk's removal policy is %lu\n", Policy);
    Required = GetSafeRemovalRequired(Disk);
    ok(Required == 1, "The disk: SafeRemovalRequired %d\n", Required);

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; ; Index++)
    {
        Info.cbSize = sizeof(Info);
        if (!SetupDiEnumDeviceInfo(Set, Index, &Info))
            break;
        if (CM_Get_Device_IDW(Info.DevInst, Id, ARRAYSIZE(Id), 0) != CR_SUCCESS || _wcsnicmp(Id, L"STORAGE\\", 8))
            continue;
        Volumes++;
        Capabilities = GetCapabilities(Info.DevInst);
        ok(Capabilities & CM_DEVCAP_SURPRISEREMOVALOK, "%ls does not allow surprise removal: 0x%lx\n", Id, Capabilities);
        Required = GetSafeRemovalRequired(Info.DevInst);
        ok(Required == 0, "%ls: SafeRemovalRequired %d\n", Id, Required);
    }
    SetupDiDestroyDeviceInfoList(Set);
    ok(Volumes != 0, "No volume devices\n");

    ok(CM_Get_Device_IDW(Disk, Id, ARRAYSIZE(Id), 0) == CR_SUCCESS, "No disk device ID\n");
    Veto = PNP_VetoTypeUnknown;
    VetoName[0] = 0;
    Result = CM_Request_Device_EjectW(Disk, &Veto, VetoName, ARRAYSIZE(VetoName), 0);
    ok(Result == CR_REMOVE_VETOED, "Ejecting the disk: cr %lu\n", Result);
    ok(Veto == PNP_VetoIllegalDeviceRequest, "Ejecting the disk: veto %d\n", Veto);
    ok(!_wcsicmp(VetoName, Id), "Ejecting the disk: veto name '%ls'\n", VetoName);
    if (Result == CR_SUCCESS)
    {
        ok(CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "CM_Locate_DevNodeW failed\n");
        ok(CM_Reenumerate_DevNode(Root, CM_REENUMERATE_SYNCHRONOUS) == CR_SUCCESS, "CM_Reenumerate_DevNode failed\n");
    }
}
