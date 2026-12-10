/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that installing a display class driver starts the device without a restart
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>

static const GUID DisplayClass = {0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR FixtureIds[] = L"ROOT\\KMTESTDISPCLASS\0";

static BOOL LocateInf(PWSTR InfPath, DWORD InfPathLength)
{
    PWSTR Filename;
    DWORD Length;

    Length = GetModuleFileNameW(NULL, InfPath, InfPathLength);
    ok(Length != 0 && Length < InfPathLength, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= InfPathLength)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_dispclass.inf") > InfPathLength)
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_dispclass.inf");
    return TRUE;
}

static BOOL RegisterFixture(HDEVINFO Devices, PSP_DEVINFO_DATA Device, PWSTR Instance, DWORD InstanceLength)
{
    BOOL Success;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestDispClass", &DisplayClass,
                                       L"Kmtest display class install fixture", NULL, DICD_GENERATE_ID, Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, Device, SPDRP_HARDWAREID, (const BYTE *)FixtureIds,
                                                sizeof(FixtureIds));
    ok(Success, "Setting hardware ID failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, Device);
    ok(Success, "Registering the test devnode failed: %lu\n", GetLastError());
    if (!Success)
        return FALSE;
    Success = SetupDiGetDeviceInstanceIdW(Devices, Device, Instance, InstanceLength, NULL);
    ok(Success, "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
    return Success;
}

static VOID CheckStarted(PCWSTR Instance)
{
    DEVINST Device;
    ULONG Status = 0, Problem = 0;
    CONFIGRET Cr;

    Cr = CM_Locate_DevNodeW(&Device, (DEVINSTID_W)Instance, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS)
        return;
    Cr = CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
    ok_eq_ulong(Cr, CR_SUCCESS);
    ok(Status & DN_STARTED, "The display device was not started by its installation: status %lx\n", Status);
    ok(!(Status & DN_HAS_PROBLEM), "The display device has problem %lu\n", Problem);
}

START_TEST(DisplayClassInstall)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    WCHAR InfPath[MAX_PATH];
    HDEVINFO Devices;
    BOOL Reboot = TRUE;
    BOOL Success;

    if (!LocateInf(InfPath, RTL_NUMBER_OF(InfPath)))
        return;

    Devices = SetupDiCreateDeviceInfoList(&DisplayClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    if (RegisterFixture(Devices, &Device, Instance, RTL_NUMBER_OF(Instance)))
    {
        Success = UpdateDriverForPlugAndPlayDevicesW(NULL, FixtureIds, InfPath,
                                                     INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
        ok(Success, "Installing the display class fixture failed: %lu\n", GetLastError());
        ok(!Reboot, "Installing a display class driver asked for a restart\n");
        if (Success)
            CheckStarted(Instance);

        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    }

    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}
