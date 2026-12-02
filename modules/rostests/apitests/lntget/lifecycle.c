/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the package lifecycle of lntget, or of winget through LNTGET_TOOL
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <apitest.h>
#include <windows.h>
#include <bcrypt.h>
#include <strsafe.h>
#include <stdlib.h>
#include <string.h>
#include <tlhelp32.h>

#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif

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

static BOOL
UserPathEntry(PCWSTR Name, PWSTR Entry, DWORD EntrySize)
{
    static WCHAR Value[32767];
    DWORD Size = sizeof(Value);
    PWSTR Part, Next;
    SIZE_T NameLength = wcslen(Name), Index;

    if (RegGetValueW(HKEY_CURRENT_USER, L"Environment", L"Path", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                     NULL, Value, &Size) != ERROR_SUCCESS)
        return FALSE;
    for (Part = Value; Part; Part = Next)
    {
        Next = wcschr(Part, L';');
        if (Next)
            *Next++ = L'\0';
        for (Index = 0; Part[Index]; Index++)
        {
            if (!_wcsnicmp(Part + Index, Name, NameLength))
                return ExpandEnvironmentStringsW(Part, Entry, EntrySize) != 0;
        }
    }
    return FALSE;
}

START_TEST(portablepath)
{
    static const WCHAR Id[] = L"MartinStorsjo.LLVM-MinGW.UCRT";
    static const WCHAR DisplayName[] = L"LLVM MinGW";
    WCHAR Arguments[512], Directory[MAX_PATH], Path[MAX_PATH];
    DWORD ExitCode;

    if (ArpHasDisplayName(DisplayName))
    {
        skip("%ls is already installed\n", Id);
        return;
    }
    if (!SourceAvailable(Id))
        return;
    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"install --id %s -e --source winget --silent --accept-package-agreements --disable-interactivity", Id);
    if (!RunTool(Arguments, &ExitCode))
        return;
    ok(ExitCode == 0, "install %ls returned 0x%08lx:\n%s\n", Id, ExitCode, Output);
    ok(ArpHasDisplayName(DisplayName), "no installed application named %ls\n", DisplayName);
    Directory[0] = L'\0';
    ok(UserPathEntry(L"\\MartinStorsjo.LLVM-MinGW.UCRT_", Directory, _countof(Directory)),
       "the user PATH has no directory of %ls\n", Id);
    StringCchPrintfW(Path, _countof(Path), L"%s\\aarch64-w64-mingw32-clang.exe", Directory);
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls is missing\n", Path);
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Microsoft\\WinGet\\Links\\aarch64-w64-mingw32-clang.exe", Path, _countof(Path));
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%ls was created\n", Path);

    UninstallPackage(Id);
    ok(!ArpHasDisplayName(DisplayName), "%ls is still installed\n", Id);
    ok(!UserPathEntry(L"\\MartinStorsjo.LLVM-MinGW.UCRT_", Directory, _countof(Directory)),
       "the user PATH still has %ls\n", Directory);
}

typedef struct _USER_PATH_SNAPSHOT
{
    BOOL Existed;
    DWORD Type;
    BYTE *Data;
    DWORD Size;
} USER_PATH_SNAPSHOT;

static BOOL
ReadUserPathSnapshot(USER_PATH_SNAPSHOT *Snapshot)
{
    HKEY Key = NULL;
    LONG Result;
    DWORD Type = REG_NONE;
    DWORD Size = 0;

    ZeroMemory(Snapshot, sizeof(*Snapshot));
    Result = RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_QUERY_VALUE, &Key);
    if (Result == ERROR_FILE_NOT_FOUND)
        return TRUE;
    if (Result != ERROR_SUCCESS)
        return FALSE;
    Result = RegQueryValueExW(Key, L"Path", NULL, &Type, NULL, &Size);
    if (Result == ERROR_FILE_NOT_FOUND)
    {
        RegCloseKey(Key);
        return TRUE;
    }
    if (Result != ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        return FALSE;
    }
    if (Size > 0)
    {
        Snapshot->Data = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Snapshot->Data)
        {
            RegCloseKey(Key);
            return FALSE;
        }
        Result = RegQueryValueExW(Key, L"Path", NULL, &Type, Snapshot->Data, &Size);
        if (Result != ERROR_SUCCESS)
        {
            HeapFree(GetProcessHeap(), 0, Snapshot->Data);
            Snapshot->Data = NULL;
            RegCloseKey(Key);
            return FALSE;
        }
    }
    RegCloseKey(Key);
    Snapshot->Existed = TRUE;
    Snapshot->Type = Type;
    Snapshot->Size = Size;
    return TRUE;
}

static void
FreeUserPathSnapshot(USER_PATH_SNAPSHOT *Snapshot)
{
    if (Snapshot->Data)
        HeapFree(GetProcessHeap(), 0, Snapshot->Data);
    ZeroMemory(Snapshot, sizeof(*Snapshot));
}

static BOOL
RestoreUserPathSnapshot(const USER_PATH_SNAPSHOT *Snapshot)
{
    HKEY Key = NULL;
    LONG Result;
    DWORD_PTR Ignored = 0;

    Result = RegOpenKeyExW(HKEY_CURRENT_USER, L"Environment", 0, KEY_SET_VALUE, &Key);
    if (Result == ERROR_FILE_NOT_FOUND && !Snapshot->Existed)
        return TRUE;
    if (Result == ERROR_FILE_NOT_FOUND)
        Result = RegCreateKeyExW(HKEY_CURRENT_USER, L"Environment", 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Result != ERROR_SUCCESS)
        return FALSE;
    if (!Snapshot->Existed)
    {
        Result = RegDeleteValueW(Key, L"Path");
        if (Result == ERROR_FILE_NOT_FOUND)
            Result = ERROR_SUCCESS;
    }
    else
    {
        static const BYTE Empty = 0;
        Result = RegSetValueExW(Key, L"Path", 0, Snapshot->Type,
                                Snapshot->Data ? Snapshot->Data : &Empty, Snapshot->Size);
    }
    RegCloseKey(Key);
    if (Result != ERROR_SUCCESS)
        return FALSE;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment",
                        SMTO_ABORTIFHUNG, 5000, &Ignored);
    return TRUE;
}

static BOOL
UserPathMatchesSnapshot(const USER_PATH_SNAPSHOT *Expected)
{
    USER_PATH_SNAPSHOT Actual;
    BOOL Matches = FALSE;

    if (!ReadUserPathSnapshot(&Actual))
        return FALSE;
    if (Actual.Existed == Expected->Existed)
    {
        if (!Expected->Existed)
            Matches = TRUE;
        else if (Actual.Type == Expected->Type && Actual.Size == Expected->Size &&
                 (Expected->Size == 0 || memcmp(Actual.Data, Expected->Data, Expected->Size) == 0))
            Matches = TRUE;
    }
    FreeUserPathSnapshot(&Actual);
    return Matches;
}

static BOOL
FindUserArpByPackageId(PCWSTR PackageId, PWSTR ProductCode, DWORD ProductCodeChars,
                       PWSTR Version, DWORD VersionSize, DWORD *AddedToPath)
{
    WCHAR SubKey[256], Value[256];
    DWORD Index, SubKeyLength, ValueSize, DwordValue, DwordSize;
    HKEY Uninstall;
    BOOL Found = FALSE;

    if (ProductCode && ProductCodeChars)
        ProductCode[0] = L'\0';
    if (Version && VersionSize >= sizeof(WCHAR))
        Version[0] = L'\0';
    if (AddedToPath)
        *AddedToPath = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0,
                      KEY_READ, &Uninstall) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        SubKeyLength = _countof(SubKey);
        if (RegEnumKeyExW(Uninstall, Index, SubKey, &SubKeyLength, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        ValueSize = sizeof(Value);
        if (RegGetValueW(Uninstall, SubKey, L"WinGetPackageIdentifier", RRF_RT_REG_SZ, NULL, Value, &ValueSize) != ERROR_SUCCESS)
            continue;
        if (_wcsicmp(Value, PackageId) != 0)
            continue;
        Found = TRUE;
        if (ProductCode && ProductCodeChars)
            StringCchCopyW(ProductCode, ProductCodeChars, SubKey);
        if (Version && VersionSize)
        {
            DWORD LocalSize = VersionSize;
            if (RegGetValueW(Uninstall, SubKey, L"DisplayVersion", RRF_RT_REG_SZ, NULL, Version, &LocalSize) != ERROR_SUCCESS)
                Version[0] = L'\0';
        }
        if (AddedToPath)
        {
            DwordValue = 0;
            DwordSize = sizeof(DwordValue);
            if (RegGetValueW(Uninstall, SubKey, L"InstallDirectoryAddedToPath", RRF_RT_REG_DWORD, NULL, &DwordValue, &DwordSize) == ERROR_SUCCESS)
                *AddedToPath = DwordValue;
        }
    }
    RegCloseKey(Uninstall);
    return Found;
}

static BOOL
IsProcessElevated(void)
{
    HANDLE Token = NULL;
    TOKEN_ELEVATION Elevation;
    DWORD Returned = 0;
    BOOL Elevated = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    if (GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Returned))
        Elevated = Elevation.TokenIsElevated != 0;
    CloseHandle(Token);
    return Elevated;
}

static BOOL
CanCreateSymlink(PCWSTR Directory)
{
    WCHAR Target[MAX_PATH], Link[MAX_PATH];
    HANDLE File;
    BOOL Created;

    StringCchPrintfW(Target, _countof(Target), L"%s\\probe-target.tmp", Directory);
    StringCchPrintfW(Link, _countof(Link), L"%s\\probe-link.tmp", Directory);
    File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    Created = CreateSymbolicLinkW(Link, Target, SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE);
    DeleteFileW(Link);
    DeleteFileW(Target);
    return Created;
}

static DWORD
ComputeCrc32(const BYTE *Data, DWORD Size)
{
    DWORD Crc = 0xFFFFFFFF;
    DWORD Index, Bit;

    for (Index = 0; Index < Size; Index++)
    {
        Crc ^= Data[Index];
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc >> 1) ^ (0xEDB88320u & (DWORD)(-(LONG)(Crc & 1)));
    }
    return ~Crc;
}

static void
WriteLe16(BYTE *Out, WORD Value)
{
    Out[0] = (BYTE)(Value & 0xFF);
    Out[1] = (BYTE)((Value >> 8) & 0xFF);
}

static void
WriteLe32(BYTE *Out, DWORD Value)
{
    Out[0] = (BYTE)(Value & 0xFF);
    Out[1] = (BYTE)((Value >> 8) & 0xFF);
    Out[2] = (BYTE)((Value >> 16) & 0xFF);
    Out[3] = (BYTE)((Value >> 24) & 0xFF);
}

static BOOL
BuildStoredZip(PCSTR EntryName, const BYTE *Content, DWORD ContentSize, BYTE **OutBytes, DWORD *OutSize)
{
    DWORD NameLen = (DWORD)strlen(EntryName);
    DWORD LocalSize = 30 + NameLen + ContentSize;
    DWORD CentralSize = 46 + NameLen;
    DWORD TotalSize = LocalSize + CentralSize + 22;
    DWORD Crc = ComputeCrc32(Content, ContentSize);
    BYTE *Zip;
    BYTE *Cursor;

    Zip = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, TotalSize);
    if (!Zip)
        return FALSE;

    Cursor = Zip;
    WriteLe32(Cursor + 0, 0x04034B50);
    WriteLe16(Cursor + 4, 20);
    WriteLe16(Cursor + 12, 0x21);
    WriteLe32(Cursor + 14, Crc);
    WriteLe32(Cursor + 18, ContentSize);
    WriteLe32(Cursor + 22, ContentSize);
    WriteLe16(Cursor + 26, (WORD)NameLen);
    memcpy(Cursor + 30, EntryName, NameLen);
    memcpy(Cursor + 30 + NameLen, Content, ContentSize);

    Cursor = Zip + LocalSize;
    WriteLe32(Cursor + 0, 0x02014B50);
    WriteLe16(Cursor + 4, 20);
    WriteLe16(Cursor + 6, 20);
    WriteLe16(Cursor + 14, 0x21);
    WriteLe32(Cursor + 16, Crc);
    WriteLe32(Cursor + 20, ContentSize);
    WriteLe32(Cursor + 24, ContentSize);
    WriteLe16(Cursor + 28, (WORD)NameLen);
    memcpy(Cursor + 46, EntryName, NameLen);

    Cursor = Zip + LocalSize + CentralSize;
    WriteLe32(Cursor + 0, 0x06054B50);
    WriteLe16(Cursor + 8, 1);
    WriteLe16(Cursor + 10, 1);
    WriteLe32(Cursor + 12, CentralSize);
    WriteLe32(Cursor + 16, LocalSize);

    *OutBytes = Zip;
    *OutSize = TotalSize;
    return TRUE;
}

static BOOL
ComputeSha256Hex(const BYTE *Data, DWORD Size, char Hex[65])
{
    static const char Digits[] = "0123456789abcdef";
    BCRYPT_ALG_HANDLE Algorithm = NULL;
    BCRYPT_HASH_HANDLE Hash = NULL;
    BYTE *Object = NULL;
    BYTE Digest[32];
    DWORD ObjectSize = 0, Returned = 0, Index;
    NTSTATUS Status;
    BOOL Ok = FALSE;

    Status = BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    if (!BCRYPT_SUCCESS(Status))
        return FALSE;
    Status = BCryptGetProperty(Algorithm, BCRYPT_OBJECT_LENGTH, (PUCHAR)&ObjectSize, sizeof(ObjectSize), &Returned, 0);
    if (BCRYPT_SUCCESS(Status))
    {
        Object = HeapAlloc(GetProcessHeap(), 0, ObjectSize);
        if (Object)
            Status = BCryptCreateHash(Algorithm, &Hash, Object, ObjectSize, NULL, 0, 0);
        else
            Status = (NTSTATUS)0xC0000017;
    }
    if (BCRYPT_SUCCESS(Status))
        Status = BCryptHashData(Hash, (PUCHAR)Data, Size, 0);
    if (BCRYPT_SUCCESS(Status))
        Status = BCryptFinishHash(Hash, Digest, sizeof(Digest), 0);
    if (BCRYPT_SUCCESS(Status))
    {
        for (Index = 0; Index < sizeof(Digest); Index++)
        {
            Hex[Index * 2] = Digits[Digest[Index] >> 4];
            Hex[Index * 2 + 1] = Digits[Digest[Index] & 0xF];
        }
        Hex[64] = '\0';
        Ok = TRUE;
    }
    if (Hash)
        BCryptDestroyHash(Hash);
    if (Object)
        HeapFree(GetProcessHeap(), 0, Object);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    return Ok;
}

static BOOL
WriteUtf8File(PCWSTR Path, PCSTR Text)
{
    HANDLE File;
    DWORD Length = (DWORD)strlen(Text), Written = 0;
    BOOL Ok;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Text, Length, &Written, NULL) && Written == Length;
    CloseHandle(File);
    return Ok;
}

typedef struct _ZIP_HTTP_SERVER
{
    SOCKET ListenSocket;
    HANDLE Thread;
    const BYTE *Data;
    DWORD Size;
    USHORT Port;
    BOOL WsaStarted;
    volatile LONG Stop;
} ZIP_HTTP_SERVER;

static void
SendAllBytes(SOCKET Socket, const BYTE *Data, DWORD Size)
{
    DWORD Sent = 0;

    while (Sent < Size)
    {
        int Chunk = send(Socket, (const char *)(Data + Sent), (int)(Size - Sent), 0);
        if (Chunk <= 0)
            break;
        Sent += (DWORD)Chunk;
    }
}

static DWORD WINAPI
ZipHttpServerProc(LPVOID Parameter)
{
    ZIP_HTTP_SERVER *Server = (ZIP_HTTP_SERVER *)Parameter;
    char Request[1024], Header[256];

    while (!InterlockedCompareExchange(&Server->Stop, 0, 0))
    {
        SOCKET Client = accept(Server->ListenSocket, NULL, NULL);
        DWORD Timeout = 5000;
        int HeaderLength;

        if (Client == INVALID_SOCKET)
            break;
        setsockopt(Client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout));
        recv(Client, Request, sizeof(Request), 0);
        HeaderLength = 0;
        if (SUCCEEDED(StringCchPrintfA(Header, sizeof(Header),
                                       "HTTP/1.1 200 OK\r\n"
                                       "Content-Type: application/zip\r\n"
                                       "Content-Length: %lu\r\n"
                                       "Connection: close\r\n\r\n",
                                       Server->Size)))
            HeaderLength = (int)strlen(Header);
        if (HeaderLength > 0)
        {
            SendAllBytes(Client, (const BYTE *)Header, (DWORD)HeaderLength);
            SendAllBytes(Client, Server->Data, Server->Size);
        }
        shutdown(Client, SD_SEND);
        closesocket(Client);
    }
    return 0;
}

static BOOL
StartZipHttpServer(ZIP_HTTP_SERVER *Server, const BYTE *Data, DWORD Size)
{
    WSADATA Wsa;
    struct sockaddr_in Address;
    int AddressLength = sizeof(Address);

    ZeroMemory(Server, sizeof(*Server));
    Server->ListenSocket = INVALID_SOCKET;
    Server->Data = Data;
    Server->Size = Size;
    if (WSAStartup(MAKEWORD(2, 2), &Wsa) != 0)
        return FALSE;
    Server->WsaStarted = TRUE;
    Server->ListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Server->ListenSocket == INVALID_SOCKET)
        goto Fail;
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = 0;
    if (bind(Server->ListenSocket, (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR ||
        getsockname(Server->ListenSocket, (struct sockaddr *)&Address, &AddressLength) == SOCKET_ERROR ||
        listen(Server->ListenSocket, 8) == SOCKET_ERROR)
        goto Fail;
    Server->Port = ntohs(Address.sin_port);
    Server->Thread = CreateThread(NULL, 0, ZipHttpServerProc, Server, 0, NULL);
    if (!Server->Thread)
        goto Fail;
    return TRUE;

Fail:
    if (Server->ListenSocket != INVALID_SOCKET)
    {
        closesocket(Server->ListenSocket);
        Server->ListenSocket = INVALID_SOCKET;
    }
    if (Server->WsaStarted)
    {
        WSACleanup();
        Server->WsaStarted = FALSE;
    }
    return FALSE;
}

static void
StopZipHttpServer(ZIP_HTTP_SERVER *Server)
{
    InterlockedExchange(&Server->Stop, 1);
    if (Server->ListenSocket != INVALID_SOCKET)
    {
        closesocket(Server->ListenSocket);
        Server->ListenSocket = INVALID_SOCKET;
    }
    if (Server->Thread)
    {
        WaitForSingleObject(Server->Thread, 5000);
        CloseHandle(Server->Thread);
        Server->Thread = NULL;
    }
    if (Server->WsaStarted)
    {
        WSACleanup();
        Server->WsaStarted = FALSE;
    }
}

START_TEST(portablepathtransition)
{
    static const char Payload[] = "lntget portable transition payload";
    USER_PATH_SNAPSHOT OriginalPath;
    WCHAR TempRoot[MAX_PATH], TempDir[MAX_PATH], V1Path[MAX_PATH], V2Path[MAX_PATH];
    WCHAR PackageId[128], Alias[64], LinkPath[MAX_PATH], PackageMarker[160];
    WCHAR ProductCode[256], Version[64], Directory[MAX_PATH], BinPath[MAX_PATH], Arguments[1024];
    char EntryName[96], PackageIdA[128], AliasA[64], Sha256[65], Manifest[2048];
    BYTE *ZipBytes = NULL;
    DWORD ZipSize = 0, ExitCode = 0, AddedToPath = 0, Pid, Tick;
    ZIP_HTTP_SERVER Server;
    BOOL ServerStarted = FALSE, EnabledLocalManifest = FALSE, EnabledScanOverride = FALSE;
    BOOL HasScanOverride = FALSE, UseScanOverride = FALSE, Elevated, HasOriginalPath;
    SIZE_T DirLength;

    HasOriginalPath = ReadUserPathSnapshot(&OriginalPath);
    ok(HasOriginalPath, "cannot read the user PATH before the test\n");
    if (!wcsstr(GetTool(), L"winget"))
    {
        if (RunTool(L"selftest", &ExitCode))
            ok(ExitCode == 0, "lntget selftest returned 0x%08lx:\n%s\n", ExitCode, Output);
        if (HasOriginalPath)
            ok(UserPathMatchesSnapshot(&OriginalPath), "lntget selftest modified the user PATH\n");
        FreeUserPathSnapshot(&OriginalPath);
        return;
    }

    ZeroMemory(&Server, sizeof(Server));
    ProductCode[0] = L'\0';
    TempDir[0] = L'\0';
    V1Path[0] = L'\0';
    V2Path[0] = L'\0';

    if (!RunTool(L"settings export", &ExitCode) || ExitCode != 0)
    {
        skip("winget settings export failed: 0x%08lx\n%s\n", ExitCode, Output);
        goto Cleanup;
    }
    Elevated = IsProcessElevated();
    HasScanOverride = strstr(Output, "\"LocalArchiveMalwareScanOverride\":true") != NULL;
    if (!strstr(Output, "\"LocalManifestFiles\":true"))
    {
        if (!Elevated || !RunTool(L"settings --enable LocalManifestFiles", &ExitCode) || ExitCode != 0)
        {
            skip("winget LocalManifestFiles setting is disabled\n");
            goto Cleanup;
        }
        EnabledLocalManifest = TRUE;
    }

    Pid = GetCurrentProcessId();
    Tick = GetTickCount();
    GetTempPathW(_countof(TempRoot), TempRoot);
    StringCchPrintfW(TempDir, _countof(TempDir), L"%slntpt-%lu-%lu", TempRoot, Pid, Tick);
    if (!CreateDirectoryW(TempDir, NULL))
    {
        ok(FALSE, "cannot create %ls: %lu\n", TempDir, GetLastError());
        TempDir[0] = L'\0';
        goto Cleanup;
    }
    if (!CanCreateSymlink(TempDir))
    {
        skip("creating symbolic links requires Developer Mode or elevation\n");
        goto Cleanup;
    }

    StringCchPrintfW(PackageId, _countof(PackageId), L"LiberNT.ApiTest.PathTransition.%lu.%lu", Pid, Tick);
    StringCchPrintfW(Alias, _countof(Alias), L"lntget-trans-%lu.exe", Pid);
    StringCchPrintfA(PackageIdA, sizeof(PackageIdA), "LiberNT.ApiTest.PathTransition.%lu.%lu", Pid, Tick);
    StringCchPrintfA(AliasA, sizeof(AliasA), "lntget-trans-%lu.exe", Pid);
    StringCchPrintfA(EntryName, sizeof(EntryName), "bin/%s", AliasA);

    if (!BuildStoredZip(EntryName, (const BYTE *)Payload, sizeof(Payload) - 1, &ZipBytes, &ZipSize))
    {
        ok(FALSE, "cannot build the portable fixture zip\n");
        goto Cleanup;
    }
    if (!ComputeSha256Hex(ZipBytes, ZipSize, Sha256))
    {
        ok(FALSE, "cannot hash the portable fixture zip\n");
        goto Cleanup;
    }
    if (!StartZipHttpServer(&Server, ZipBytes, ZipSize))
    {
        ok(FALSE, "cannot start the local fixture HTTP server\n");
        goto Cleanup;
    }
    ServerStarted = TRUE;

    StringCchPrintfW(V1Path, _countof(V1Path), L"%s\\v1.yaml", TempDir);
    StringCchPrintfW(V2Path, _countof(V2Path), L"%s\\v2.yaml", TempDir);
    StringCchPrintfA(Manifest, sizeof(Manifest),
                     "PackageIdentifier: %s\n"
                     "PackageVersion: 1.0.0\n"
                     "PackageLocale: en-US\n"
                     "Publisher: LiberNT Test\n"
                     "PackageName: LiberNT PathTransition Test\n"
                     "License: MIT\n"
                     "ShortDescription: Portable transition test v1\n"
                     "InstallerType: zip\n"
                     "NestedInstallerType: portable\n"
                     "NestedInstallerFiles:\n"
                     "  - RelativeFilePath: bin\\%s\n"
                     "Installers:\n"
                     "  - Architecture: neutral\n"
                     "    InstallerUrl: http://127.0.0.1:%u/pkg.zip\n"
                     "    InstallerSha256: %s\n"
                     "ManifestType: singleton\n"
                     "ManifestVersion: 1.10.0\n",
                     PackageIdA, AliasA, Server.Port, Sha256);
    if (!WriteUtf8File(V1Path, Manifest))
    {
        ok(FALSE, "cannot write %ls\n", V1Path);
        goto Cleanup;
    }
    StringCchPrintfA(Manifest, sizeof(Manifest),
                     "PackageIdentifier: %s\n"
                     "PackageVersion: 2.0.0\n"
                     "PackageLocale: en-US\n"
                     "Publisher: LiberNT Test\n"
                     "PackageName: LiberNT PathTransition Test\n"
                     "License: MIT\n"
                     "ShortDescription: Portable transition test v2\n"
                     "InstallerType: zip\n"
                     "NestedInstallerType: portable\n"
                     "ArchiveBinariesDependOnPath: true\n"
                     "NestedInstallerFiles:\n"
                     "  - RelativeFilePath: bin\\%s\n"
                     "Installers:\n"
                     "  - Architecture: neutral\n"
                     "    InstallerUrl: http://127.0.0.1:%u/pkg.zip\n"
                     "    InstallerSha256: %s\n"
                     "ManifestType: singleton\n"
                     "ManifestVersion: 1.10.0\n",
                     PackageIdA, AliasA, Server.Port, Sha256);
    if (!WriteUtf8File(V2Path, Manifest))
    {
        ok(FALSE, "cannot write %ls\n", V2Path);
        goto Cleanup;
    }

    StringCchPrintfW(Arguments, _countof(Arguments), L"%%LOCALAPPDATA%%\\Microsoft\\WinGet\\Links\\%s", Alias);
    ExpandEnvironmentStringsW(Arguments, LinkPath, _countof(LinkPath));
    StringCchPrintfW(PackageMarker, _countof(PackageMarker), L"\\%s_", PackageId);

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"install -m \"%s\" --silent --accept-package-agreements --accept-source-agreements --disable-interactivity",
                     V1Path);
    if (!RunTool(Arguments, &ExitCode))
        goto Cleanup;
    if (ExitCode != 0 && strstr(Output, "--ignore-local-archive-malware-scan"))
    {
        if (!HasScanOverride && Elevated && RunTool(L"settings --enable LocalArchiveMalwareScanOverride", &ExitCode) && ExitCode == 0)
            EnabledScanOverride = TRUE;
        if (!HasScanOverride && !EnabledScanOverride)
        {
            skip("winget archive malware scan rejected the fixture and LocalArchiveMalwareScanOverride is disabled\n");
            goto Cleanup;
        }
        UseScanOverride = TRUE;
        StringCchPrintfW(Arguments, _countof(Arguments),
                         L"install -m \"%s\" --ignore-local-archive-malware-scan --silent --accept-package-agreements --accept-source-agreements --disable-interactivity",
                         V1Path);
        if (!RunTool(Arguments, &ExitCode))
            goto Cleanup;
    }

    ok(ExitCode == 0, "v1 install returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(FindUserArpByPackageId(PackageId, ProductCode, _countof(ProductCode), Version, sizeof(Version), &AddedToPath) &&
       wcscmp(Version, L"1.0.0") == 0,
       "v1 ARP registration mismatch (product='%ls', version='%ls')\n", ProductCode, Version);
    ok(GetFileAttributesW(LinkPath) != INVALID_FILE_ATTRIBUTES, "v1 command link %ls was not created\n", LinkPath);
    Directory[0] = L'\0';
    ok(!UserPathEntry(PackageMarker, Directory, _countof(Directory)),
       "v1 symlink install unexpectedly added %ls to user PATH\n", Directory);
    if (ExitCode != 0 || !ProductCode[0])
        goto Cleanup;

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"upgrade -m \"%s\"%s --silent --accept-package-agreements --accept-source-agreements --disable-interactivity",
                     V2Path, UseScanOverride ? L" --ignore-local-archive-malware-scan" : L"");
    if (!RunTool(Arguments, &ExitCode))
        goto Cleanup;
    ok(ExitCode == 0, "v2 upgrade returned 0x%08lx:\n%s\n", ExitCode, Output);
    ok(FindUserArpByPackageId(PackageId, ProductCode, _countof(ProductCode), Version, sizeof(Version), &AddedToPath) &&
       wcscmp(Version, L"2.0.0") == 0,
       "v2 ARP registration mismatch (product='%ls', version='%ls')\n", ProductCode, Version);
    ok(AddedToPath == 1, "InstallDirectoryAddedToPath was %lu after v2 upgrade\n", AddedToPath);
    ok(GetFileAttributesW(LinkPath) == INVALID_FILE_ATTRIBUTES, "old command link %ls remained after v2 upgrade\n", LinkPath);
    Directory[0] = L'\0';
    ok(UserPathEntry(PackageMarker, Directory, _countof(Directory)),
       "user PATH has no package directory for %ls after v2 upgrade\n", PackageId);
    DirLength = wcslen(Directory);
    while (DirLength > 3 && Directory[DirLength - 1] == L'\\')
        Directory[--DirLength] = L'\0';
    StringCchPrintfW(BinPath, _countof(BinPath), L"%s\\%s", Directory, Alias);
    ok(GetFileAttributesW(BinPath) != INVALID_FILE_ATTRIBUTES, "%ls is missing after v2 upgrade\n", BinPath);

    StringCchPrintfW(Arguments, _countof(Arguments),
                     L"uninstall --product-code \"%s\" --silent --disable-interactivity", ProductCode);
    if (RunTool(Arguments, &ExitCode))
        ok(ExitCode == 0, "uninstall %ls returned 0x%08lx:\n%s\n", ProductCode, ExitCode, Output);
    ok(!FindUserArpByPackageId(PackageId, ProductCode, _countof(ProductCode), Version, sizeof(Version), NULL),
       "%ls is still registered after uninstall\n", PackageId);
    ok(GetFileAttributesW(LinkPath) == INVALID_FILE_ATTRIBUTES, "%ls remained after uninstall\n", LinkPath);
    ProductCode[0] = L'\0';

Cleanup:
    if (ProductCode[0])
    {
        StringCchPrintfW(Arguments, _countof(Arguments),
                         L"uninstall --product-code \"%s\" --silent --disable-interactivity", ProductCode);
        RunTool(Arguments, &ExitCode);
    }
    if (ServerStarted)
        StopZipHttpServer(&Server);
    if (ZipBytes)
        HeapFree(GetProcessHeap(), 0, ZipBytes);
    if (V1Path[0])
        DeleteFileW(V1Path);
    if (V2Path[0])
        DeleteFileW(V2Path);
    if (TempDir[0])
        RemoveDirectoryW(TempDir);
    if (HasOriginalPath)
    {
        if (!UserPathMatchesSnapshot(&OriginalPath))
            ok(RestoreUserPathSnapshot(&OriginalPath), "cannot restore the user PATH after cleanup\n");
        ok(UserPathMatchesSnapshot(&OriginalPath), "user PATH was not restored after cleanup\n");
    }
    if (EnabledScanOverride)
        RunTool(L"settings --disable LocalArchiveMalwareScanOverride", &ExitCode);
    if (EnabledLocalManifest)
        RunTool(L"settings --disable LocalManifestFiles", &ExitCode);
    FreeUserPathSnapshot(&OriginalPath);
}
