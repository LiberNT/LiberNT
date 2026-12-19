/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the input devices the system reads can be stopped on request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>
#include <cfgmgr32.h>
#include <setupapi.h>

static const PCWSTR InputIds[] = { L"USB\\VID_0627&PID_0001", L"USB\\VID_80EE&PID_0021" };

static
BOOL
IsHidInput(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    WCHAR Ids[512], Service[32];
    PCWSTR Id;
    ULONG Index;

    ZeroMemory(Service, sizeof(Service));
    if (!SetupDiGetDeviceRegistryPropertyW(Set, Data, SPDRP_SERVICE, NULL, (BYTE *)Service, sizeof(Service) - sizeof(WCHAR),
                                           NULL) ||
        _wcsicmp(Service, L"HidUsb") != 0)
    {
        return FALSE;
    }
    ZeroMemory(Ids, sizeof(Ids));
    if (!SetupDiGetDeviceRegistryPropertyW(Set, Data, SPDRP_HARDWAREID, NULL, (BYTE *)Ids, sizeof(Ids) - 2 * sizeof(WCHAR),
                                           NULL))
    {
        return FALSE;
    }
    for (Id = Ids; *Id; Id += wcslen(Id) + 1)
    {
        for (Index = 0; Index < ARRAYSIZE(InputIds); Index++)
        {
            if (!_wcsicmp(Id, InputIds[Index]))
                return TRUE;
        }
    }
    return FALSE;
}

static
VOID
TestRemoval(DEVINST DevInst, LPCWSTR InstanceId)
{
    WCHAR VetoName[MAX_PATH];
    PNP_VETO_TYPE VetoType;
    ULONG Status, Problem;
    CONFIGRET cr;

    VetoType = PNP_VetoTypeUnknown;
    VetoName[0] = UNICODE_NULL;
    cr = CM_Query_And_Remove_SubTreeW(DevInst, &VetoType, VetoName, ARRAYSIZE(VetoName),
                                      CM_REMOVE_UI_NOT_OK | CM_REMOVE_NO_RESTART);
    ok(cr == CR_SUCCESS, "Stopping %ls: %lu, veto %d '%ls'\n", InstanceId, cr, VetoType, VetoName);
    if (cr != CR_SUCCESS)
        return;

    cr = CM_Get_DevNode_Status(&Status, &Problem, DevInst, 0);
    ok(cr != CR_SUCCESS || !(Status & DN_STARTED), "%ls still runs: status 0x%lx\n", InstanceId, Status);

    cr = CM_Setup_DevNode(DevInst, CM_SETUP_DEVNODE_READY);
    ok(cr == CR_SUCCESS, "Restarting %ls: %lu\n", InstanceId, cr);
}

START_TEST(InputDeviceRemoval)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    ULONG Status, Problem, Tested = 0;
    HDEVINFO Set;
    DWORD Index;

    Set = SetupDiGetClassDevsW(NULL, L"USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        if (!IsHidInput(Set, &Data) ||
            CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0) != CR_SUCCESS || !(Status & DN_STARTED) ||
            !SetupDiGetDeviceInstanceIdW(Set, &Data, InstanceId, ARRAYSIZE(InstanceId), NULL))
        {
            continue;
        }
        TestRemoval(Data.DevInst, InstanceId);
        Tested++;
    }
    SetupDiDestroyDeviceInfoList(Set);
    if (!Tested)
        skip("No running QEMU or VirtualBox USB input device\n");
}
