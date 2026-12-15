/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a device install ignores the ClassInstall32 section of an included INF
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>

#define DEVICE_HWID L"LNT_INCLUDED_CLASS_TEST_DEVICE"

static const char DeviceInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/15/2026,1.0.0.0\r\n"
    "CatalogFile=lntinclcls.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_INCLUDED_CLASS_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_INCLUDED_CLASS_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_INCLUDED_CLASS_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "Include=winusb.inf\r\n"
    "Needs=WINUSB.NT\r\n"
    "AddReg=Device.AddReg\r\n"
    "\r\n"
    "[Device.AddReg]\r\n"
    "HKR,,LntDevice,,\"device\"\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT included class test device\"\r\n";

static BOOL
WriteInf(PCWSTR Path)
{
    DWORD Length = (DWORD)strlen(DeviceInf), Written = 0;
    HANDLE File;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, DeviceInf, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Result;
}

START_TEST(IncludedClassInstall)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Published[MAX_PATH] = L"", Value[32] = L"";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    DWORD Size, Type;
    BOOL Reboot = FALSE;
    HDEVINFO Set;
    PWSTR Name;
    LONG Error;
    HKEY Key;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntinclcls");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntinclcls.inf", Dir);
    ok(WriteInf(Path), "Writing the package failed: %lu\n", GetLastError());

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE &&
        SetupDiCreateDeviceInfoW(Set, L"LNTINCLCLS", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
        SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                          sizeof(DEVICE_HWID L"\0")) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
    {
        ok(UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot),
           "Installing the package failed: 0x%lx\n", GetLastError());
        Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
        ok(Key != INVALID_HANDLE_VALUE, "SetupDiOpenDevRegKey failed: %lu\n", GetLastError());
        if (Key != INVALID_HANDLE_VALUE)
        {
            Size = sizeof(Value) - sizeof(WCHAR);
            Type = REG_NONE;
            Error = RegQueryValueExW(Key, L"LntDevice", NULL, &Type, (BYTE *)Value, &Size);
            ok(Error == ERROR_SUCCESS, "Reading LntDevice failed: %ld\n", Error);
            ok(Type == REG_SZ, "LntDevice has type %lu\n", Type);
            ok(!wcscmp(Value, L"device"), "LntDevice is '%ls'\n", Value);
            RegCloseKey(Key);
        }
        SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
    }
    else if (GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Creating a device needs an administrator\n");
    }
    else
    {
        ok(0, "Creating the device failed: %lu\n", GetLastError());
    }
    if (Set != INVALID_HANDLE_VALUE)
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
