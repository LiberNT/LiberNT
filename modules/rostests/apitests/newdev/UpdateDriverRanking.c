/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which drivers UpdateDriverForPlugAndPlayDevices installs over the current driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <stdio.h>

#define RANK_HWID L"ROOT\\LNTNEWDEV_RANK"

static const GUID SystemClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

#define RANK_INF(Catalog, Version) \
    "[Version]\r\n" \
    "Signature=\"$WINDOWS NT$\"\r\n" \
    "Class=System\r\n" \
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n" \
    "Provider=%Lnt%\r\n" \
    "DriverVer=" Version "\r\n" \
    "CatalogFile=" Catalog "\r\n" \
    "\r\n" \
    "[Manufacturer]\r\n" \
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n" \
    "\r\n" \
    "[Lnt.NTamd64]\r\n" \
    "%Dev%=DevInstall,ROOT\\LNTNEWDEV_RANK\r\n" \
    "[Lnt.NTarm64]\r\n" \
    "%Dev%=DevInstall,ROOT\\LNTNEWDEV_RANK\r\n" \
    "[Lnt.NTx86]\r\n" \
    "%Dev%=DevInstall,ROOT\\LNTNEWDEV_RANK\r\n" \
    "\r\n" \
    "[DevInstall.NT]\r\n" \
    "\r\n" \
    "[DevInstall.NT.Services]\r\n" \
    "AddService=,2\r\n" \
    "\r\n" \
    "[Strings]\r\n" \
    "Lnt=\"LiberNT tests\"\r\n" \
    "Dev=\"LiberNT driver ranking test device\"\r\n"

static const char OldInf[] = RANK_INF("lntrankold.cat", "01/05/2026,1.0.0.0");
static const char NewInf[] = RANK_INF("lntranknew.cat", "12/10/2026,2.0.0.0");

static BOOL
WriteTestFile(PCWSTR Path, const char *Content, DWORD Length)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Content, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Result;
}

/* A signed catalog of a package may sit next to the test, for systems that refuse unsigned packages */
static VOID
CopySignedCatalog(PCWSTR Dir, PCWSTR Name)
{
    WCHAR Catalog[MAX_PATH], Target[MAX_PATH];
    PWSTR Slash;

    if (!GetModuleFileNameW(NULL, Catalog, ARRAYSIZE(Catalog) - 16))
        return;
    Slash = wcsrchr(Catalog, L'\\');
    if (!Slash)
        return;
    lstrcpyW(Slash + 1, Name);
    wsprintfW(Target, L"%s\\%s", Dir, Name);
    CopyFileW(Catalog, Target, FALSE);
}

static BOOL
FindRankDevice(HDEVINFO *Set, SP_DEVINFO_DATA *Data)
{
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    DWORD Index;

    *Set = SetupDiGetClassDevsW(&SystemClass, NULL, NULL, 0);
    if (*Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Data->cbSize = sizeof(*Data);
    for (Index = 0; SetupDiEnumDeviceInfo(*Set, Index, Data); Index++)
    {
        if (SetupDiGetDeviceInstanceIdW(*Set, Data, InstanceId, ARRAYSIZE(InstanceId), NULL) &&
            _wcsnicmp(InstanceId, L"ROOT\\LNTNEWDEVRANK\\", 19) == 0)
        {
            return TRUE;
        }
    }
    SetupDiDestroyDeviceInfoList(*Set);
    *Set = INVALID_HANDLE_VALUE;
    return FALSE;
}

static VOID
GetDriverVersion(PWSTR Version, DWORD Count)
{
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    DWORD Size = (Count - 1) * sizeof(WCHAR), Type;
    HKEY Key;

    Version[0] = UNICODE_NULL;
    if (!FindRankDevice(&Set, &Data))
        return;
    Key = SetupDiOpenDevRegKey(Set, &Data, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
    if (Key != INVALID_HANDLE_VALUE)
    {
        if (RegQueryValueExW(Key, L"DriverVersion", NULL, &Type, (BYTE *)Version, &Size) == ERROR_SUCCESS && Type == REG_SZ)
            Version[Size / sizeof(WCHAR)] = UNICODE_NULL;
        else
            Version[0] = UNICODE_NULL;
        RegCloseKey(Key);
    }
    SetupDiDestroyDeviceInfoList(Set);
}

static VOID
CheckUpdate(PCWSTR Inf, DWORD Flags, BOOL Expected, DWORD ExpectedError, PCWSTR ExpectedVersion, int Line)
{
    WCHAR Version[64];
    BOOL Reboot = FALSE, Ret;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Ret = UpdateDriverForPlugAndPlayDevicesW(NULL, RANK_HWID, Inf, Flags, &Reboot);
    Error = GetLastError();
    ok_(__FILE__, Line)(Ret == Expected, "UpdateDriverForPlugAndPlayDevicesW returned %d, expected %d\n", Ret, Expected);
    if (!Expected)
        ok_(__FILE__, Line)(Error == ExpectedError, "error %lu, expected %lu\n", Error, ExpectedError);
    GetDriverVersion(Version, ARRAYSIZE(Version));
    ok_(__FILE__, Line)(!wcscmp(Version, ExpectedVersion), "driver version '%ls', expected '%ls'\n", Version, ExpectedVersion);
}

static BOOL
RegisterRankDevice(VOID)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    BOOL Registered;

    Set = SetupDiCreateDeviceInfoList(&SystemClass, NULL);
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Registered = SetupDiCreateDeviceInfoW(Set, L"LNTNEWDEVRANK", &SystemClass, NULL, NULL, DICD_GENERATE_ID, &Data) &&
                 SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)RANK_HWID L"\0",
                                                   sizeof(RANK_HWID L"\0")) &&
                 SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    SetupDiDestroyDeviceInfoList(Set);
    return Registered;
}

static VOID
RemoveRankDevice(VOID)
{
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;

    while (FindRankDevice(&Set, &Data))
    {
        SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
        SetupDiDestroyDeviceInfoList(Set);
    }
}

static VOID
UninstallPackage(PCWSTR Path)
{
    WCHAR Published[MAX_PATH] = L"";
    PWSTR Name;

    if (!SetupCopyOEMInfW(Path, NULL, SPOST_NONE, SP_COPY_NOOVERWRITE, Published, ARRAYSIZE(Published), NULL, NULL) &&
        GetLastError() != ERROR_FILE_EXISTS)
        return;
    Name = wcsrchr(Published, L'\\');
    if (Name)
        SetupUninstallOEMInfW(Name + 1, SUOI_FORCEDELETE, NULL);
}

START_TEST(UpdateDriverRanking)
{
    WCHAR Dir[MAX_PATH], Old[MAX_PATH], New[MAX_PATH], Catalog[MAX_PATH];

    RemoveRankDevice();
    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntnewdevrank");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Old, L"%s\\lntrankold.inf", Dir);
    wsprintfW(New, L"%s\\lntranknew.inf", Dir);
    ok(WriteTestFile(Old, OldInf, sizeof(OldInf) - 1), "Writing the old package failed: %lu\n", GetLastError());
    ok(WriteTestFile(New, NewInf, sizeof(NewInf) - 1), "Writing the new package failed: %lu\n", GetLastError());
    CopySignedCatalog(Dir, L"lntrankold.cat");
    CopySignedCatalog(Dir, L"lntranknew.cat");

    if (!RegisterRankDevice())
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
            skip("Creating a device needs an administrator\n");
        else
            ok(0, "Creating the device failed: %lu\n", GetLastError());
    }
    else
    {
        CheckUpdate(Old, 0, TRUE, 0, L"1.0.0.0", __LINE__);
        CheckUpdate(Old, 0, TRUE, 0, L"1.0.0.0", __LINE__);
        CheckUpdate(New, 0, TRUE, 0, L"2.0.0.0", __LINE__);
        CheckUpdate(New, 0, TRUE, 0, L"2.0.0.0", __LINE__);
        CheckUpdate(Old, 0, FALSE, ERROR_NO_MORE_ITEMS, L"2.0.0.0", __LINE__);
        CheckUpdate(Old, INSTALLFLAG_FORCE, TRUE, 0, L"1.0.0.0", __LINE__);
        RemoveRankDevice();
    }

    UninstallPackage(Old);
    UninstallPackage(New);
    DeleteFileW(Old);
    DeleteFileW(New);
    wsprintfW(Catalog, L"%s\\lntrankold.cat", Dir);
    DeleteFileW(Catalog);
    wsprintfW(Catalog, L"%s\\lntranknew.cat", Dir);
    DeleteFileW(Catalog);
    RemoveDirectoryW(Dir);
}
