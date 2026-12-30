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

static BOOL
IsTestInf(PCWSTR Path)
{
    CHAR Data[sizeof(DeviceInf)];
    DWORD Length = (DWORD)strlen(DeviceInf), Read = 0;
    HANDLE File;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = ReadFile(File, Data, sizeof(Data), &Read, NULL) && Read == Length && !memcmp(Data, DeviceInf, Length);
    CloseHandle(File);
    return Result;
}

static DWORD
FindPublishedInf(PCWSTR Skip, PWSTR Name)
{
    WCHAR InfDir[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW Entry;
    DWORD Count = 0;
    HANDLE Find;

    Name[0] = UNICODE_NULL;
    if (!GetWindowsDirectoryW(InfDir, ARRAYSIZE(InfDir)))
        return 0;
    lstrcatW(InfDir, L"\\inf");
    wsprintfW(Path, L"%s\\oem*.inf", InfDir);
    Find = FindFirstFileW(Path, &Entry);
    if (Find == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        wsprintfW(Path, L"%s\\%s", InfDir, Entry.cFileName);
        if (!IsTestInf(Path))
            continue;
        Count++;
        if (!Skip || lstrcmpiW(Entry.cFileName, Skip))
            lstrcpynW(Name, Entry.cFileName, MAX_PATH);
    } while (FindNextFileW(Find, &Entry));
    FindClose(Find);
    return Count;
}

static VOID
InstallDevice(HDEVINFO Set, PSP_DEVINFO_DATA Data, PCWSTR Path)
{
    WCHAR Value[32] = L"";
    DWORD Size = sizeof(Value) - sizeof(WCHAR), Type = REG_NONE;
    BOOL Reboot = FALSE;
    LONG Error;
    HKEY Key;

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot),
       "Installing the package failed: 0x%lx\n", GetLastError());
    Key = SetupDiOpenDevRegKey(Set, Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
    ok(Key != INVALID_HANDLE_VALUE, "SetupDiOpenDevRegKey failed: %lu\n", GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        return;
    Error = RegQueryValueExW(Key, L"LntDevice", NULL, &Type, (BYTE *)Value, &Size);
    ok(Error == ERROR_SUCCESS, "Reading LntDevice failed: %ld\n", Error);
    ok(Type == REG_SZ, "LntDevice has type %lu\n", Type);
    ok(!wcscmp(Value, L"device"), "LntDevice is '%ls'\n", Value);
    RegCloseKey(Key);
}

static VOID
TestInstall(HDEVINFO Set, PSP_DEVINFO_DATA Data, PCWSTR Path)
{
    WCHAR Existing[MAX_PATH], Published[MAX_PATH], Left[MAX_PATH];
    DWORD Before, After;

    Before = FindPublishedInf(NULL, Existing);
    InstallDevice(Set, Data, Path);
    ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, Data), "Removing the device failed: %lu\n", GetLastError());

    After = FindPublishedInf(Existing, Published);
    ok(After == (Before ? Before : 1), "%lu published copies, %lu before the install\n", After, Before);
    if (After > Before && Published[0])
        ok(SetupUninstallOEMInfW(Published, 0, NULL), "Removing %ls failed: %lu\n", Published, GetLastError());
    After = FindPublishedInf(NULL, Left);
    ok(After == Before && !lstrcmpiW(Left, Existing), "%lu copies left ('%ls'), %lu before the install ('%ls')\n",
       After, Left, Before, Existing);
}

static BOOL
CreateDevice(HDEVINFO *Set, PSP_DEVINFO_DATA Data)
{
    DWORD Error;

    Data->cbSize = sizeof(*Data);
    *Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    if (*Set == INVALID_HANDLE_VALUE)
    {
        ok(0, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
        return FALSE;
    }
    if (SetupDiCreateDeviceInfoW(*Set, L"LNTINCLCLS", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, Data) &&
        SetupDiSetDeviceRegistryPropertyW(*Set, Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                          sizeof(DEVICE_HWID L"\0")) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, *Set, Data))
    {
        return TRUE;
    }
    Error = GetLastError();
    SetupDiDestroyDeviceInfoList(*Set);
    if (Error == ERROR_ACCESS_DENIED)
        skip("Creating a device needs an administrator\n");
    else
        ok(0, "Creating the device failed: %lu\n", Error);
    return FALSE;
}

static VOID
TestNewPackage(PCWSTR Path)
{
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;

    if (!CreateDevice(&Set, &Data))
        return;
    TestInstall(Set, &Data, Path);
    SetupDiDestroyDeviceInfoList(Set);
}

static VOID
TestExistingPackage(PCWSTR Path)
{
    WCHAR Existing[MAX_PATH];
    SP_DEVINFO_DATA Data;
    BOOL Published = FALSE;
    HDEVINFO Set;

    if (!CreateDevice(&Set, &Data))
        return;
    if (!FindPublishedInf(NULL, Existing))
    {
        Published = SetupCopyOEMInfW(Path, NULL, SPOST_NONE, 0, NULL, 0, NULL, NULL);
        ok(Published, "Publishing the package failed: 0x%lx\n", GetLastError());
        ok(FindPublishedInf(NULL, Existing) == 1, "The package was not published\n");
    }
    TestInstall(Set, &Data, Path);
    if (Published && Existing[0])
        ok(SetupUninstallOEMInfW(Existing, 0, NULL), "Removing %ls failed: %lu\n", Existing, GetLastError());
    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(IncludedClassInstall)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Catalog[MAX_PATH];

    if (!CreateTestDirectory(Dir))
    {
        ok(0, "Creating the test directory failed: %lu\n", GetLastError());
        return;
    }
    wsprintfW(Path, L"%s\\lntinclcls.inf", Dir);
    if (WriteInf(Path))
    {
        CopyCatalog(Dir, Catalog);
        TestNewPackage(Path);
        TestExistingPackage(Path);
        if (Catalog[0])
            DeleteFileW(Catalog);
    }
    else
    {
        ok(0, "Writing the package failed: %lu\n", GetLastError());
    }
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}
