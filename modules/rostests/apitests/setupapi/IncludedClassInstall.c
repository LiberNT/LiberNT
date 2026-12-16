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

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, DeviceInf, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Result;
}

static BOOL
CreateTestDirectory(PWSTR Dir)
{
    WCHAR Temp[MAX_PATH];

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetTempFileNameW(Temp, L"lic", 0, Dir))
        return FALSE;
    if (!DeleteFileW(Dir))
        return FALSE;
    return CreateDirectoryW(Dir, NULL);
}

static VOID
CopyCatalog(PCWSTR Dir, PWSTR Catalog)
{
    WCHAR Source[MAX_PATH];
    PWSTR Name;
    DWORD Length;

    Catalog[0] = UNICODE_NULL;
    Length = GetModuleFileNameW(NULL, Source, ARRAYSIZE(Source));
    if (!Length || Length >= ARRAYSIZE(Source))
        return;
    Name = wcsrchr(Source, L'\\');
    if (!Name)
        return;
    lstrcpynW(Name + 1, L"lntinclcls.cat", (int)(ARRAYSIZE(Source) - (Name + 1 - Source)));
    wsprintfW(Catalog, L"%s\\lntinclcls.cat", Dir);
    if (!CopyFileW(Source, Catalog, TRUE))
        Catalog[0] = UNICODE_NULL;
}

START_TEST(IncludedClassInstall)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Catalog[MAX_PATH], Value[32] = L"", Published[MAX_PATH] = L"";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    DWORD Size, Type;
    BOOL Reboot = FALSE, Registered = FALSE;
    HDEVINFO Set;
    LONG Error;
    HKEY Key;

    if (!CreateTestDirectory(Dir))
    {
        ok(0, "Creating the test directory failed: %lu\n", GetLastError());
        return;
    }
    wsprintfW(Path, L"%s\\lntinclcls.inf", Dir);
    if (!WriteInf(Path))
    {
        ok(0, "Writing the package failed: %lu\n", GetLastError());
        DeleteFileW(Path);
        RemoveDirectoryW(Dir);
        return;
    }
    CopyCatalog(Dir, Catalog);

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE &&
        SetupDiCreateDeviceInfoW(Set, L"LNTINCLCLS", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
        SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                          sizeof(DEVICE_HWID L"\0")))
    {
        Registered = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    }
    if (Registered)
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
            Size = sizeof(Published) - sizeof(WCHAR);
            Type = REG_NONE;
            if (RegQueryValueExW(Key, L"InfPath", NULL, &Type, (BYTE *)Published, &Size) != ERROR_SUCCESS ||
                Type != REG_SZ || _wcsnicmp(Published, L"oem", 3) != 0)
            {
                Published[0] = UNICODE_NULL;
            }
            RegCloseKey(Key);
        }
    }
    else if (GetLastError() == ERROR_ACCESS_DENIED)
    {
        skip("Creating a device needs an administrator\n");
    }
    else
    {
        ok(0, "Creating the device failed: %lu\n", GetLastError());
    }
    if (Registered)
        ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "Removing the device failed: %lu\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Set);

    if (Published[0])
        ok(SetupUninstallOEMInfW(Published, 0, NULL), "Removing %ls failed: %lu\n", Published, GetLastError());
    if (Catalog[0])
        DeleteFileW(Catalog);
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}
