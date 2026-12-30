/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the mouse class driver sends its port device no disconnect request on removal and nothing
 *              once the removal has been passed down
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <strsafe.h>
#include "IoClassRemove.h"

static const GUID MouseClass = {0x4d36e96f, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR HardwareIds[] = L"ROOT\\KMTESTMOUREMOVE\0";
static const WCHAR ServiceKey[] = L"SYSTEM\\CurrentControlSet\\Services\\KmtestMouRemove";
static const PCWSTR Values[] = { L"Loaded", L"Started", L"Removed", L"ConnectBeforeRemove", L"DisconnectBeforeRemove",
                                 L"RequestsAfterRemove" };

static DWORD ReadValue(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value), Type = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return MAXDWORD;
    if (RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)&Value, &Size) != ERROR_SUCCESS || Type != REG_DWORD)
        Value = MAXDWORD;
    RegCloseKey(Key);
    return Value;
}

static VOID ReleaseFixture(VOID)
{
    WCHAR Path[64];
    HANDLE Handle;
    DWORD Returned;
    BOOL Success;

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"\\\\.\\%s", CLASS_REMOVE_NAME);
    Handle = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Opening the fixture failed: %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    Success = DeviceIoControl(Handle, IOCTL_CLASS_REMOVE_RELEASE, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Success, "Releasing the fixture failed: %lu\n", GetLastError());
    CloseHandle(Handle);
}

START_TEST(IoClassRemove)
{
    HDEVINFO Devices;
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR InfPath[MAX_PATH];
    PWSTR Filename;
    DWORD Length;
    BOOL Success, Reboot = FALSE, Registered = FALSE, Installed = FALSE;
    HKEY Key;
    ULONG Index;

    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    ok(Length != 0 && Length < RTL_NUMBER_OF(InfPath), "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= RTL_NUMBER_OF(InfPath))
        return;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_mouremove.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "INF path is too long\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_mouremove.inf");

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, ServiceKey, 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Values); Index++)
            RegDeleteValueW(Key, Values[Index]);
        RegCloseKey(Key);
    }

    Devices = SetupDiCreateDeviceInfoList(&MouseClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    Success = SetupDiCreateDeviceInfoW(Devices, CLASS_REMOVE_NAME, &MouseClass, L"Kmtest mouse class removal fixture",
                                       NULL, DICD_GENERATE_ID, &Device);
    ok(Success, "SetupDiCreateDeviceInfo failed: %lu\n", GetLastError());
    if (!Success)
        goto Cleanup;
    Success = SetupDiSetDeviceRegistryPropertyW(Devices, &Device, SPDRP_HARDWAREID, (const BYTE *)HardwareIds,
                                                sizeof(HardwareIds));
    ok(Success, "Setting the hardware ID failed: %lu\n", GetLastError());
    if (!Success)
        goto Cleanup;
    Success = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Devices, &Device);
    ok(Success, "Registering the devnode failed: %lu\n", GetLastError());
    if (!Success)
        goto Cleanup;
    Registered = TRUE;

    Success = UpdateDriverForPlugAndPlayDevicesW(NULL, HardwareIds, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE,
                                                 &Reboot);
    ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
    Installed = (ReadValue(L"Loaded") == 1);
    ok(Installed, "The fixture did not load\n");
    ok(ReadValue(L"Started") == 1, "The device was started %lu times\n", ReadValue(L"Started"));

    Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
    ok(Success, "Removing the devnode failed: %lu\n", GetLastError());
    Registered = !Success;

    ok(ReadValue(L"Removed") == 1, "The fixture was removed %lu times\n", ReadValue(L"Removed"));
    ok(ReadValue(L"ConnectBeforeRemove") == 1, "The class driver connected %lu times\n",
       ReadValue(L"ConnectBeforeRemove"));
    ok(ReadValue(L"DisconnectBeforeRemove") == 0, "The class driver sent %lu disconnect requests\n",
       ReadValue(L"DisconnectBeforeRemove"));
    ok(ReadValue(L"RequestsAfterRemove") == MAXDWORD, "The class driver sent %lu requests after the removal\n",
       ReadValue(L"RequestsAfterRemove"));

Cleanup:
    if (Registered)
    {
        Success = SetupDiCallClassInstaller(DIF_REMOVE, Devices, &Device);
        ok(Success, "Removing the test devnode failed: %lu\n", GetLastError());
    }
    if (Installed)
        ReleaseFixture();
    Success = SetupDiDestroyDeviceInfoList(Devices);
    ok(Success, "SetupDiDestroyDeviceInfoList failed: %lu\n", GetLastError());
}
