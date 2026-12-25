/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a started device is asked for its state before its children, and opens only once it started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <strsafe.h>

static const GUID TestClass = {0x4d36e97d, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR DeviceIds[] = L"ROOT\\KMTESTSTARTSTATE\0";
static const WCHAR ResultsKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestStartState\\Results";

static const struct
{
    PCWSTR Name;
    BOOL Started;
} Phases[] =
{
    { L"Unattached", FALSE }, { L"Attached", FALSE }, { L"Before", FALSE }, { L"Start", FALSE }, { L"After", TRUE },
};

static const struct
{
    PCWSTR Name;
    NTSTATUS Refused;
    NTSTATUS Started;
} Kinds[] =
{
    { L"Function", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Physical", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Data", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Path", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Thread", STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS },
    { L"Interface", STATUS_OBJECT_NAME_NOT_FOUND, STATUS_SUCCESS },
    { L"Control", STATUS_SUCCESS, STATUS_SUCCESS },
    { L"Relative", STATUS_SUCCESS, STATUS_SUCCESS },
    { L"Initializing", STATUS_NO_SUCH_DEVICE, STATUS_NO_SUCH_DEVICE },
};

static DWORD ReadResult(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value), Type = 0;

    if (RegGetValueW(HKEY_LOCAL_MACHINE, ResultsKey, Name, RRF_RT_REG_DWORD, &Type, &Value, &Size) != ERROR_SUCCESS)
        return MAXDWORD;
    return Value;
}

static BOOL LocateInf(PWSTR InfPath, DWORD InfPathLength)
{
    DWORD Length;
    PWSTR Filename;

    Length = GetModuleFileNameW(NULL, InfPath, InfPathLength);
    ok(Length != 0 && Length < InfPathLength, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= InfPathLength)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_startstate.inf") > InfPathLength)
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, L"kmtest_startstate.inf");
    return TRUE;
}

static VOID CheckOrder(PCWSTR Instance)
{
    DEVINST Device;
    ULONG Status = 0, Problem = 0;
    ULONG Phase, Kind;
    WCHAR Name[64];
    NTSTATUS Expected;
    DWORD Result;
    CONFIGRET Cr;

    Cr = CM_Locate_DevNodeW(&Device, (DEVINSTID_W)Instance, CM_LOCATE_DEVNODE_NORMAL);
    ok_eq_ulong(Cr, CR_SUCCESS);
    if (Cr != CR_SUCCESS)
        return;

    Cr = CM_Get_DevNode_Status(&Status, &Problem, Device, 0);
    ok_eq_ulong(Cr, CR_SUCCESS);
    ok(Status & DN_STARTED, "The device is not started: status %lx problem %lu\n", Status, Problem);

    /* A synchronous enumeration completes behind every request queued before it */
    Cr = CM_Reenumerate_DevNode(Device, CM_REENUMERATE_SYNCHRONOUS);
    ok_eq_ulong(Cr, CR_SUCCESS);

    ok_eq_ulong(ReadResult(L"StateFirst"), 1UL);

    /* The PnP manager fails create requests until the start request completes (design guidelines for starting devices) */
    for (Phase = 0; Phase < RTL_NUMBER_OF(Phases); Phase++)
    {
        for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
        {
            StringCbPrintfW(Name, sizeof(Name), L"%s%s", Phases[Phase].Name, Kinds[Kind].Name);
            Result = ReadResult(Name);
            Expected = Phases[Phase].Started ? Kinds[Kind].Started : Kinds[Kind].Refused;
            ok(Result == (DWORD)Expected, "%S is 0x%08lx, expected 0x%08lx\n", Name, Result, Expected);
        }
    }
}

START_TEST(IoStartStateOrder)
{
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Instance[MAX_DEVICE_ID_LEN];
    WCHAR InfPath[MAX_PATH];
    HDEVINFO Devices;
    BOOL Success, Reboot = FALSE;

    if (!LocateInf(InfPath, RTL_NUMBER_OF(InfPath)))
        return;
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, ResultsKey);

    Devices = SetupDiCreateDeviceInfoList(&TestClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;

    Success = SetupDiCreateDeviceInfoW(Devices, L"KmtestStartState", &TestClass, L"Kmtest start state order fixture",
                                       NULL, DICD_GENERATE_ID, &Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (Success)
    {
        Success = SetupDiSetDeviceRegistryPropertyW(Devices, &Device, SPDRP_HARDWAREID, (const BYTE *)DeviceIds,
                                                    sizeof(DeviceIds));
        ok(Success, "Setting hardware ID failed: %lu\n", GetLastError());
    }
    if (Success)
    {
        Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, &Device);
        ok(Success, "Registering the test devnode failed: %lu\n", GetLastError());
    }
    if (Success)
    {
        Success = SetupDiGetDeviceInstanceIdW(Devices, &Device, Instance, RTL_NUMBER_OF(Instance), NULL);
        ok(Success, "SetupDiGetDeviceInstanceId failed: %lu\n", GetLastError());
        if (Success)
        {
            Success = UpdateDriverForPlugAndPlayDevicesW(NULL, DeviceIds, InfPath,
                                                         INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
            ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
            if (Success)
                CheckOrder(Instance);
        }

        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    }

    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}
