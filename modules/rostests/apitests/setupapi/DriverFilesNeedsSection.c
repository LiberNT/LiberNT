/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that installing a device copies the files of the sections its install section needs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <newdev.h>
#include <devguid.h>

#define DEVICE_HWID L"LNT_DRIVER_FILES_NEEDS_TEST_DEVICE"

static const char NeedsInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/10/2026,1.0.0.0\r\n"
    "CatalogFile=lntneeds.cat\r\n"
    "\r\n"
    "[DestinationDirs]\r\n"
    "BaseFiles=10,Temp\\lntdrvneeds\r\n"
    "CoFiles=10,Temp\\lntdrvneeds\r\n"
    "\r\n"
    "[SourceDisksNames]\r\n"
    "1=%Disk%\r\n"
    "\r\n"
    "[SourceDisksFiles]\r\n"
    "lntneeds.bin=1\r\n"
    "lntneedsco.bin=1\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_DRIVER_FILES_NEEDS_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_DRIVER_FILES_NEEDS_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_DRIVER_FILES_NEEDS_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "Needs=DevBase.NT\r\n"
    "\r\n"
    "[DevBase.NT]\r\n"
    "CopyFiles=BaseFiles\r\n"
    "\r\n"
    "[DevInstall.NT.CoInstallers]\r\n"
    "Needs=DevBase.NT.CoInstallers\r\n"
    "\r\n"
    "[DevBase.NT.CoInstallers]\r\n"
    "CopyFiles=CoFiles\r\n"
    "\r\n"
    "[BaseFiles]\r\n"
    "lntneeds.bin\r\n"
    "\r\n"
    "[CoFiles]\r\n"
    "lntneedsco.bin\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Disk=\"LiberNT test disk\"\r\n"
    "Dev=\"LiberNT driver files needs test device\"\r\n";

static const char BaseContent[] = "needed section file";
static const char CoContent[] = "needed co-installer section file";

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

static BOOL
FileHasContent(PCWSTR Path, const char *Content, DWORD Length)
{
    char Buffer[64];
    HANDLE File;
    DWORD Read = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL) && Read == Length && !memcmp(Buffer, Content, Length);
    CloseHandle(File);
    return Result;
}

static VOID
RemoveTestDevice(VOID)
{
    WCHAR InstanceId[MAX_DEVICE_ID_LEN];
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    DWORD Index;

    Set = SetupDiGetClassDevsW(&GUID_DEVCLASS_SYSTEM, NULL, NULL, 0);
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        if (SetupDiGetDeviceInstanceIdW(Set, &Data, InstanceId, ARRAYSIZE(InstanceId), NULL) &&
            _wcsnicmp(InstanceId, L"ROOT\\LNTDRVNEEDS\\", 17) == 0)
        {
            SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data);
            break;
        }
    }
    SetupDiDestroyDeviceInfoList(Set);
}

static BOOL
RegisterTestDevice(VOID)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    HDEVINFO Set;
    BOOL Registered;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed: %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return FALSE;
    Registered = SetupDiCreateDeviceInfoW(Set, L"LNTDRVNEEDS", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
                 SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_HARDWAREID, (const BYTE *)DEVICE_HWID L"\0",
                                                   sizeof(DEVICE_HWID L"\0")) &&
                 SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    if (!Registered)
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
            skip("Creating a device needs an administrator\n");
        else
            ok(0, "Creating the device failed: %lu\n", GetLastError());
    }
    SetupDiDestroyDeviceInfoList(Set);
    return Registered;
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

/* A signed catalog of the package may sit next to the test, for systems that refuse unsigned packages */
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
    lstrcpyW(Slash + 1, L"lntneeds.cat");
    wsprintfW(Target, L"%s\\lntneeds.cat", Dir);
    CopyFileW(Catalog, Target, FALSE);
}

START_TEST(DriverFilesNeedsSection)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], BaseSource[MAX_PATH], CoSource[MAX_PATH], Windows[MAX_PATH],
          Destination[MAX_PATH], BaseTarget[MAX_PATH], CoTarget[MAX_PATH];
    BOOL Reboot = FALSE;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntdrvneedspkg");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Path, L"%s\\lntneeds.inf", Dir);
    wsprintfW(BaseSource, L"%s\\lntneeds.bin", Dir);
    wsprintfW(CoSource, L"%s\\lntneedsco.bin", Dir);
    GetWindowsDirectoryW(Windows, ARRAYSIZE(Windows));
    wsprintfW(Destination, L"%s\\Temp\\lntdrvneeds", Windows);
    wsprintfW(BaseTarget, L"%s\\lntneeds.bin", Destination);
    wsprintfW(CoTarget, L"%s\\lntneedsco.bin", Destination);
    DeleteFileW(BaseTarget);
    DeleteFileW(CoTarget);

    ok(WriteTestFile(Path, NeedsInf, sizeof(NeedsInf) - 1), "Writing the package failed: %lu\n", GetLastError());
    ok(WriteTestFile(BaseSource, BaseContent, sizeof(BaseContent) - 1), "Writing the file failed: %lu\n", GetLastError());
    ok(WriteTestFile(CoSource, CoContent, sizeof(CoContent) - 1), "Writing the file failed: %lu\n", GetLastError());
    CopySignedCatalog(Dir);

    if (RegisterTestDevice())
    {
        ok(UpdateDriverForPlugAndPlayDevicesW(NULL, DEVICE_HWID, Path, INSTALLFLAG_FORCE, &Reboot),
           "Installing the package failed: 0x%lx\n", GetLastError());
        ok(FileHasContent(BaseTarget, BaseContent, sizeof(BaseContent) - 1),
           "The file of the section the install section needs was not copied\n");
        ok(FileHasContent(CoTarget, CoContent, sizeof(CoContent) - 1),
           "The file of the section the co-installer section needs was not copied\n");
        RemoveTestDevice();
        UninstallPackage(Path);
    }

    DeleteFileW(BaseTarget);
    DeleteFileW(CoTarget);
    RemoveDirectoryW(Destination);
    DeleteFileW(BaseSource);
    DeleteFileW(CoSource);
    DeleteFileW(Path);
    wsprintfW(Path, L"%s\\lntneeds.cat", Dir);
    DeleteFileW(Path);
    RemoveDirectoryW(Dir);
}
