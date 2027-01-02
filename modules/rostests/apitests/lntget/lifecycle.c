/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the package lifecycle of lntget, or of winget through LNTGET_TOOL
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include <string.h>
#include <tlhelp32.h>

#include "package.h"

#define TOOL_TIMEOUT (15 * 60 * 1000)
#define REMOVAL_TIMEOUT (20 * 1000)

typedef struct _PACKAGE
{
    PCWSTR Id;
    PCWSTR InstallerType;
    PCWSTR Scope;
    PCWSTR DisplayName;
    PCWSTR File;
} PACKAGE;

static const PACKAGE ExePackage = { L"7zip.7zip", L"exe", NULL, L"7-Zip", L"%ProgramFiles%\\7-Zip\\7z.exe" };
static const PACKAGE InnoPackage = { L"WinSCP.WinSCP", L"inno", L"machine", L"WinSCP", L"%ProgramFiles(x86)%\\WinSCP\\WinSCP.exe" };
static const PACKAGE NullsoftPackage = { L"Notepad++.Notepad++", L"nullsoft", NULL, L"Notepad++", L"%ProgramFiles%\\Notepad++\\notepad++.exe" };
static const PACKAGE NullsoftDirectoryPackage = { L"PeterPawlowski.foobar2000", L"nullsoft", NULL, L"foobar2000", L"%ProgramFiles%\\foobar2000\\foobar2000.exe" };
static const PACKAGE PortablePackage = { L"jqlang.jq", L"portable", NULL, L"jq", L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\jq.exe" };
static const PACKAGE WixPackage = { L"7zip.7zip", L"wix", NULL, L"7-Zip", L"%ProgramFiles%\\7-Zip\\7z.exe" };

static char Output[64 * 1024];

static PCWSTR
GetTool(void)
{
    static WCHAR Tool[MAX_PATH];

    if (!Tool[0] && !GetEnvironmentVariableW(L"LNTGET_TOOL", Tool, _countof(Tool)))
        wcscpy(Tool, L"lntget.exe");
    return Tool;
}

static BOOL
RunTool(PCWSTR Arguments, DWORD *ExitCode)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR OutputPath[MAX_PATH], Directory[MAX_PATH], CommandLine[2048];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE File, Null;
    DWORD Wait, Read = 0;
    BOOL Started;

    Output[0] = '\0';
    *ExitCode = 0xFFFFFFFF;
    GetTempPathW(_countof(Directory), Directory);
    if (!GetTempFileNameW(Directory, L"lng", 0, OutputPath))
        return FALSE;
    File = CreateFileW(OutputPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Null = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);

    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" %s", GetTool(), Arguments);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Null;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    Started = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Started, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
    if (Started)
    {
        Wait = WaitForSingleObject(Process.hProcess, TOOL_TIMEOUT);
        ok(Wait == WAIT_OBJECT_0, "%ls did not finish: %lu\n", CommandLine, Wait);
        if (Wait != WAIT_OBJECT_0)
            TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
        GetExitCodeProcess(Process.hProcess, ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);

        SetFilePointer(File, 0, NULL, FILE_BEGIN);
        ReadFile(File, Output, sizeof(Output) - 1, &Read, NULL);
        Output[Read] = '\0';
        trace("%ls -> 0x%08lx\n", CommandLine, *ExitCode);
    }
    if (Null != INVALID_HANDLE_VALUE)
        CloseHandle(Null);
    CloseHandle(File);
    return Started;
}

static BOOL
ArpViewFind(HKEY Root, REGSAM View, PCWSTR DisplayName, BOOL Exact, PWSTR Version, DWORD VersionSize)
{
    WCHAR SubKey[256], Name[512];
    DWORD Index, SubKeyLength, NameSize;
    HKEY Uninstall;
    BOOL Found = FALSE;

    if (RegOpenKeyExW(Root, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0,
                      KEY_READ | View, &Uninstall) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        SubKeyLength = _countof(SubKey);
        if (RegEnumKeyExW(Uninstall, Index, SubKey, &SubKeyLength, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        NameSize = sizeof(Name);
        if (RegGetValueW(Uninstall, SubKey, L"DisplayName", RRF_RT_REG_SZ, NULL, Name, &NameSize) != ERROR_SUCCESS)
            continue;
        Found = Exact ? wcscmp(Name, DisplayName) == 0 : wcsncmp(Name, DisplayName, wcslen(DisplayName)) == 0;
        if (Found && Version &&
            RegGetValueW(Uninstall, SubKey, L"DisplayVersion", RRF_RT_REG_SZ, NULL, Version, &VersionSize) != ERROR_SUCCESS)
            Version[0] = L'\0';
    }
    RegCloseKey(Uninstall);
    return Found;
}

static BOOL
ArpFind(PCWSTR DisplayName, BOOL Exact, PWSTR Version, DWORD VersionSize)
{
    return ArpViewFind(HKEY_LOCAL_MACHINE, KEY_WOW64_64KEY, DisplayName, Exact, Version, VersionSize) ||
           ArpViewFind(HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY, DisplayName, Exact, Version, VersionSize) ||
           ArpViewFind(HKEY_CURRENT_USER, 0, DisplayName, Exact, Version, VersionSize);
}

static BOOL
ArpHasDisplayName(PCWSTR DisplayName)
{
    return ArpFind(DisplayName, FALSE, NULL, 0);
}

static BOOL
PackageFileExists(const PACKAGE *Package)
{
    static const WCHAR ProgramFilesX86[] = L"%ProgramFiles(x86)%";
    WCHAR Path[MAX_PATH], Native[MAX_PATH];

    if (!ExpandEnvironmentStringsW(Package->File, Path, _countof(Path)))
        return FALSE;
    if (!_wcsnicmp(Path, ProgramFilesX86, _countof(ProgramFilesX86) - 1))
    {
        StringCchPrintfW(Native, _countof(Native), L"%%ProgramFiles%%%s", Path + _countof(ProgramFilesX86) - 1);
        if (!ExpandEnvironmentStringsW(Native, Path, _countof(Path)))
            return FALSE;
    }
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL
WaitForRemoval(const PACKAGE *Package)
{
    DWORD Start = GetTickCount();

    while (ArpHasDisplayName(Package->DisplayName) || PackageFileExists(Package))
    {
        if (GetTickCount() - Start > REMOVAL_TIMEOUT)
            return FALSE;
        Sleep(500);
    }
    return TRUE;
}

static BOOL
OutputContains(PCWSTR Text)
{
    char Narrow[256];

    WideCharToMultiByte(CP_UTF8, 0, Text, -1, Narrow, sizeof(Narrow), NULL, NULL);
    return strstr(Output, Narrow) != NULL;
}

static BOOL
InstallerKept(PCWSTR Id)
{
    WCHAR Temp[MAX_PATH], Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    GetTempPathW(_countof(Temp), Temp);
    if (wcsstr(GetTool(), L"winget"))
        StringCchPrintfW(Pattern, _countof(Pattern), L"%sWinGet\\%s.*", Temp, Id);
    else
        StringCchPrintfW(Pattern, _countof(Pattern), L"%slntget\\%s", Temp, Id);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Find);
    return TRUE;
}

static void
TestPackage(const PACKAGE *Package)
{
    WCHAR Arguments[512];
    DWORD ExitCode;

    if (ArpHasDisplayName(Package->DisplayName) || PackageFileExists(Package))
    {
        skip("%ls is already installed\n", Package->Id);
        return;
    }

    StringCchPrintfW(Arguments, _countof(Arguments), L"search --id %s -e --source winget", Package->Id);
    if (!RunTool(Arguments, &ExitCode))
        return;
    if (ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n%s\n", ExitCode, Output);
        return;
    }
    ok(OutputContains(Package->Id), "search output does not name %ls:\n%s\n", Package->Id, Output);

    StringCchPrintfW(Arguments, _countof(Arguments), L"install --id %s -e --source winget --installer-type %s%s%s --silent --accept-package-agreements --disable-interactivity",
             Package->Id, Package->InstallerType, Package->Scope ? L" --scope " : L"", Package->Scope ? Package->Scope : L"");
    if (!RunTool(Arguments, &ExitCode))
        return;
    ok(ExitCode == 0, "install returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(ArpHasDisplayName(Package->DisplayName), "no installed application named %ls\n", Package->DisplayName);
    ok(PackageFileExists(Package), "%ls is missing\n", Package->File);
    if (ExitCode != 0)
        return;
    ok(!InstallerKept(Package->Id), "the installer of %ls was kept after the install\n", Package->Id);

    StringCchPrintfW(Arguments, _countof(Arguments), L"list --id %s -e --source winget", Package->Id);
    if (RunTool(Arguments, &ExitCode))
    {
        ok(ExitCode == 0, "list returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(OutputContains(Package->Id), "list output does not name %ls:\n%s\n", Package->Id, Output);
    }

    StringCchPrintfW(Arguments, _countof(Arguments), L"uninstall --id %s -e --source winget --silent --disable-interactivity", Package->Id);
    if (!RunTool(Arguments, &ExitCode))
        return;
    ok(ExitCode == 0, "uninstall returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(WaitForRemoval(Package), "%ls is still installed after uninstall\n", Package->Id);

    StringCchPrintfW(Arguments, _countof(Arguments), L"list --id %s -e --source winget", Package->Id);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode != 0, "list still finds %ls:\n%s\n", Package->Id, Output);
}

START_TEST(exe)
{
    TestPackage(&ExePackage);
}

START_TEST(inno)
{
    TestPackage(&InnoPackage);
}

START_TEST(nullsoft)
{
    TestPackage(&NullsoftPackage);
}

START_TEST(nullsoftdirectory)
{
    const PACKAGE *Package = &NullsoftDirectoryPackage;
    DWORD ExitCode;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("winget runs this uninstaller interactively\n");
        return;
    }
    if (ArpHasDisplayName(Package->DisplayName) || PackageFileExists(Package))
    {
        skip("%ls is already installed\n", Package->Id);
        return;
    }
    if (!RunTool(L"search --id PeterPawlowski.foobar2000 -e --source winget", &ExitCode))
        return;
    if (ExitCode != 0)
    {
        skip("the winget source is unavailable: 0x%08lx\n%s\n", ExitCode, Output);
        return;
    }

    if (!RunTool(L"install --id PeterPawlowski.foobar2000 -e --source winget --silent --accept-package-agreements --disable-interactivity", &ExitCode))
        return;
    ok(ExitCode == 0, "install returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(ArpHasDisplayName(Package->DisplayName), "no installed application named %ls\n", Package->DisplayName);
    ok(PackageFileExists(Package), "%ls is missing\n", Package->File);
    if (ExitCode != 0)
        return;

    if (!RunTool(L"uninstall --id PeterPawlowski.foobar2000 -e --source winget --silent --disable-interactivity", &ExitCode))
        return;
    ok(ExitCode == 2, "uninstall returned 0x%08lx, not the exit code 2 of the foobar2000 uninstaller:\n%s\n", ExitCode, Output);
    ok(WaitForRemoval(Package), "%ls is still installed after uninstall\n", Package->Id);

    if (RunTool(L"list --id PeterPawlowski.foobar2000 -e --source winget", &ExitCode))
        ok(ExitCode != 0, "list still finds %ls:\n%s\n", Package->Id, Output);
}

START_TEST(portable)
{
    TestPackage(&PortablePackage);
}

START_TEST(wix)
{
    TestPackage(&WixPackage);
}

typedef struct _UPGRADE_PACKAGE
{
    PCWSTR Id;
    PCWSTR DisplayName;
    PCWSTR OldVersion;
    PCWSTR Directory;
    PCWSTR Alias;
} UPGRADE_PACKAGE;

static const UPGRADE_PACKAGE UpgradePackages[] =
{
    { L"jqlang.jq", L"jq", L"1.8.1", L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Packages\\jqlang.jq_Microsoft.Winget.Source_8wekyb3d8bbwe",
      L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\jq.exe" },
    { L"sharkdp.fd", L"fd", L"10.4.2", L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Packages\\sharkdp.fd_Microsoft.Winget.Source_8wekyb3d8bbwe",
      L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\fd.exe" },
};

static BOOL
InstalledVersion(const UPGRADE_PACKAGE *Package, PWSTR Version, DWORD VersionSize)
{
    Version[0] = L'\0';
    return ArpFind(Package->DisplayName, TRUE, Version, VersionSize);
}

static BOOL
InstallVersion(const UPGRADE_PACKAGE *Package, PCWSTR Version)
{
    WCHAR Arguments[512], Installed[64];
    DWORD ExitCode;

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"install --id %s -e --source winget --version %s --silent --accept-package-agreements --disable-interactivity",
                     Package->Id, Version);
    if (!RunTool(Arguments, &ExitCode))
        return FALSE;
    ok(ExitCode == 0, "install %ls %ls returned 0x%08lx:\n%s\n", Package->Id, Version, ExitCode, Output);
    ok(InstalledVersion(Package, Installed, sizeof(Installed)) && wcscmp(Installed, Version) == 0,
       "%ls is installed as version '%ls', not %ls\n", Package->Id, Installed, Version);
    return ExitCode == 0;
}

static void
UninstallPackage(PCWSTR Id)
{
    WCHAR Arguments[512];
    DWORD ExitCode;

    StringCchPrintfW(Arguments, _countof(Arguments), L"uninstall --id %s -e --source winget --silent --disable-interactivity", Id);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "uninstall %ls returned 0x%08lx:\n%s\n", Id, ExitCode, Output);
}

static BOOL
PackagesInstalled(void)
{
    WCHAR Version[64];
    ULONG i;

    for (i = 0; i < _countof(UpgradePackages); i++)
    {
        if (InstalledVersion(&UpgradePackages[i], Version, sizeof(Version)))
            return TRUE;
    }
    return FALSE;
}

static BOOL
SourceAvailable(PCWSTR Id)
{
    WCHAR Arguments[256];
    DWORD ExitCode;

    StringCchPrintfW(Arguments, _countof(Arguments), L"search --id %s -e --source winget", Id);
    if (!RunTool(Arguments, &ExitCode))
        return FALSE;
    if (ExitCode != 0)
        skip("the winget source is unavailable: 0x%08lx\n%s\n", ExitCode, Output);
    return ExitCode == 0;
}

static ULONG
LockDirectory(PCWSTR Directory, HANDLE *Handles, ULONG Capacity, ULONG Count)
{
    WCHAR Pattern[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*", Directory);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return Count;
    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Directory, Data.cFileName);
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            Count = LockDirectory(Path, Handles, Capacity, Count);
        else if (Count < Capacity)
        {
            Handles[Count] = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
            if (Handles[Count] != INVALID_HANDLE_VALUE)
                Count++;
        }
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Count;
}

START_TEST(upgrade)
{
    const UPGRADE_PACKAGE *Package = &UpgradePackages[0];
    WCHAR Arguments[512], Version[64];
    DWORD ExitCode;

    if (PackagesInstalled())
    {
        skip("an upgrade test package is already installed\n");
        return;
    }
    if (!SourceAvailable(Package->Id) || !InstallVersion(Package, Package->OldVersion))
        return;

    if (RunTool(L"upgrade --source winget", &ExitCode))
    {
        ok(ExitCode == 0, "upgrade list returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(OutputContains(Package->Id), "upgrade list does not name %ls:\n%s\n", Package->Id, Output);
    }

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"upgrade --id %s -e --source winget --silent --accept-package-agreements --disable-interactivity", Package->Id);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "upgrade returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(InstalledVersion(Package, Version, sizeof(Version)), "%ls is no longer installed\n", Package->Id);
    ok(wcscmp(Version, Package->OldVersion) != 0, "%ls is still version %ls\n", Package->Id, Version);

    StringCchPrintfW(Arguments, _countof(Arguments), L"upgrade --id %s -e --source winget", Package->Id);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode != 0, "upgrade still finds an upgrade for %ls:\n%s\n", Package->Id, Output);

    if (RunTool(L"upgrade --all --version 1.0 --source winget", &ExitCode))
        ok(ExitCode != 0, "upgrade --all --version was accepted:\n%s\n", Output);

    UninstallPackage(Package->Id);
}

START_TEST(upgradeall)
{
    WCHAR Directory[MAX_PATH], Version[64];
    HANDLE Handles[64];
    ULONG Locked, Count, i, j;
    DWORD ExitCode;

    if (PackagesInstalled())
    {
        skip("an upgrade test package is already installed\n");
        return;
    }
    if (!SourceAvailable(UpgradePackages[0].Id))
        return;

    for (Locked = 0; Locked < _countof(UpgradePackages); Locked++)
    {
        for (i = 0; i < _countof(UpgradePackages); i++)
        {
            if (!InstallVersion(&UpgradePackages[i], UpgradePackages[i].OldVersion))
                return;
        }

        ExpandEnvironmentStringsW(UpgradePackages[Locked].Directory, Directory, _countof(Directory));
        Count = LockDirectory(Directory, Handles, _countof(Handles), 0);
        ok(Count != 0, "nothing to lock in %ls\n", Directory);

        if (RunTool(L"upgrade --all --source winget --silent --accept-package-agreements --disable-interactivity", &ExitCode))
            ok(ExitCode != 0, "upgrade --all succeeded with %ls locked:\n%s\n", UpgradePackages[Locked].Id, Output);

        for (j = 0; j < Count; j++)
            CloseHandle(Handles[j]);

        for (i = 0; i < _countof(UpgradePackages); i++)
        {
            ok(InstalledVersion(&UpgradePackages[i], Version, sizeof(Version)), "%ls is no longer installed\n", UpgradePackages[i].Id);
            if (i == Locked)
                ok(wcscmp(Version, UpgradePackages[i].OldVersion) == 0, "locked %ls changed to version %ls\n", UpgradePackages[i].Id, Version);
            else
                ok(wcscmp(Version, UpgradePackages[i].OldVersion) != 0, "%ls was not upgraded with %ls locked:\n%s\n",
                   UpgradePackages[i].Id, UpgradePackages[Locked].Id, Output);
        }

        for (i = 0; i < _countof(UpgradePackages); i++)
            UninstallPackage(UpgradePackages[i].Id);
    }
}

static ULONG
CountEntries(PCWSTR Directory, PWSTR Name, DWORD NameSize)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    ULONG Count = 0;

    StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*", Directory);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        if (!Count)
            StringCchCopyW(Name, NameSize, Data.cFileName);
        Count++;
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return Count;
}

static BOOL
UserFileIntact(PCWSTR Path)
{
    char Buffer[32] = "";
    DWORD Read = 0;
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Buffer, sizeof(Buffer) - 1, &Read, NULL);
    CloseHandle(File);
    return Read == 8 && !memcmp(Buffer, "settings", 8);
}

START_TEST(portablefiles)
{
    WCHAR Directory[MAX_PATH], UserFile[MAX_PATH], Alias[MAX_PATH], Arguments[512], Version[64], Name[MAX_PATH];
    const UPGRADE_PACKAGE *Package;
    HANDLE File;
    DWORD ExitCode, Written;
    ULONG i;

    if (PackagesInstalled())
    {
        skip("an upgrade test package is already installed\n");
        return;
    }
    if (!SourceAvailable(UpgradePackages[0].Id))
        return;

    for (i = 0; i < _countof(UpgradePackages); i++)
    {
        Package = &UpgradePackages[i];
        if (!InstallVersion(Package, Package->OldVersion))
            return;
        ExpandEnvironmentStringsW(Package->Directory, Directory, _countof(Directory));
        ExpandEnvironmentStringsW(Package->Alias, Alias, _countof(Alias));
        StringCchPrintfW(UserFile, _countof(UserFile), L"%s\\lntget-user.ini", Directory);
        File = CreateFileW(UserFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "cannot create %ls: %lu\n", UserFile, GetLastError());
        if (File == INVALID_HANDLE_VALUE)
            return;
        WriteFile(File, "settings", 8, &Written, NULL);
        CloseHandle(File);

        StringCchPrintfW(Arguments, _countof(Arguments),
                         L"upgrade --id %s -e --source winget --silent --accept-package-agreements --disable-interactivity", Package->Id);
        if (RunTool(Arguments, &ExitCode))
            ok(ExitCode == 0, "upgrade %ls returned 0x%08lx:\n%s\n", Package->Id, ExitCode, Output);
        ok(InstalledVersion(Package, Version, sizeof(Version)) && wcscmp(Version, Package->OldVersion) != 0,
           "%ls is version '%ls' after the upgrade\n", Package->Id, Version);
        ok(UserFileIntact(UserFile), "the upgrade of %ls removed or changed %ls\n", Package->Id, UserFile);
        ok(GetFileAttributesW(Alias) != INVALID_FILE_ATTRIBUTES, "%ls is missing after the upgrade\n", Alias);

        UninstallPackage(Package->Id);
        ok(!InstalledVersion(Package, Version, sizeof(Version)), "%ls is still installed\n", Package->Id);
        ok(GetFileAttributesW(Alias) == INVALID_FILE_ATTRIBUTES, "%ls remains after the uninstall\n", Alias);
        ok(UserFileIntact(UserFile), "the uninstall of %ls removed or changed %ls\n", Package->Id, UserFile);
        Name[0] = L'\0';
        ok(CountEntries(Directory, Name, _countof(Name)) == 1 && !_wcsicmp(Name, L"lntget-user.ini"),
           "%ls holds more than the user file after the uninstall (first entry '%ls')\n", Directory, Name);
        DeleteFileW(UserFile);
        RemoveDirectoryW(Directory);
    }
}

static void
CloseProcesses(PCWSTR ImageName)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot, Process;
    BOOL More;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return;
    for (More = Process32FirstW(Snapshot, &Entry); More; More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, ImageName))
            continue;
        trace("closing %ls (%lu) before the uninstall\n", ImageName, Entry.th32ProcessID);
        Process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        TerminateProcess(Process, 0);
        WaitForSingleObject(Process, 5000);
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);
}

START_TEST(dependency)
{
    static const PACKAGE Package = { L"bluemars.ClipX", L"nullsoft", NULL, L"ClipX", L"%ProgramFiles%\\ClipX\\clipx.exe" };
    WCHAR Arguments[512];
    SYSTEM_INFO System;
    PCWSTR Dependency;
    DWORD ExitCode;

    GetNativeSystemInfo(&System);
    if (System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 || System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64)
        Dependency = L"Microsoft.VCRedist.2015+.x64";
    else if (System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL)
        Dependency = L"Microsoft.VCRedist.2015+.x86";
    else
    {
        skip("%ls has no installer for this architecture\n", Package.Id);
        return;
    }
    if (ArpHasDisplayName(Package.DisplayName) || PackageFileExists(&Package))
    {
        skip("%ls is already installed\n", Package.Id);
        return;
    }
    if (!SourceAvailable(Package.Id))
        return;

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"install --id %s -e --source winget --version 2.0.0.1 --silent --accept-package-agreements --disable-interactivity",
                     Package.Id);
    if (!RunTool(Arguments, &ExitCode))
        return;
    ok(ExitCode == 0, "install returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(OutputContains(Dependency), "install output does not name the dependency %ls:\n%s\n", Dependency, Output);
    ok(ArpHasDisplayName(Package.DisplayName), "no installed application named %ls\n", Package.DisplayName);
    ok(PackageFileExists(&Package), "%ls is missing\n", Package.File);

    StringCchPrintfW(Arguments, _countof(Arguments), L"list --id %s -e --source winget", Dependency);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "the dependency %ls is not installed: 0x%08lx\n%s\n", Dependency, ExitCode, Output);
    if (!ArpHasDisplayName(Package.DisplayName))
        return;

    CloseProcesses(L"clipx.exe");
    UninstallPackage(Package.Id);
}

START_TEST(agreements)
{
    static const PCWSTR Id = L"Microsoft.RemoteHelp";
    WCHAR Arguments[512];
    DWORD ExitCode;

    if (ArpHasDisplayName(L"Remote Help"))
    {
        skip("%ls is already installed\n", Id);
        return;
    }
    if (!SourceAvailable(Id))
        return;

    StringCchPrintfW(Arguments, _countof(Arguments), L"show --id %s -e --source winget --version 5.2.1210.0", Id);
    if (RunTool(Arguments, &ExitCode))
    {
        ok(ExitCode == 0, "show returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(OutputContains(L"End User License Agreement (EULA)"), "show output does not name the agreement label:\n%s\n", Output);
        ok(OutputContains(L"https://learn.microsoft.com/en-us/legal/remote-help/microsoft-remote-help-license-terms"),
           "show output does not name the agreement URL:\n%s\n", Output);
    }

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"install --id %s -e --source winget --version 5.2.1210.0 --silent --disable-interactivity", Id);
    if (RunTool(Arguments, &ExitCode))
    {
        ok(ExitCode != 0, "install without accepting the agreements returned 0:\n%s\n", Output);
        ok(!ArpHasDisplayName(L"Remote Help"), "%ls was installed without accepting its agreements\n", Id);
    }
}

static void
RemoveDirectoryFiles(PCWSTR Directory)
{
    WCHAR Pattern[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*", Directory);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Directory, Data.cFileName);
            DeleteFileW(Path);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Directory);
}

START_TEST(options)
{
    WCHAR Temp[MAX_PATH], Directory[MAX_PATH], Pattern[MAX_PATH], Arguments[1024];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    DWORD ExitCode;

    if (ArpHasDisplayName(WixPackage.DisplayName) || PackageFileExists(&WixPackage))
    {
        skip("%ls is already installed\n", WixPackage.Id);
        return;
    }
    if (!RunTool(L"search --id 7zip.7zip -e -s winget --accept-source-agreements", &ExitCode))
        return;
    ok(ExitCode == 0, "search with -s and --accept-source-agreements returned 0x%08lx:\n%s\n", ExitCode, Output);
    if (ExitCode != 0)
        return;
    ok(OutputContains(WixPackage.Id), "search output does not name %ls:\n%s\n", WixPackage.Id, Output);

    GetTempPathW(_countof(Temp), Temp);
    StringCchPrintfW(Directory, _countof(Directory), L"%slntopt%lu", Temp, GetCurrentProcessId());
    ok(CreateDirectoryW(Directory, NULL), "cannot create %ls: %lu\n", Directory, GetLastError());
    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"download --id 7zip.7zip -e -s winget -a x64 --installer-type wix -d \"%s\" --accept-source-agreements --accept-package-agreements",
                     Directory);
    if (RunTool(Arguments, &ExitCode))
    {
        ok(ExitCode == 0, "download with -a and -d returned 0x%08lx:\n%s\n", ExitCode, Output);
        StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*.msi", Directory);
        Find = FindFirstFileW(Pattern, &Data);
        ok(Find != INVALID_HANDLE_VALUE, "no installer was downloaded to %ls\n", Directory);
        if (Find != INVALID_HANDLE_VALUE)
            FindClose(Find);
    }
    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"download --id 7zip.7zip -e -s winget -a arm64 --installer-type exe -d \"%s\" --accept-source-agreements --accept-package-agreements",
                     Directory);
    if (RunTool(Arguments, &ExitCode))
    {
        ok(ExitCode == 0, "download for another architecture returned 0x%08lx:\n%s\n", ExitCode, Output);
        StringCchPrintfW(Pattern, _countof(Pattern), L"%s\\*.exe", Directory);
        Find = FindFirstFileW(Pattern, &Data);
        ok(Find != INVALID_HANDLE_VALUE, "no arm64 installer was downloaded to %ls\n", Directory);
        if (Find != INVALID_HANDLE_VALUE)
            FindClose(Find);
    }
    RemoveDirectoryFiles(Directory);
    if (RunTool(L"show --id 7zip.7zip -e -s winget -a arm64 --installer-type exe --disable-interactivity", &ExitCode))
    {
        ok(ExitCode == 0, "show for another architecture returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(strstr(Output, "-arm64.exe") != NULL, "show did not select the arm64 installer:\n%s\n", Output);
    }

    if (!RunTool(L"install --id 7zip.7zip -e -s winget --installer-type wix -h --accept-source-agreements --accept-package-agreements --disable-interactivity", &ExitCode))
        return;
    ok(ExitCode == 0, "install with -h returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(ArpHasDisplayName(WixPackage.DisplayName), "no installed application named %ls\n", WixPackage.DisplayName);
    if (!ArpHasDisplayName(WixPackage.DisplayName))
        return;

    if (!RunTool(L"uninstall --id 7zip.7zip -e -s winget -h --accept-source-agreements --disable-interactivity", &ExitCode))
        return;
    ok(ExitCode == 0, "uninstall with -h returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(WaitForRemoval(&WixPackage), "%ls is still installed after uninstall\n", WixPackage.Id);
}

#define LOCK_WAIT_TEXT "Waiting for another install/uninstall to complete"
#define LOCK_WAIT_TIMEOUT (5 * 60 * 1000)

typedef struct _TOOL_RUN
{
    PROCESS_INFORMATION Process;
    WCHAR OutputPath[MAX_PATH];
} TOOL_RUN;

static BOOL
StartTool(PCWSTR Arguments, TOOL_RUN *Run)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    WCHAR Directory[MAX_PATH], CommandLine[2048];
    STARTUPINFOW Startup = { sizeof(Startup) };
    HANDLE File, Null;
    BOOL Started;

    ZeroMemory(Run, sizeof(*Run));
    GetTempPathW(_countof(Directory), Directory);
    if (!GetTempFileNameW(Directory, L"lnl", 0, Run->OutputPath))
        return FALSE;
    File = CreateFileW(Run->OutputPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Null = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Inherit, OPEN_EXISTING, 0, NULL);
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" %s", GetTool(), Arguments);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = Null;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    Started = CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Run->Process);
    ok(Started, "CreateProcess(%ls) failed with %lu\n", CommandLine, GetLastError());
    if (Null != INVALID_HANDLE_VALUE)
        CloseHandle(Null);
    CloseHandle(File);
    if (!Started)
        DeleteFileW(Run->OutputPath);
    return Started;
}

static void
ReadToolOutput(TOOL_RUN *Run)
{
    HANDLE File;
    DWORD Read = 0;

    Output[0] = '\0';
    File = CreateFileW(Run->OutputPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    ReadFile(File, Output, sizeof(Output) - 1, &Read, NULL);
    Output[Read] = '\0';
    CloseHandle(File);
}

static BOOL
WaitForToolOutput(TOOL_RUN *Run, PCSTR Text, DWORD Timeout)
{
    DWORD Start = GetTickCount();

    for (;;)
    {
        ReadToolOutput(Run);
        if (strstr(Output, Text))
            return TRUE;
        if (WaitForSingleObject(Run->Process.hProcess, 0) == WAIT_OBJECT_0 || GetTickCount() - Start > Timeout)
        {
            ReadToolOutput(Run);
            return strstr(Output, Text) != NULL;
        }
        Sleep(250);
    }
}

static DWORD
FinishTool(TOOL_RUN *Run)
{
    DWORD Wait, ExitCode = 0xFFFFFFFF;

    Wait = WaitForSingleObject(Run->Process.hProcess, TOOL_TIMEOUT);
    ok(Wait == WAIT_OBJECT_0, "the tool did not finish: %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        TerminateProcess(Run->Process.hProcess, ERROR_TIMEOUT);
    GetExitCodeProcess(Run->Process.hProcess, &ExitCode);
    CloseHandle(Run->Process.hThread);
    CloseHandle(Run->Process.hProcess);
    ReadToolOutput(Run);
    DeleteFileW(Run->OutputPath);
    return ExitCode;
}

static void
RunWhileLocked(HANDLE Lock, PCWSTR Arguments, BOOL Install, PCSTR WingetMarker)
{
    PCSTR Marker = wcsstr(GetTool(), L"winget") ? WingetMarker : LOCK_WAIT_TEXT;
    const PACKAGE *Package = &WixPackage;
    TOOL_RUN Run;
    DWORD ExitCode;
    BOOL Waited, Present;

    ok(WaitForSingleObject(Lock, 0) == WAIT_OBJECT_0, "cannot take the install lock\n");
    if (!StartTool(Arguments, &Run))
    {
        ReleaseMutex(Lock);
        return;
    }
    Waited = WaitForToolOutput(&Run, Marker, LOCK_WAIT_TIMEOUT);
    ok(Waited, "%ls did not print '%s':\n%s\n", Arguments, Marker, Output);
    Sleep(5000);
    ok(WaitForSingleObject(Run.Process.hProcess, 0) == WAIT_TIMEOUT, "%ls finished while the install lock was held:\n%s\n", Arguments, Output);
    Present = ArpHasDisplayName(Package->DisplayName) || PackageFileExists(Package);
    ok(Present != Install, "%ls changed %ls while the install lock was held\n", Arguments, Package->Id);
    ok(ReleaseMutex(Lock), "cannot release the install lock: %lu\n", GetLastError());
    ExitCode = FinishTool(&Run);
    ok(ExitCode == 0, "%ls returned 0x%08lx:\n%s\n", Arguments, ExitCode, Output);
    if (Install)
        ok(ArpHasDisplayName(Package->DisplayName), "no installed application named %ls\n", Package->DisplayName);
    else
        ok(WaitForRemoval(Package), "%ls is still installed after uninstall\n", Package->Id);
}

static DWORD WINAPI
AbandonLock(LPVOID Parameter)
{
    return WaitForSingleObject((HANDLE)Parameter, 0);
}

START_TEST(installlock)
{
    static const WCHAR Install[] = L"install --id 7zip.7zip -e --source winget --installer-type wix --silent --accept-package-agreements --disable-interactivity";
    static const WCHAR Uninstall[] = L"uninstall --id 7zip.7zip -e --source winget --silent --disable-interactivity";
    HANDLE Lock, Thread;
    DWORD ExitCode, Result = WAIT_FAILED;

    if (ArpHasDisplayName(WixPackage.DisplayName) || PackageFileExists(&WixPackage))
    {
        skip("%ls is already installed\n", WixPackage.Id);
        return;
    }
    if (!SourceAvailable(WixPackage.Id))
        return;
    Lock = CreateMutexW(NULL, FALSE, L"WinGetCrossProcessInstallLock");
    ok(Lock != NULL, "CreateMutex failed with %lu\n", GetLastError());
    if (!Lock)
        return;

    RunWhileLocked(Lock, Install, TRUE, "Successfully verified installer hash");
    if (ArpHasDisplayName(WixPackage.DisplayName))
        RunWhileLocked(Lock, Uninstall, FALSE, "Found 7-Zip");

    Thread = CreateThread(NULL, 0, AbandonLock, Lock, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &Result);
        CloseHandle(Thread);
    }
    ok(Result == WAIT_OBJECT_0, "the thread did not take the install lock: %lu\n", Result);
    if (RunTool(Install, &ExitCode))
    {
        ok(ExitCode == 0, "install after an abandoned lock returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(!strstr(Output, LOCK_WAIT_TEXT), "install waited for an abandoned lock:\n%s\n", Output);
        ok(ArpHasDisplayName(WixPackage.DisplayName), "no installed application named %ls\n", WixPackage.DisplayName);
    }
    if (ArpHasDisplayName(WixPackage.DisplayName))
    {
        UninstallPackage(WixPackage.Id);
        ok(WaitForRemoval(&WixPackage), "%ls is still installed after uninstall\n", WixPackage.Id);
    }
    CloseHandle(Lock);
}

#define MSIX_PUBLISHER_ID L"3m4fkjhr2ab88"
#define MSIX_FIRST L"LntGet.Test_1.2.0.0_neutral__" MSIX_PUBLISHER_ID
#define MSIX_SECOND L"LntGet.OtherPackagedApplication_3.0.0.4_neutral__" MSIX_PUBLISHER_ID

static void
CheckRegistered(PCWSTR FullName, BOOL Expected)
{
    BOOL Registered;
    HRESULT hr = QueryRegisteredPackage(FullName, &Registered);

    ok(hr == S_OK, "the query of %ls returned 0x%08lx\n", FullName, hr);
    ok(Registered == Expected, "%ls is %sregistered\n", FullName, Registered ? "" : "not ");
}

static BOOL
NotFound(DWORD ExitCode)
{
    return wcsstr(GetTool(), L"winget") ? ExitCode != 0 : ExitCode == ERROR_NOT_FOUND;
}

START_TEST(msix)
{
    WCHAR First[MAX_PATH], Second[MAX_PATH], Base[MAX_PATH];
    DWORD ExitCode;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    ExpandEnvironmentStringsW(L"%ProgramData%", Base, _countof(Base));
    StringCchPrintfW(First, _countof(First), L"%s\\lntget-msix-%lu-1", Base, GetCurrentProcessId());
    StringCchPrintfW(Second, _countof(Second), L"%s\\lntget-msix-%lu-2", Base, GetCurrentProcessId());

    if (RunTool(L"list --name \"LntGet Packaged Test\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
        ok(NotFound(ExitCode), "list finds a package that is not registered:\n%s\n", Output);

    hr = RegisterTestPackage(First, "LntGet.Test", "1.2.0.0", "LntGet Packaged Test");
    ok(SUCCEEDED(hr), "registering the first package returned 0x%08lx\n", hr);
    if (hr != S_OK)
        goto Exit;
    hr = RegisterTestPackage(Second, "LntGet.OtherPackagedApplication", "3.0.0.4", "LntGet Other Test");
    ok(hr == S_OK, "registering the second package returned 0x%08lx\n", hr);
    if (hr != S_OK)
        goto Cleanup;
    CheckRegistered(MSIX_FIRST, TRUE);
    CheckRegistered(MSIX_SECOND, TRUE);

    if (RunTool(L"list --name \"LntGet Packaged Test\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
    {
        ok(ExitCode == 0, "list returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(OutputContains(L"LntGet Packaged Test"), "list output has no display name:\n%s\n", Output);
        ok(OutputContains(L"MSIX\\" MSIX_FIRST), "list output has no identifier:\n%s\n", Output);
        ok(OutputContains(L" 1.2.0.0 "), "list output has no version:\n%s\n", Output);
        ok(!OutputContains(L"LntGet.Other"), "list output has the other package:\n%s\n", Output);
    }
    if (RunTool(L"list --id \"MSIX\\" MSIX_SECOND L"\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
    {
        ok(ExitCode == 0, "list by identifier returned 0x%08lx:\n%s\n", ExitCode, Output);
        ok(OutputContains(L"LntGet Other Test"), "list output has no second package:\n%s\n", Output);
        ok(OutputContains(L"MSIX\\" MSIX_SECOND), "list output has no complete identifier:\n%s\n", Output);
    }

    if (RunTool(L"upgrade --name \"LntGet Packaged Test\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
        ok(wcsstr(GetTool(), L"winget") ? ExitCode != 0 : ExitCode == ERROR_NOT_SUPPORTED, "upgrade returned 0x%08lx:\n%s\n", ExitCode, Output);
    CheckRegistered(MSIX_FIRST, TRUE);

    if (RunTool(L"uninstall --name \"LntGet Packaged Test\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
        ok(ExitCode == 0, "uninstall returned 0x%08lx:\n%s\n", ExitCode, Output);
    CheckRegistered(MSIX_FIRST, FALSE);
    CheckRegistered(MSIX_SECOND, TRUE);
    if (RunTool(L"list --name \"LntGet Packaged Test\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
        ok(NotFound(ExitCode), "list still finds the package:\n%s\n", Output);
    if (RunTool(L"uninstall --name \"LntGet Packaged Test\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
        ok(NotFound(ExitCode), "a removed package was uninstalled again:\n%s\n", Output);
    CheckRegistered(MSIX_SECOND, TRUE);

    if (RunTool(L"uninstall --id \"MSIX\\" MSIX_SECOND L"\" -e --accept-source-agreements --disable-interactivity", &ExitCode))
        ok(ExitCode == 0, "uninstall by identifier returned 0x%08lx:\n%s\n", ExitCode, Output);
    CheckRegistered(MSIX_SECOND, FALSE);

    RemoveRegisteredPackage(MSIX_SECOND);
    DeleteTestPackage(Second);
Cleanup:
    RemoveRegisteredPackage(MSIX_FIRST);
    DeleteTestPackage(First);
Exit:
    CoUninitialize();
}

#define MSIX_BOTH L"LntGet.Both_1.0.0.0_neutral__" MSIX_PUBLISHER_ID
#define TRACKING_KEY L"Software\\LiberNT\\lntget\\Installed\\"

static LONG
CreateClassicEntry(PCWSTR KeyPath)
{
    static const WCHAR Name[] = L"LntGet Classic Both";
    WCHAR Command[512];
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, KeyPath, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error)
        return Error;
    StringCchPrintfW(Command, _countof(Command), L"reg.exe delete \"HKCU\\%s\" /f", KeyPath);
    Error = RegSetValueExW(Key, L"DisplayName", 0, REG_SZ, (const BYTE *)Name, sizeof(Name));
    if (!Error)
        Error = RegSetValueExW(Key, L"UninstallString", 0, REG_SZ, (const BYTE *)Command, (lstrlenW(Command) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    return Error;
}

static LONG
CreateTrackingRecord(PCWSTR KeyPath, PCWSTR ClassicKeyName)
{
    static const PCWSTR Architectures[] = { L"X86", L"X64", L"Arm", L"Arm64", L"Riscv64" };
    WCHAR Identities[1024];
    PWSTR End = Identities;
    size_t Remaining = _countof(Identities);
    HKEY Key;
    LONG Error;
    UINT i;

    for (i = 0; i < _countof(Architectures); i++)
    {
        StringCchPrintfExW(End, Remaining, &End, &Remaining, 0, L"ARP\\User\\%s\\%s", Architectures[i], ClassicKeyName);
        End++;
        Remaining--;
    }
    StringCchPrintfExW(End, Remaining, &End, &Remaining, 0, L"MSIX\\" MSIX_BOTH);
    End[1] = L'\0';
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, KeyPath, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error)
        return Error;
    Error = RegSetValueExW(Key, L"Arp", 0, REG_MULTI_SZ, (const BYTE *)Identities, (DWORD)((End + 2 - Identities) * sizeof(WCHAR)));
    RegCloseKey(Key);
    return Error;
}

static BOOL
FindListedIdentifier(PCSTR Name, PSTR Identifier, size_t Size)
{
    char Prefix[128];
    PCSTR Start, End;

    StringCchPrintfA(Prefix, _countof(Prefix), "  %s [", Name);
    Start = strstr(Output, Prefix);
    if (!Start)
        return FALSE;
    Start += strlen(Prefix);
    End = strchr(Start, ']');
    return End && SUCCEEDED(StringCchCopyNA(Identifier, Size, Start, End - Start));
}

static BOOL
KeyExists(PCWSTR KeyPath)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, KeyPath, 0, KEY_QUERY_VALUE, &Key))
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

START_TEST(msixclassic)
{
    WCHAR Directory[MAX_PATH], Base[MAX_PATH], ClassicName[64], ClassicPath[256], TrackingPath[256], Arguments[512];
    char ClassicId[256] = "", PackagedId[256] = "";
    DWORD ExitCode;
    HRESULT hr;
    LONG Error;

    if (wcsstr(GetTool(), L"winget"))
    {
        skip("the installation record belongs to lntget\n");
        return;
    }
    StringCchPrintfW(ClassicName, _countof(ClassicName), L"LntGetBoth%lu", GetCurrentProcessId());
    StringCchPrintfW(ClassicPath, _countof(ClassicPath), L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%s", ClassicName);
    StringCchPrintfW(TrackingPath, _countof(TrackingPath), TRACKING_KEY L"LntGet.Both%lu", GetCurrentProcessId());
    ExpandEnvironmentStringsW(L"%ProgramData%", Base, _countof(Base));
    StringCchPrintfW(Directory, _countof(Directory), L"%s\\lntget-msixclassic-%lu", Base, GetCurrentProcessId());

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    hr = RegisterTestPackage(Directory, "LntGet.Both", "1.0.0.0", "LntGet Packaged Both");
    ok(SUCCEEDED(hr), "registering the package returned 0x%08lx\n", hr);
    if (hr != S_OK)
    {
        CoUninitialize();
        return;
    }
    Error = CreateClassicEntry(ClassicPath);
    if (!Error)
        Error = CreateTrackingRecord(TrackingPath, ClassicName);
    ok(Error == ERROR_SUCCESS, "the classic program was not registered: %ld\n", Error);
    if (Error)
        goto Cleanup;

    StringCchPrintfW(Arguments, _countof(Arguments), L"upgrade --id LntGet.Both%lu -e", GetCurrentProcessId());
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == ERROR_NOT_FOUND && OutputContains(L"no applicable upgrade found for LntGet Classic Both"),
           "upgrade returned 0x%08lx:\n%s\n", ExitCode, Output);

    StringCchPrintfW(Arguments, _countof(Arguments), L"uninstall --id LntGet.Both%lu -e", GetCurrentProcessId());
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == ERROR_MORE_DATA, "uninstall returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(KeyExists(ClassicPath), "the classic program was removed\n");
    CheckRegistered(MSIX_BOTH, TRUE);
    ok(FindListedIdentifier("LntGet Classic Both", ClassicId, _countof(ClassicId)), "the classic program is not listed:\n%s\n", Output);
    ok(FindListedIdentifier("LntGet Packaged Both", PackagedId, _countof(PackagedId)), "the package is not listed:\n%s\n", Output);

    StringCchPrintfW(Arguments, _countof(Arguments), L"uninstall --id \"%S\" -e", ClassicId);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "uninstalling the classic program returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(!KeyExists(ClassicPath), "the classic program is still registered\n");
    CheckRegistered(MSIX_BOTH, TRUE);

    Error = CreateClassicEntry(ClassicPath);
    ok(Error == ERROR_SUCCESS, "the classic program was not registered again: %ld\n", Error);
    StringCchPrintfW(Arguments, _countof(Arguments), L"uninstall --id \"%S\" -e", PackagedId);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "uninstalling the package returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(KeyExists(ClassicPath), "the classic program was removed with the package\n");
    CheckRegistered(MSIX_BOTH, FALSE);

    StringCchPrintfW(Arguments, _countof(Arguments), L"uninstall --id LntGet.Both%lu -e", GetCurrentProcessId());
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "uninstalling the only program left returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(!KeyExists(ClassicPath), "the last program is still registered\n");

Cleanup:
    RegDeleteKeyW(HKEY_CURRENT_USER, ClassicPath);
    RegDeleteKeyW(HKEY_CURRENT_USER, TrackingPath);
    RemoveRegisteredPackage(MSIX_BOTH);
    DeleteTestPackage(Directory);
    CoUninitialize();
}
