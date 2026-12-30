/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a device install follows the Needs entries of a section it needs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>

#define DEVICE_HWID L"LNT_NESTED_NEEDS_TEST_DEVICE"

static const char DeviceInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/14/2026,1.0.0.0\r\n"
    "CatalogFile=lntnested.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_NESTED_NEEDS_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_NESTED_NEEDS_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_NESTED_NEEDS_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "AddReg=Device.AddReg\r\n"
    "Needs=Middle.NT\r\n"
    "\r\n"
    "[Device.AddReg]\r\n"
    "HKR,,LntDevice,,\"device\"\r\n"
    "\r\n"
    "[Middle.NT]\r\n"
    "Needs=Inner.NT\r\n"
    "AddReg=Middle.AddReg\r\n"
    "\r\n"
    "[Middle.AddReg]\r\n"
    "HKR,,LntMiddle,,\"middle\"\r\n"
    "\r\n"
    "[Inner.NT]\r\n"
    "Needs=Deepest.NT\r\n"
    "AddReg=Inner.AddReg\r\n"
    "\r\n"
    "[Inner.AddReg]\r\n"
    "HKR,,LntInner,,\"inner\"\r\n"
    "\r\n"
    "[Deepest.NT]\r\n"
    "AddReg=Deepest.AddReg\r\n"
    "\r\n"
    "[Deepest.AddReg]\r\n"
    "HKR,,LntDeepest,,\"deepest\"\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT nested needs test device\"\r\n";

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

static VOID
CopySignedCatalog(PCWSTR Dir)
{
    WCHAR Catalog[MAX_PATH], Target[MAX_PATH];
    PWSTR Slash;

    if (!GetModuleFileNameW(NULL, Catalog, ARRAYSIZE(Catalog) - 16))
        return;
    Slash = wcsrchr(Catalog, L'\\');
    if (!Slash)
        return;
    lstrcpyW(Slash + 1, L"lntnested.cat");
    wsprintfW(Target, L"%s\\lntnested.cat", Dir);
    CopyFileW(Catalog, Target, FALSE);
}

static VOID
CheckValue(HKEY Key, PCWSTR Name, PCWSTR Expected)
{
    WCHAR Value[32] = L"";
    DWORD Size = sizeof(Value) - sizeof(WCHAR), Type = REG_NONE;
    LONG Error;

    Error = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)Value, &Size);
    ok(Error == ERROR_SUCCESS, "Reading %ls failed: %ld\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return;
    ok(Type == REG_SZ, "%ls has type %lu\n", Name, Type);
    ok(!wcscmp(Value, Expected), "%ls is '%ls', expected '%ls'\n", Name, Value, Expected);
}

START_TEST(NestedNeedsSection)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Catalog[MAX_PATH], Published[MAX_PATH] = L"";
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    BOOL Reboot = FALSE;
    HDEVINFO Set;
    PWSTR Name;
    HKEY Key;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntnestedpkg");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntnested.inf", Dir);
    wsprintfW(Catalog, L"%s\\lntnested.cat", Dir);
    ok(WriteInf(Path), "Writing the package failed: %lu\n", GetLastError());
    CopySignedCatalog(Dir);

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set != INVALID_HANDLE_VALUE &&
        SetupDiCreateDeviceInfoW(Set, L"LNTNESTED", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
        SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                          sizeof(DEVICE_HWID L"\0")) &&
        SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data))
    {
        if (UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot))
        {
            Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_READ);
            ok(Key != INVALID_HANDLE_VALUE, "SetupDiOpenDevRegKey failed: %lu\n", GetLastError());
            if (Key != INVALID_HANDLE_VALUE)
            {
                CheckValue(Key, L"LntDevice", L"device");
                CheckValue(Key, L"LntMiddle", L"middle");
                CheckValue(Key, L"LntInner", L"inner");
                CheckValue(Key, L"LntDeepest", L"deepest");
                RegCloseKey(Key);
            }
        }
        else
        {
            skip("Installing the package failed: 0x%lx\n", GetLastError());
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
    DeleteFileW(Catalog);
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}
