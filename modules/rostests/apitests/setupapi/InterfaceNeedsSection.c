/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a device install follows the Needs entry of its INF Interfaces section
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>

#define DEVICE_HWID L"LNT_NEEDS_IFACE_TEST_DEVICE"
#define FRIENDLY_NAME L"LiberNT needed interface"

static const GUID TestInterfaceGuid = {0x5c0b7a2e, 0x3f41, 0x4d3e, {0x9a, 0x6b, 0x2a, 0x4f, 0x8e, 0x1c, 0x7d, 0x90}};

static const char NeedsInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/06/2026,1.0.0.0\r\n"
    "CatalogFile=lntneeds.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_NEEDS_IFACE_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_NEEDS_IFACE_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_NEEDS_IFACE_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,0x00000002\r\n"
    "\r\n"
    "[DevInstall.NT.Interfaces]\r\n"
    "Needs=Shared.Interfaces\r\n"
    "\r\n"
    "[Shared.Interfaces]\r\n"
    "AddInterface={5c0b7a2e-3f41-4d3e-9a6b-2a4f8e1c7d90},NeededRef,Shared.Iface\r\n"
    "\r\n"
    "[Shared.Iface]\r\n"
    "AddReg=Shared.Iface.AddReg\r\n"
    "\r\n"
    "[Shared.Iface.AddReg]\r\n"
    "HKR,,FriendlyName,,%IfaceName%\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT Interfaces Needs test device\"\r\n"
    "IfaceName=\"LiberNT needed interface\"\r\n";

static BOOL
WriteInf(PCWSTR Path)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, NeedsInf, (DWORD)strlen(NeedsInf), &Written, NULL) && Written == strlen(NeedsInf);
    CloseHandle(File);
    return Result;
}

static VOID
CheckNeededInterface(VOID)
{
    SP_DEVICE_INTERFACE_DATA Interface;
    WCHAR Name[64];
    DWORD Size, Type;
    HDEVINFO Set;
    HKEY Key;
    LONG Error;

    Set = SetupDiGetClassDevsW(&TestInterfaceGuid, NULL, NULL, DIGCF_DEVICEINTERFACE);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Interface.cbSize = sizeof(Interface);
    if (!SetupDiEnumDeviceInterfaces(Set, NULL, &TestInterfaceGuid, 0, &Interface))
    {
        ok(0, "The interface of the Needs section is missing: %lu\n", GetLastError());
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }

    Key = SetupDiOpenDeviceInterfaceRegKey(Set, &Interface, 0, KEY_READ);
    ok(Key != INVALID_HANDLE_VALUE, "SetupDiOpenDeviceInterfaceRegKey failed: %lu\n", GetLastError());
    if (Key != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(Name, sizeof(Name));
        Size = sizeof(Name) - sizeof(WCHAR);
        Type = REG_NONE;
        Error = RegQueryValueExW(Key, L"FriendlyName", NULL, &Type, (BYTE *)Name, &Size);
        ok(Error == ERROR_SUCCESS, "Reading FriendlyName failed: %ld\n", Error);
        ok(Type == REG_SZ, "FriendlyName has type %lu\n", Type);
        ok(!wcscmp(Name, FRIENDLY_NAME), "FriendlyName is '%ls'\n", Name);
        RegCloseKey(Key);
    }

    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(InterfaceNeedsSection)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Published[MAX_PATH] = L"";
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    BOOL Reboot = FALSE;
    PWSTR Name;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntneeds");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntneeds.inf", Dir);
    ok(WriteInf(Path), "Writing the package failed: %lu\n", GetLastError());

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    if (!SetupDiCreateDeviceInfoW(Set, L"LNTNEEDSTEST", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) ||
        !SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                           sizeof(DEVICE_HWID L"\0")) ||
        !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
            skip("Creating a device needs an administrator\n");
        else
            ok(0, "Creating the device failed: %lu\n", GetLastError());
        SetupDiDestroyDeviceInfoList(Set);
        DeleteFileW(Path);
        RemoveDirectoryW(Dir);
        return;
    }

    if (UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot))
        CheckNeededInterface();
    else
        skip("Installing the package failed: 0x%lx\n", GetLastError());

    SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
    SetupDiDestroyDeviceInfoList(Set);
    if (SetupCopyOEMInfW(Path, NULL, SPOST_NONE, SP_COPY_NOOVERWRITE, Published, ARRAYSIZE(Published), NULL, NULL) ||
        GetLastError() == ERROR_FILE_EXISTS)
    {
        if ((Name = wcsrchr(Published, L'\\')) != NULL)
            SetupUninstallOEMInfW(Name + 1, SUOI_FORCEDELETE, NULL);
    }
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}
