/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the RAM disk bus announces its interface once it has started
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static const GUID RamdiskBusInterface = { 0x5dc52df0, 0x2f8a, 0x410f, { 0x80, 0xe4, 0x05, 0xf8, 0x10, 0xe7, 0xab, 0x8a } };
static const GUID RamdiskClass = { 0x9d6d66a6, 0x0b0c, 0x4563, { 0x90, 0x77, 0xa0, 0xe9, 0xa7, 0x95, 0x5a, 0xe4 } };

typedef BOOL (WINAPI *UPDATE_DRIVER)(HWND Parent, PCWSTR HardwareId, PCWSTR InfPath, DWORD Flags, PBOOL Reboot);

/* Counts the interfaces; Own says whether the test device has one that is enabled */
static ULONG CountInterfaces(DWORD Flags, DEVINST Device, PBOOL Own)
{
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    SP_DEVINFO_DATA Info = { sizeof(Info) };
    BYTE Buffer[1024];
    HDEVINFO Set;
    ULONG Count;

    *Own = FALSE;
    Set = SetupDiGetClassDevsW(&RamdiskBusInterface, NULL, NULL, DIGCF_DEVICEINTERFACE | Flags);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return 0;
    for (Count = 0; SetupDiEnumDeviceInterfaces(Set, NULL, &RamdiskBusInterface, Count, &Interface); Count++)
    {
        ((PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer)->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (SetupDiGetDeviceInterfaceDetailW(Set, &Interface, (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer, sizeof(Buffer),
                                             NULL, &Info) && Info.DevInst == Device)
        {
            *Own = (Interface.Flags & SPINT_ACTIVE) != 0;
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Count;
}

static BOOL IsRamdiskPresent(VOID)
{
    static const DWORD Properties[] = { SPDRP_HARDWAREID, SPDRP_COMPATIBLEIDS, SPDRP_SERVICE };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Ids[1024];
    BOOL Found = FALSE;
    HDEVINFO Set;
    PCWSTR Id;
    ULONG i, j;

    Set = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return TRUE;
    for (i = 0; !Found && SetupDiEnumDeviceInfo(Set, i, &Device); i++)
    {
        for (j = 0; !Found && j < ARRAYSIZE(Properties); j++)
        {
            ZeroMemory(Ids, sizeof(Ids));
            if (!SetupDiGetDeviceRegistryPropertyW(Set, &Device, Properties[j], NULL, (PBYTE)Ids,
                                                   sizeof(Ids) - 2 * sizeof(WCHAR), NULL))
                continue;
            for (Id = Ids; *Id && !Found; Id += lstrlenW(Id) + 1)
                Found = !lstrcmpiW(Id, L"Ramdisk");
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Found;
}

START_TEST(RamdiskBus)
{
    static const WCHAR HardwareId[] = L"Ramdisk\0";
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    ULONG Status = 0, Problem = 0, Before, After;
    WCHAR Inf[MAX_PATH];
    BOOL Own, Reboot = FALSE, Ret;
    UPDATE_DRIVER UpdateDriver;
    HMODULE Newdev;
    HDEVINFO Set;

    Newdev = LoadLibraryW(L"newdev.dll");
    UpdateDriver = Newdev ? (UPDATE_DRIVER)GetProcAddress(Newdev, "UpdateDriverForPlugAndPlayDevicesW") : NULL;
    ok(UpdateDriver != NULL, "no UpdateDriverForPlugAndPlayDevicesW\n");
    if (!UpdateDriver)
        return;
    if (IsRamdiskPresent())
    {
        skip("the system already has a RAM disk bus\n");
        return;
    }
    GetWindowsDirectoryW(Inf, ARRAYSIZE(Inf));
    lstrcatW(Inf, L"\\inf\\ramdisk.inf");

    Before = CountInterfaces(DIGCF_PRESENT, 0, &Own);
    trace("%lu present interfaces before\n", Before);
    Set = SetupDiCreateDeviceInfoList(&RamdiskClass, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    Ret = SetupDiCreateDeviceInfoW(Set, L"LNTRAMTEST", &RamdiskClass, NULL, NULL, DICD_GENERATE_ID, &Device);
    ok(Ret, "SetupDiCreateDeviceInfoW failed: 0x%lx\n", GetLastError());
    Ret = Ret && SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_HARDWAREID, (const BYTE *)HardwareId, sizeof(HardwareId)) &&
          SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Device);
    ok(Ret, "registering the device failed: 0x%lx\n", GetLastError());
    if (Ret)
    {
        Ret = UpdateDriver(NULL, HardwareId, Inf, 1, &Reboot);
        ok(Ret, "installing the driver failed: 0x%lx\n", GetLastError());
        if (Ret)
        {
            ok(CM_Get_DevNode_Status(&Status, &Problem, Device.DevInst, 0) == CR_SUCCESS && (Status & DN_STARTED) && !Problem,
               "status 0x%lx, problem %lu\n", Status, Problem);
            After = CountInterfaces(DIGCF_PRESENT, Device.DevInst, &Own);
            ok(After == Before + 1, "%lu present interfaces, expected %lu\n", After, Before + 1);
            ok(Own, "the device has no enabled interface\n");
        }

        ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Device), "removing the device failed: 0x%lx\n", GetLastError());
        After = CountInterfaces(DIGCF_PRESENT, Device.DevInst, &Own);
        ok(After == Before, "%lu present interfaces after the removal, expected %lu\n", After, Before);
    }
    SetupDiDestroyDeviceInfoList(Set);
}
