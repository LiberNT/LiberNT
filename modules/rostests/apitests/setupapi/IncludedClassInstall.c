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

#define MAX_COPIES 16

typedef struct _INF_LIST
{
    DWORD Count;
    WCHAR Names[MAX_COPIES][MAX_PATH];
} INF_LIST, *PINF_LIST;

typedef enum _INSTALL_RESULT
{
    InstallScanFailed,
    InstallNoDevice,
    InstallDone
} INSTALL_RESULT;

typedef enum _INF_MATCH
{
    MatchUnknown,
    MatchOther,
    MatchTest
} INF_MATCH;

static WCHAR InfDir[MAX_PATH];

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

static INF_MATCH
MatchInf(PCWSTR Path)
{
    CHAR Data[sizeof(DeviceInf)];
    DWORD Length = (DWORD)strlen(DeviceInf), Read = 0;
    HANDLE File;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return MatchUnknown;
    Result = ReadFile(File, Data, sizeof(Data), &Read, NULL);
    CloseHandle(File);
    if (!Result)
        return MatchUnknown;
    return Read == Length && !memcmp(Data, DeviceInf, Length) ? MatchTest : MatchOther;
}

static BOOL
ListPublishedInfs(PINF_LIST List)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Entry;
    BOOL Complete = TRUE;
    INF_MATCH Match;
    HANDLE Find;

    List->Count = 0;
    wsprintfW(Path, L"%s\\oem*.inf", InfDir);
    Find = FindFirstFileW(Path, &Entry);
    if (Find == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    do
    {
        wsprintfW(Path, L"%s\\%s", InfDir, Entry.cFileName);
        Match = MatchInf(Path);
        if (Match == MatchUnknown || (Match == MatchTest && List->Count == MAX_COPIES))
            Complete = FALSE;
        else if (Match == MatchTest)
            lstrcpynW(List->Names[List->Count++], Entry.cFileName, MAX_PATH);
    } while (Complete && FindNextFileW(Find, &Entry));
    if (Complete)
        Complete = GetLastError() == ERROR_NO_MORE_FILES;
    FindClose(Find);
    return Complete;
}

static DWORD
FindAdded(const INF_LIST *Before, const INF_LIST *After, PWSTR Name)
{
    DWORD Count = 0, i, j;

    Name[0] = UNICODE_NULL;
    for (i = 0; i < After->Count; i++)
    {
        for (j = 0; j < Before->Count; j++)
        {
            if (!lstrcmpiW(After->Names[i], Before->Names[j]))
                break;
        }
        if (j < Before->Count)
            continue;
        lstrcpynW(Name, After->Names[i], MAX_PATH);
        Count++;
    }
    if (Count != 1)
        Name[0] = UNICODE_NULL;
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

static INSTALL_RESULT
TestInstall(PCWSTR Path)
{
    WCHAR Added[MAX_PATH], Missing[MAX_PATH];
    INF_LIST Before, After;
    SP_DEVINFO_DATA Data;
    HDEVINFO Set;
    DWORD Count;
    BOOL Complete;

    if (!ListPublishedInfs(&Before))
        return InstallScanFailed;
    if (!CreateDevice(&Set, &Data))
        return InstallNoDevice;
    InstallDevice(Set, &Data, Path);
    ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "Removing the device failed: %lu\n", GetLastError());
    SetupDiDestroyDeviceInfoList(Set);

    Complete = ListPublishedInfs(&After);
    ok(Complete, "Listing the published copies after the install failed: %lu\n", GetLastError());
    if (Complete)
    {
        Count = FindAdded(&Before, &After, Added);
        ok(Count == (Before.Count ? 0 : 1), "The install added %lu copies to %lu\n", Count, Before.Count);
        if (Added[0])
            ok(SetupUninstallOEMInfW(Added, 0, NULL), "Removing %ls failed: %lu\n", Added, GetLastError());
    }
    Complete = ListPublishedInfs(&After);
    ok(Complete && !FindAdded(&Before, &After, Added) && !FindAdded(&After, &Before, Missing),
       "%lu copies left, %lu before the install, listed %d\n", After.Count, Before.Count, Complete);
    return InstallDone;
}

static BOOL
PublishPackage(PCWSTR Path, PWSTR Published)
{
    WCHAR Full[MAX_PATH], Added[MAX_PATH];
    INF_LIST Before, After;
    PWSTR Name = NULL;
    BOOL Result;

    Published[0] = UNICODE_NULL;
    if (!ListPublishedInfs(&Before))
        return FALSE;
    if (Before.Count)
        return TRUE;
    Result = SetupCopyOEMInfW(Path, NULL, SPOST_NONE, 0, Full, ARRAYSIZE(Full), NULL, &Name);
    ok(Result && Name, "Publishing the package failed: 0x%lx\n", GetLastError());
    if (!Result || !Name)
        return FALSE;
    lstrcpynW(Published, Name, MAX_PATH);
    ok(ListPublishedInfs(&After) && FindAdded(&Before, &After, Added) == 1 && !lstrcmpiW(Added, Published),
       "%lu copies after publishing %ls\n", After.Count, Published);
    return TRUE;
}

static VOID
TestExistingPackage(PCWSTR Path)
{
    WCHAR Published[MAX_PATH];
    BOOL Result;

    Result = PublishPackage(Path, Published);
    ok(Result, "No published copy to test with\n");
    if (Result)
        ok(TestInstall(Path) == InstallDone, "The package was not installed over its published copy\n");
    if (Published[0])
        ok(SetupUninstallOEMInfW(Published, 0, NULL), "Removing %ls failed: %lu\n", Published, GetLastError());
}

static VOID
CheckScanFailure(PCWSTR Path, PCWSTR What)
{
    WCHAR Published[MAX_PATH];
    INF_LIST List;

    ok(!ListPublishedInfs(&List), "%ls: the list counts as complete\n", What);
    ok(TestInstall(Path) == InstallScanFailed, "%ls: the install was started\n", What);
    ok(!PublishPackage(Path, Published) && !Published[0], "%ls: published '%ls'\n", What, Published);
}

static VOID
TestPublishedCopies(PCWSTR Dir)
{
    WCHAR Copy[3][MAX_PATH], Missing[MAX_PATH], Name[MAX_PATH];
    INF_LIST Empty, Two, Three;
    HANDLE Lock;
    DWORD i;

    wsprintfW(Missing, L"%s\\missing.inf", Dir);
    wsprintfW(InfDir, L"%s\\missing", Dir);
    CheckScanFailure(Missing, L"no directory");

    lstrcpyW(InfDir, Dir);
    ok(ListPublishedInfs(&Empty) && Empty.Count == 0, "%lu copies in an empty directory\n", Empty.Count);
    for (i = 0; i < ARRAYSIZE(Copy); i++)
        wsprintfW(Copy[i], L"%s\\oem%lu.inf", Dir, i);
    ok(WriteInf(Copy[1]) && WriteInf(Copy[2]), "Writing two copies failed: %lu\n", GetLastError());
    ok(ListPublishedInfs(&Two) && Two.Count == 2, "%lu copies, expected 2\n", Two.Count);

    Lock = CreateFileW(Copy[1], GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Lock != INVALID_HANDLE_VALUE, "Opening a copy failed: %lu\n", GetLastError());
    if (Lock != INVALID_HANDLE_VALUE)
    {
        CheckScanFailure(Missing, L"unreadable copy");
        CloseHandle(Lock);
    }

    ok(WriteInf(Copy[0]), "Writing a third copy failed: %lu\n", GetLastError());
    ok(ListPublishedInfs(&Three) && Three.Count == 3, "%lu copies, expected 3\n", Three.Count);
    ok(FindAdded(&Two, &Three, Name) == 1 && !lstrcmpiW(Name, L"oem0.inf"), "Added '%ls'\n", Name);
    ok(FindAdded(&Three, &Two, Name) == 0 && !Name[0], "Added '%ls' although one is gone\n", Name);
    ok(FindAdded(&Empty, &Two, Name) == 2 && !Name[0], "Chose '%ls' from two new copies\n", Name);
    for (i = 0; i < ARRAYSIZE(Copy); i++)
        ok(DeleteFileW(Copy[i]), "Copy %lu is gone: %lu\n", i, GetLastError());
}

START_TEST(IncludedClassInstall)
{
    WCHAR Dir[MAX_PATH], Path[MAX_PATH], Catalog[MAX_PATH];
    INSTALL_RESULT Result;

    if (!CreateTestDirectory(Dir))
    {
        ok(0, "Creating the test directory failed: %lu\n", GetLastError());
        return;
    }
    wsprintfW(Path, L"%s\\lntinclcls.inf", Dir);
    if (WriteInf(Path))
    {
        CopyCatalog(Dir, Catalog);
        TestPublishedCopies(Dir);
        GetWindowsDirectoryW(InfDir, ARRAYSIZE(InfDir));
        lstrcatW(InfDir, L"\\inf");
        Result = TestInstall(Path);
        ok(Result != InstallScanFailed, "Listing the published copies failed: %lu\n", GetLastError());
        if (Result == InstallDone)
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
