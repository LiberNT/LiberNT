/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Restart a PCI-to-PCI bridge and check that it and the device behind it keep their resources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static BOOL
HasAllocatedPort(DEVINST Node)
{
    LOG_CONF LogConf;
    RES_DES ResDes;
    BOOL Found = FALSE;

    if (CM_Get_First_Log_Conf(&LogConf, Node, ALLOC_LOG_CONF) != CR_SUCCESS)
        return FALSE;
    if (CM_Get_Next_Res_Des(&ResDes, LogConf, ResType_IO, NULL, 0) == CR_SUCCESS)
    {
        Found = TRUE;
        CM_Free_Res_Des_Handle(ResDes);
    }
    CM_Free_Log_Conf_Handle(LogConf);
    return Found;
}

static BOOL
IsPciBridge(DEVINST Node)
{
    WCHAR Ids[1024];
    ULONG Length = sizeof(Ids);
    PCWSTR Id;

    ZeroMemory(Ids, sizeof(Ids));
    if (CM_Get_DevNode_Registry_PropertyW(Node, CM_DRP_COMPATIBLEIDS, NULL, Ids, &Length, 0) != CR_SUCCESS)
        return FALSE;
    for (Id = Ids; *Id; Id += wcslen(Id) + 1)
    {
        if (!_wcsicmp(Id, L"PCI\\CC_0604"))
            return TRUE;
    }
    return FALSE;
}

static BOOL
FindDeviceBehindBridge(PWSTR ChildId, PWSTR BridgeId, ULONG Length)
{
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    DEVINST Parent;
    ULONG Status, Problem, Index;
    BOOL Found = FALSE;

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Data.cbSize = sizeof(Data);
    for (Index = 0; !Found && SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        if (CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0) != CR_SUCCESS || !(Status & DN_STARTED))
            continue;
        if (CM_Get_Parent(&Parent, Data.DevInst, 0) != CR_SUCCESS || !IsPciBridge(Parent) || !HasAllocatedPort(Parent))
            continue;
        Found = CM_Get_Device_IDW(Data.DevInst, ChildId, Length, 0) == CR_SUCCESS &&
                CM_Get_Device_IDW(Parent, BridgeId, Length, 0) == CR_SUCCESS;
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

START_TEST(PciBridgeRestart)
{
    WCHAR ChildId[MAX_DEVICE_ID_LEN], BridgeId[MAX_DEVICE_ID_LEN];
    SP_PROPCHANGE_PARAMS Params;
    SP_DEVINFO_DATA Data;
    ULONG Status, Problem;
    DEVINST Bridge, Child;
    BOOL ChildPort, Ret;
    HDEVINFO Set;

    if (!FindDeviceBehindBridge(ChildId, BridgeId, RTL_NUMBER_OF(ChildId)))
    {
        skip("No started device behind a PCI-to-PCI bridge with an I/O window\n");
        return;
    }
    ok(CM_Locate_DevNodeW(&Child, ChildId, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "%ls is not present\n", ChildId);
    ChildPort = HasAllocatedPort(Child);

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed with %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    Data.cbSize = sizeof(Data);
    Ret = SetupDiOpenDeviceInfoW(Set, BridgeId, NULL, 0, &Data);
    ok(Ret, "SetupDiOpenDeviceInfoW(%ls) failed with %lu\n", BridgeId, GetLastError());
    if (!Ret)
        goto Done;
    Params.ClassInstallHeader.cbSize = sizeof(Params.ClassInstallHeader);
    Params.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
    Params.StateChange = DICS_PROPCHANGE;
    Params.Scope = DICS_FLAG_GLOBAL;
    Params.HwProfile = 0;
    ok(SetupDiSetClassInstallParamsW(Set, &Data, &Params.ClassInstallHeader, sizeof(Params)),
       "SetupDiSetClassInstallParamsW failed with %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, Set, &Data);
    if (!Ret && GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Restarting a device needs administrator rights\n");
        goto Done;
    }
    ok(Ret, "DIF_PROPERTYCHANGE failed with 0x%lx\n", GetLastError());

    ok(CM_Locate_DevNodeW(&Bridge, BridgeId, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "%ls is not present\n", BridgeId);
    ok(CM_Reenumerate_DevNode(Bridge, CM_REENUMERATE_SYNCHRONOUS) == CR_SUCCESS, "CM_Reenumerate_DevNode failed\n");
    Status = Problem = 0;
    ok(CM_Get_DevNode_Status(&Status, &Problem, Bridge, 0) == CR_SUCCESS, "CM_Get_DevNode_Status failed for the bridge\n");
    ok(Status & DN_STARTED, "the bridge is not started after the restart, status 0x%lx problem %lu\n", Status, Problem);
    ok(HasAllocatedPort(Bridge), "the bridge lost its I/O window in the restart\n");

    ok(CM_Locate_DevNodeW(&Child, ChildId, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS, "%ls is not present after the restart\n", ChildId);
    Status = Problem = 0;
    ok(CM_Get_DevNode_Status(&Status, &Problem, Child, 0) == CR_SUCCESS, "CM_Get_DevNode_Status failed for %ls\n", ChildId);
    ok(Status & DN_STARTED, "%ls is not started after the restart, status 0x%lx problem %lu\n", ChildId, Status, Problem);
    ok(!(Status & DN_HAS_PROBLEM), "%ls has problem %lu after the restart\n", ChildId, Problem);
    ok(HasAllocatedPort(Child) == ChildPort, "%ls had %s I/O range before the restart and %s after\n", ChildId,
       ChildPort ? "an" : "no", ChildPort ? "none" : "one");

Done:
    SetupDiDestroyDeviceInfoList(Set);
}
