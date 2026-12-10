/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Installing a device whose INF brings a new setup class installs that class from ClassInstall32
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>

#define DEVICE_HWID L"LNT_NEW_CLASS_TEST_DEVICE"
#define CLASS_GUID L"{6a3f2c1e-8b4d-4e57-9a61-2f0c7d5e9b13}"
#define CLASS_KEY L"System\\CurrentControlSet\\Control\\Class\\" CLASS_GUID

static const GUID NewClassGuid = { 0x6a3f2c1e, 0x8b4d, 0x4e57, { 0x9a, 0x61, 0x2f, 0x0c, 0x7d, 0x5e, 0x9b, 0x13 } };

static const char NewClassInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=LntNewClass\r\n"
    "ClassGuid={6a3f2c1e-8b4d-4e57-9a61-2f0c7d5e9b13}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/04/2026,1.0.0.0\r\n"
    "CatalogFile=lntnewclass.cat\r\n"
    "\r\n"
    "[ClassInstall32]\r\n"
    "AddReg=ClassReg\r\n"
    "\r\n"
    "[ClassReg]\r\n"
    "HKR,,,0,%ClassName%\r\n"
    "HKR,,Icon,,\"-5\"\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_NEW_CLASS_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_NEW_CLASS_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_NEW_CLASS_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,0x00000002\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT new class test device\"\r\n"
    "ClassName=\"LiberNT new class\"\r\n";

static BOOL
WriteInf(PCWSTR Path)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, NewClassInf, (DWORD)strlen(NewClassInf), &Written, NULL) && Written == strlen(NewClassInf);
    CloseHandle(File);
    return Result;
}

static LONG
QueryClassValue(PCWSTR Name, WCHAR *Value, DWORD ValueSize)
{
    HKEY Key;
    DWORD Type = REG_NONE, Size = ValueSize;
    LONG Error;

    Value[0] = UNICODE_NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASS_KEY, 0, KEY_QUERY_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegQueryValueExW(Key, Name, NULL, &Type, (BYTE *)Value, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS && Type != REG_SZ)
        Error = ERROR_INVALID_DATA;
    return Error;
}

static VOID
CheckInstalledClass(HDEVINFO Set, PSP_DEVINFO_DATA Data)
{
    WCHAR Value[MAX_PATH], Description[LINE_LEN];
    DWORD RegType;
    LONG Error;

    Error = QueryClassValue(L"Class", Value, sizeof(Value));
    ok(Error == ERROR_SUCCESS, "class key Class value: error %ld\n", Error);
    ok(!wcscmp(Value, L"LntNewClass"), "class key Class value is '%ls'\n", Value);

    Error = QueryClassValue(L"Icon", Value, sizeof(Value));
    ok(Error == ERROR_SUCCESS, "class key Icon value: error %ld\n", Error);
    ok(!wcscmp(Value, L"-5"), "class key Icon value is '%ls'\n", Value);

    Description[0] = UNICODE_NULL;
    ok(SetupDiGetClassDescriptionW(&NewClassGuid, Description, ARRAYSIZE(Description), NULL),
       "SetupDiGetClassDescriptionW failed: %lu\n", GetLastError());
    ok(!wcscmp(Description, L"LiberNT new class"), "class description is '%ls'\n", Description);

    Value[0] = UNICODE_NULL;
    ok(SetupDiGetDeviceRegistryPropertyW(Set, Data, SPDRP_CLASS, &RegType, (BYTE *)Value, sizeof(Value), NULL),
       "SPDRP_CLASS failed: %lu\n", GetLastError());
    ok(!wcscmp(Value, L"LntNewClass"), "SPDRP_CLASS is '%ls'\n", Value);
}

START_TEST(NewClassInstall)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Published[MAX_PATH] = L"", Value[MAX_PATH];
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    BOOL Reboot = FALSE;
    PWSTR Name;
    LONG Error;

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    Error = QueryClassValue(L"Class", Value, sizeof(Value));
    ok(Error == ERROR_FILE_NOT_FOUND, "the test class is installed before the test (error %ld)\n", Error);

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntnewclass");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntnewclass.inf", Dir);
    ok(WriteInf(Path), "Writing the package failed: %lu\n", GetLastError());

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    if (!SetupDiCreateDeviceInfoW(Set, L"LNTNEWCLASS", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) ||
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
        CheckInstalledClass(Set, &Data);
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
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, CLASS_KEY);
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}
