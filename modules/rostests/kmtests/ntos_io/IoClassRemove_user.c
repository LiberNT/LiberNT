/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the mouse and keyboard class drivers send their port device no disconnect request on
 *              removal and nothing once the removal has been passed down
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winreg.h>
#include <setupapi.h>
#include <newdev.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <strsafe.h>
#include "IoClassRemove.h"

static const GUID MouseClass = {0x4d36e96f, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
static const WCHAR HardwareIds[] = L"ROOT\\KMTESTMOUREMOVE\0";
static const WCHAR KeyboardIds[] = L"KMTESTKBDREMOVE\0";
static const WCHAR ServicesKey[] = L"SYSTEM\\CurrentControlSet\\Services\\";
static PCWSTR ServiceName;
static const PCWSTR Values[] = { L"Loaded", L"Started", L"Removed", L"ConnectBeforeRemove", L"DisconnectBeforeRemove",
                                 L"RequestsAfterRemove" };

static LONG OpenServiceKey(REGSAM Access, HKEY *Key)
{
    WCHAR Path[128];

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s%s", ServicesKey, ServiceName);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access, Key);
}

static DWORD ReadValue(PCWSTR Name)
{
    DWORD Value = MAXDWORD, Size = sizeof(Value), Type = 0;
    HKEY Key;

    if (OpenServiceKey(KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return MAXDWORD;
    if (RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)&Value, &Size) != ERROR_SUCCESS || Type != REG_DWORD)
        Value = MAXDWORD;
    RegCloseKey(Key);
    return Value;
}

static BOOL WaitValue(PCWSTR Name, DWORD Expected, DWORD Timeout)
{
    ULONGLONG Start = GetTickCount64();

    while (ReadValue(Name) != Expected)
    {
        if (GetTickCount64() - Start > Timeout)
            return FALSE;
        Sleep(10);
    }
    return TRUE;
}

static VOID ReleaseFixture(VOID)
{
    WCHAR Path[64];
    ULONGLONG Start;
    HANDLE Handle;
    DWORD Returned;
    BOOL Success;

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"\\\\.\\%s", ServiceName);
    Handle = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "Opening the fixture failed: %lu\n", GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    Start = GetTickCount64();
    while (!(Success = DeviceIoControl(Handle, IOCTL_CLASS_REMOVE_ATTACHED, NULL, 0, NULL, 0, &Returned, NULL)) &&
           GetTickCount64() - Start < 60000)
    {
        Sleep(10);
    }
    ok(Success, "The class driver did not detach from the fixture: %lu\n", GetLastError());
    ok(ReadValue(L"RequestsAfterRemove") == MAXDWORD, "The class driver sent %lu requests after the removal\n",
       ReadValue(L"RequestsAfterRemove"));
    Success = DeviceIoControl(Handle, IOCTL_CLASS_REMOVE_RELEASE, NULL, 0, NULL, 0, &Returned, NULL);
    ok(Success, "Releasing the fixture failed: %lu\n", GetLastError());
    CloseHandle(Handle);
}

static BOOL PrepareFixture(PCWSTR Service, PCWSTR InfName, PWSTR InfPath, DWORD Capacity)
{
    PWSTR Filename;
    DWORD Length;
    HKEY Key;
    ULONG Index;

    ServiceName = Service;
    Length = GetModuleFileNameW(NULL, InfPath, Capacity);
    ok(Length != 0 && Length < Capacity, "Cannot locate kmtest.exe: %lu\n", GetLastError());
    if (!Length || Length >= Capacity)
        return FALSE;
    Filename = wcsrchr(InfPath, L'\\');
    if (!Filename || Filename - InfPath + 2 + wcslen(InfName) > Capacity)
    {
        ok(FALSE, "INF path is too long\n");
        return FALSE;
    }
    wcscpy(Filename + 1, InfName);

    if (OpenServiceKey(KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Values); Index++)
            RegDeleteValueW(Key, Values[Index]);
        RegCloseKey(Key);
    }
    return TRUE;
}

static VOID CheckRemoval(VOID)
{
    ok(ReadValue(L"Removed") == 1, "The fixture was removed %lu times\n", ReadValue(L"Removed"));
    ok(ReadValue(L"ConnectBeforeRemove") == 1, "The class driver connected %lu times\n",
       ReadValue(L"ConnectBeforeRemove"));
    ok(ReadValue(L"DisconnectBeforeRemove") == 0, "The class driver sent %lu disconnect requests\n",
       ReadValue(L"DisconnectBeforeRemove"));
}

START_TEST(IoClassRemove)
{
    HDEVINFO Devices;
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR InfPath[MAX_PATH];
    BOOL Success, Reboot = FALSE, Registered = FALSE, Installed = FALSE;

    if (!PrepareFixture(CLASS_REMOVE_MOUSE, L"kmtest_mouremove.inf", InfPath, RTL_NUMBER_OF(InfPath)))
        return;

    Devices = SetupDiCreateDeviceInfoList(&MouseClass, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return;
    Success = SetupDiCreateDeviceInfoW(Devices, CLASS_REMOVE_MOUSE, &MouseClass, L"Kmtest mouse class removal fixture",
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

    CheckRemoval();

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

static VOID WINAPI CreateCallback(HSWDEVICE Device, HRESULT CreateResult, PVOID Context, PCWSTR InstanceId)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(InstanceId);
    ok(CreateResult == S_OK, "Creating the keyboard failed: 0x%08lx\n", CreateResult);
    SetEvent(Context);
}

static VOID UninstallKeyboard(VOID)
{
    WCHAR DeviceId[] = L"SWD\\" CLASS_REMOVE_KEYBOARD L"\\0";
    DEVINST DevInst;

    if (CM_Locate_DevNodeW(&DevInst, DeviceId, CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS)
        CM_Uninstall_DevNode(DevInst, 0);
}

/* Windows 11 refuses DIF_REMOVE for a keyboard, so its bus takes the device away */
START_TEST(IoKeyboardRemove)
{
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    WCHAR InfPath[MAX_PATH];
    HSWDEVICE Device = NULL;
    BOOL Success, Reboot = FALSE, Started;
    HANDLE Created;
    HRESULT Result;

    if (!PrepareFixture(CLASS_REMOVE_KEYBOARD, L"kmtest_kbdremove.inf", InfPath, RTL_NUMBER_OF(InfPath)))
        return;
    UninstallKeyboard();
    Created = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Created != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (!Created)
        return;

    Info.pszInstanceId = L"0";
    Info.pszzHardwareIds = KeyboardIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesSilentInstall | SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"Kmtest keyboard class removal fixture";
    Result = SwDeviceCreate(CLASS_REMOVE_KEYBOARD, L"HTREE\\ROOT\\0", &Info, 0, NULL, CreateCallback, Created, &Device);
    ok(Result == S_OK, "SwDeviceCreate failed: 0x%08lx\n", Result);
    if (FAILED(Result))
    {
        CloseHandle(Created);
        return;
    }
    ok(WaitForSingleObject(Created, 60000) == WAIT_OBJECT_0, "No creation callback\n");

    Started = WaitValue(L"Started", 1, 5000);
    if (!Started)
    {
        Success = UpdateDriverForPlugAndPlayDevicesW(NULL, KeyboardIds, InfPath,
                                                     INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot);
        ok(Success, "Installing the fixture failed: %lu\n", GetLastError());
        Started = Success && WaitValue(L"Started", 1, 60000);
        ok(Started, "The keyboard did not start\n");
    }

    SwDeviceClose(Device);
    if (Started)
    {
        ok(WaitValue(L"Removed", 1, 60000), "The keyboard was not removed\n");
        CheckRemoval();
        ReleaseFixture();
    }
    UninstallKeyboard();
    CloseHandle(Created);
}
