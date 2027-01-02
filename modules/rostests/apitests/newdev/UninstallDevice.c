/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DiUninstallDevice
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winreg.h>
#include <winuser.h>
#include <initguid.h>
#include <setupapi.h>
#include <devguid.h>
#include <shlobj.h>
#include <newdev.h>

typedef BOOL (WINAPI *PFN_DIUNINSTALLDEVICE)(HWND, HDEVINFO, PSP_DEVINFO_DATA, DWORD, PBOOL);

static PFN_DIUNINSTALLDEVICE pDiUninstallDevice;

static
VOID
CheckFailure(HDEVINFO Set, PSP_DEVINFO_DATA Data, DWORD Flags, DWORD Expected, BOOL ExpectedReboot, ULONG Line)
{
    BOOL Reboot = 7, Ret;

    SetLastError(0xdeadbeef);
    Ret = pDiUninstallDevice(NULL, Set, Data, Flags, &Reboot);
    ok_(__FILE__, Line)(!Ret, "DiUninstallDevice succeeded\n");
    ok_(__FILE__, Line)(GetLastError() == Expected, "error %#lx, expected %#lx\n", GetLastError(), Expected);
    ok_(__FILE__, Line)(Reboot == ExpectedReboot, "reboot %d, expected %d\n", Reboot, ExpectedReboot);
}

static
BOOL
IsPresentInRegistry(PCWSTR InstanceId)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    BOOL Ret;

    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    Ret = SetupDiOpenDeviceInfoW(Set, InstanceId, NULL, 0, &Data);
    SetupDiDestroyDeviceInfoList(Set);
    return Ret;
}

START_TEST(UninstallDevice)
{
    static const WCHAR HardwareId[] = L"ROOT\\LNTNEWDEV_REMOVE\0";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR InstanceId[MAX_PATH];
    BOOL Reboot = 7, Wow64 = FALSE, Ret;
    HDEVINFO Set;

    pDiUninstallDevice = (PFN_DIUNINSTALLDEVICE)GetProcAddress(GetModuleHandleW(L"newdev.dll"), "DiUninstallDevice");
    ok(pDiUninstallDevice != NULL, "DiUninstallDevice is not exported\n");
    if (!pDiUninstallDevice)
        return;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed with %lu\n", GetLastError());

    CheckFailure(Set, &Data, 1, ERROR_INVALID_FLAGS, 7, __LINE__);
    CheckFailure(INVALID_HANDLE_VALUE, &Data, 0, ERROR_INVALID_HANDLE, FALSE, __LINE__);
    CheckFailure(Set, NULL, 0, ERROR_INVALID_PARAMETER, FALSE, __LINE__);

    if (!IsUserAnAdmin())
    {
        skip("Removing a device needs administrator rights\n");
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }

    ok(SetupDiCreateDeviceInfoW(Set, L"LNTNEWDEV_REMOVE", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data),
       "SetupDiCreateDeviceInfoW failed with %lu\n", GetLastError());
    CheckFailure(Set, &Data, 0, ERROR_NO_SUCH_DEVINST, FALSE, __LINE__);

    ok(SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)HardwareId, sizeof(HardwareId)),
       "SPDRP_HARDWAREID failed with %lu\n", GetLastError());
    Ret = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    IsWow64Process(GetCurrentProcess(), &Wow64);
    if (Wow64)
    {
        ok(!Ret && GetLastError() == ERROR_IN_WOW64, "DIF_REGISTERDEVICE returned %d, error %#lx\n", Ret, GetLastError());
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }
    ok(Ret, "DIF_REGISTERDEVICE failed with %lu\n", GetLastError());
    if (Ret)
    {
        ok(SetupDiGetDeviceInstanceIdW(Set, &Data, InstanceId, RTL_NUMBER_OF(InstanceId), NULL),
           "SetupDiGetDeviceInstanceIdW failed with %lu\n", GetLastError());
        ok(IsPresentInRegistry(InstanceId), "%ls was not registered\n", InstanceId);

        SetLastError(0xdeadbeef);
        Ret = pDiUninstallDevice(NULL, Set, &Data, 0, &Reboot);
        ok(Ret, "DiUninstallDevice failed with %#lx\n", GetLastError());
        ok(Reboot == FALSE, "reboot %d\n", Reboot);
        ok(!IsPresentInRegistry(InstanceId), "%ls is still there\n", InstanceId);
        if (IsPresentInRegistry(InstanceId))
            SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
    }

    SetupDiDestroyDeviceInfoList(Set);
}
