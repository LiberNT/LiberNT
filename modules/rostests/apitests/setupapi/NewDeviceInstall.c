/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a device created from user mode under the root is not offered for installation, and that nothing waits on the user
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <cfgmgr32.h>
#include <regstr.h>

static ULONG
GetConfigFlags(DEVINST Device)
{
    ULONG Flags = 0, Length = sizeof(Flags);

    CM_Get_DevNode_Registry_PropertyW(Device, CM_DRP_CONFIGFLAGS, NULL, &Flags, &Length, 0);
    return Flags;
}

/* Wait until an installation of the device has run, which marks a device without a driver. */
static BOOL
WaitForInstallAttempt(DEVINST Device, DWORD TimeoutMs, ULONG *Status, ULONG *Problem)
{
    DWORD Start = GetTickCount();

    do
    {
        if (CM_Get_DevNode_Status(Status, Problem, Device, 0) == CR_SUCCESS &&
            ((*Status & DN_HAS_PROBLEM) || (GetConfigFlags(Device) & CONFIGFLAG_FAILEDINSTALL)))
        {
            return TRUE;
        }
        Sleep(100);
    } while (GetTickCount() - Start < TimeoutMs);
    return FALSE;
}

static void
TestClassWithoutDriver(DEVINST Root, ULONG Flags)
{
    static const WCHAR HardwareId[] = L"LNT_CLASS_WITHOUT_DRIVER\0";
    static const WCHAR ClassGuid[] = L"{4d36e97d-e325-11ce-bfc1-08002be10318}";
    WCHAR DeviceId[MAX_DEVICE_ID_LEN];
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    ULONG Status = 0, Problem = 0;
    DEVINST Phantom, Device;
    CONFIGRET Result;
    BOOL Attempted;

    wcscpy(DeviceId, (Flags & CONFIGFLAG_REINSTALL) ? L"LNTCLASSREINSTALL" : L"LNTCLASSNODRIVER");
    Result = CM_Create_DevInstW(&Phantom, DeviceId, Root, CM_CREATE_DEVINST_PHANTOM | CM_CREATE_DEVINST_GENERATE_ID);
    ok(Result == CR_SUCCESS, "CM_Create_DevInstW(phantom) failed: cr %lu\n", Result);
    if (Result != CR_SUCCESS)
        return;

    InstanceId[0] = UNICODE_NULL;
    Result = CM_Get_Device_IDW(Phantom, InstanceId, ARRAYSIZE(InstanceId), 0);
    ok(Result == CR_SUCCESS, "CM_Get_Device_IDW failed: cr %lu\n", Result);
    Result = CM_Set_DevNode_Registry_PropertyW(Phantom, CM_DRP_HARDWAREID, HardwareId, sizeof(HardwareId), 0);
    ok(Result == CR_SUCCESS, "CM_Set_DevNode_Registry_PropertyW(hardware ID) failed: cr %lu\n", Result);
    Result = CM_Set_DevNode_Registry_PropertyW(Phantom, CM_DRP_CLASSGUID, ClassGuid, sizeof(ClassGuid), 0);
    ok(Result == CR_SUCCESS, "CM_Set_DevNode_Registry_PropertyW(class) failed: cr %lu\n", Result);
    if (Flags)
    {
        Result = CM_Set_DevNode_Registry_PropertyW(Phantom, CM_DRP_CONFIGFLAGS, &Flags, sizeof(Flags), 0);
        ok(Result == CR_SUCCESS, "CM_Set_DevNode_Registry_PropertyW(flags) failed: cr %lu\n", Result);
    }

    Result = CM_Create_DevInstW(&Device, InstanceId, Root, CM_CREATE_DEVINST_NORMAL);
    ok(Result == CR_SUCCESS, "CM_Create_DevInstW(%ls) failed: cr %lu\n", InstanceId, Result);
    if (Result == CR_SUCCESS)
    {
        Attempted = WaitForInstallAttempt(Device, 10000, &Status, &Problem);
        ok(CMP_WaitNoPendingInstallEvents(5000) == WAIT_OBJECT_0, "%ls: an installation is still pending\n", InstanceId);
        CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
        ok(!(Status & DN_STARTED), "%ls: a device without a driver started, status 0x%lx\n", InstanceId, Status);
        if (Flags & CONFIGFLAG_REINSTALL)
        {
            ok(Attempted, "%ls: a device marked for reinstall reports no problem\n", InstanceId);
            ok((Status & DN_HAS_PROBLEM) && (Problem == CM_PROB_REINSTALL || Problem == CM_PROB_FAILED_INSTALL),
               "%ls: status 0x%lx problem %lu, expected problem %u or %u\n", InstanceId, Status, Problem,
               CM_PROB_REINSTALL, CM_PROB_FAILED_INSTALL);
            ok(GetConfigFlags(Device) & (CONFIGFLAG_REINSTALL | CONFIGFLAG_FAILEDINSTALL),
               "%ls: flags 0x%lx lost the pending reinstall\n", InstanceId, GetConfigFlags(Device));
        }
        trace("%ls: status 0x%lx problem %lu flags 0x%lx\n", InstanceId, Status, Problem, GetConfigFlags(Device));
    }

    Result = CM_Uninstall_DevNode(Phantom, 0);
    ok(Result == CR_SUCCESS, "CM_Uninstall_DevNode failed: cr %lu\n", Result);
}

START_TEST(NewDeviceInstall)
{
    static const WCHAR HardwareId[] = L"LNT_NEW_DEVICE_WITHOUT_DRIVER\0";
    WCHAR DeviceId[MAX_DEVICE_ID_LEN] = L"LNTNODRIVER";
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    DEVINST Root, Phantom, Device;
    ULONG Status = 0, Problem = 0;
    DWORD Start, Elapsed;
    CONFIGRET Result;
    BOOL Attempted;

    Result = CM_Locate_DevNodeW(&Root, NULL, CM_LOCATE_DEVNODE_NORMAL);
    ok(Result == CR_SUCCESS, "CM_Locate_DevNodeW failed: cr %lu\n", Result);
    if (Result != CR_SUCCESS)
        return;

    /* Register the device the way setupapi does: a phantom first, then its hardware ID. */
    Result = CM_Create_DevInstW(&Phantom, DeviceId, Root, CM_CREATE_DEVINST_PHANTOM | CM_CREATE_DEVINST_GENERATE_ID);
    if (Result == CR_ACCESS_DENIED)
    {
        skip("Creating a device needs an administrator\n");
        return;
    }
    ok(Result == CR_SUCCESS, "CM_Create_DevInstW(phantom) failed: cr %lu\n", Result);
    if (Result != CR_SUCCESS)
        return;

    InstanceId[0] = UNICODE_NULL;
    Result = CM_Get_Device_IDW(Phantom, InstanceId, ARRAYSIZE(InstanceId), 0);
    ok(Result == CR_SUCCESS, "CM_Get_Device_IDW failed: cr %lu\n", Result);
    Result = CM_Set_DevNode_Registry_PropertyW(Phantom, CM_DRP_HARDWAREID, HardwareId, sizeof(HardwareId), 0);
    ok(Result == CR_SUCCESS, "CM_Set_DevNode_Registry_PropertyW failed: cr %lu\n", Result);

    /* Making it present is the arrival of a new device. */
    Start = GetTickCount();
    Result = CM_Create_DevInstW(&Device, InstanceId, Root, CM_CREATE_DEVINST_NORMAL);
    ok(Result == CR_SUCCESS, "CM_Create_DevInstW(%ls) failed: cr %lu\n", InstanceId, Result);
    if (Result == CR_SUCCESS)
    {
        /* Windows 11 leaves a device created this way uninstalled, with no install state; nothing may wait on the user */
        Attempted = WaitForInstallAttempt(Device, 10000, &Status, &Problem);
        ok(CMP_WaitNoPendingInstallEvents(5000) == WAIT_OBJECT_0, "An installation is still pending\n");
        Elapsed = GetTickCount() - Start;
        CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
        ok(!(Status & DN_STARTED), "%ls: a device without a driver started, status 0x%lx\n", InstanceId, Status);
        ok(!(GetConfigFlags(Device) & CONFIGFLAG_FAILEDINSTALL), "%ls was offered for installation, flags 0x%lx\n", InstanceId,
           GetConfigFlags(Device));
        trace("MEASURE %ls: attempted %d status 0x%lx problem %lu flags 0x%lx after %lu ms\n",
              InstanceId, Attempted, Status, Problem, GetConfigFlags(Device), Elapsed);
    }

    Result = CM_Uninstall_DevNode(Phantom, 0);
    ok(Result == CR_SUCCESS, "CM_Uninstall_DevNode failed: cr %lu\n", Result);

    TestClassWithoutDriver(Root, 0);
    TestClassWithoutDriver(Root, CONFIGFLAG_REINSTALL);
}
