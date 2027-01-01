/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how the shell starts the RunOnce entries of the user when it starts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <tlhelp32.h>
#include "boundedchild.h"

#define CURRENT_VERSION_KEY L"Software\\Microsoft\\Windows\\CurrentVersion"
#define RUN_KEY CURRENT_VERSION_KEY L"\\Run"
#define RUNONCE_KEY CURRENT_VERSION_KEY L"\\RunOnce"
#define SAVED_KEY L"Software\\LiberNT\\Tests\\AutostartUser"
#define HANG_LIMIT_MS 120000

enum
{
    EntryOnce,
    EntryKeepFirst,
    EntryKeepSecond,
    EntryCount
};

static const PCWSTR EntryNames[EntryCount] = { L"LntAutoOnce", L"!LntAutoKeepFirst", L"!LntAutoKeepSecond" };

typedef HRESULT(WINAPI *PFN_SESSION_KEY)(REGSAM, PHKEY);

static const struct
{
    HKEY Root;
    REGSAM View;
} RunLists[] = { { HKEY_CURRENT_USER, 0 }, { HKEY_LOCAL_MACHINE, 0 }, { HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY } };

typedef struct _AUTO_ENTRY
{
    BOOL Ran;
    BOOL ValuePresent;
    DWORD ProcessId;
    DWORD ParentId;
    WCHAR Parent[MAX_PATH];
} AUTO_ENTRY;

typedef struct _AUTO_SHARED
{
    AUTO_ENTRY Entry[EntryCount];
} AUTO_SHARED;

static HANDLE Section, Release, Started[EntryCount];
static AUTO_SHARED *Shared;

static BOOL
OpenShared(VOID)
{
    WCHAR Name[64];
    int Index;

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), L"LntAutoShared");
    Release = CreateEventW(NULL, TRUE, FALSE, L"LntAutoRelease");
    Shared = Section ? MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
    for (Index = 0; Index < EntryCount; Index++)
    {
        StringCchPrintfW(Name, _countof(Name), L"LntAutoStarted%d", Index);
        Started[Index] = CreateEventW(NULL, TRUE, FALSE, Name);
        if (!Started[Index])
            return FALSE;
    }
    return Shared && Release;
}

static VOID
CloseShared(VOID)
{
    int Index;

    if (Shared)
        UnmapViewOfFile(Shared);
    if (Section)
        CloseHandle(Section);
    if (Release)
        CloseHandle(Release);
    for (Index = 0; Index < EntryCount; Index++)
    {
        if (Started[Index])
            CloseHandle(Started[Index]);
        Started[Index] = NULL;
    }
    Shared = NULL;
    Section = Release = NULL;
}

static DWORD
ParentOf(DWORD ProcessId, PWSTR Name, DWORD Size)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W Process = { sizeof(Process) };
    DWORD Parent = 0;
    BOOL Found;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    for (Found = Process32FirstW(Snapshot, &Process); Found; Found = Process32NextW(Snapshot, &Process))
    {
        if (Process.th32ProcessID == ProcessId)
            Parent = Process.th32ParentProcessID;
    }
    for (Found = Name && Parent && Process32FirstW(Snapshot, &Process); Found; Found = Process32NextW(Snapshot, &Process))
    {
        if (Process.th32ProcessID == Parent)
            StringCchCopyW(Name, Size, PathFindFileNameW(Process.szExeFile));
    }
    CloseHandle(Snapshot);
    return Parent;
}

static BOOL
ValueExists(PCWSTR Path, PCWSTR Value)
{
    BOOL Exists;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_QUERY_VALUE, &Key))
        return FALSE;
    Exists = !RegQueryValueExW(Key, Value, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Exists;
}

static VOID
RunEntry(int Index)
{
    AUTO_ENTRY *Entry;

    if (Index < 0 || Index >= EntryCount || !OpenShared())
        ExitProcess(1);
    Entry = &Shared->Entry[Index];
    Entry->ValuePresent = ValueExists(RUNONCE_KEY, EntryNames[Index]);
    Entry->ProcessId = GetCurrentProcessId();
    Entry->ParentId = ParentOf(Entry->ProcessId, Entry->Parent, _countof(Entry->Parent));
    Entry->Ran = TRUE;
    SetEvent(Started[Index]);
    if (Index != EntryOnce)
        WaitForSingleObject(Release, INFINITE);
    ExitProcess(0);
}

static PCSTR
ChildPart(VOID)
{
    char **Arguments;

    return winetest_get_mainargs(&Arguments) > 2 ? Arguments[2] : "";
}

static BOOL
CheckEntryCommand(VOID)
{
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) < 4 || strcmp(Arguments[2], "entry") != 0)
        return FALSE;
    RunEntry(atoi(Arguments[3]));
    return TRUE;
}

static BOOL
SetEntry(int Index)
{
    WCHAR Program[MAX_PATH], Command[MAX_PATH + 40];
    LSTATUS Status;

    GetModuleFileNameW(NULL, Program, _countof(Program));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\" AutostartUser entry %d", Program, Index);
    Status = RegSetKeyValueW(HKEY_CURRENT_USER, RUNONCE_KEY, EntryNames[Index], REG_SZ, Command,
                             (lstrlenW(Command) + 1) * sizeof(WCHAR));
    ok(Status == ERROR_SUCCESS, "Writing %ls failed with %ld\n", EntryNames[Index], Status);
    return Status == ERROR_SUCCESS;
}

static VOID
DeleteEntries(VOID)
{
    int Index;

    for (Index = 0; Index < EntryCount; Index++)
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUNONCE_KEY, EntryNames[Index]);
}

static BOOL
KeyHasValues(PCWSTR Path)
{
    DWORD Values = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, Path, 0, KEY_QUERY_VALUE, &Key))
        return FALSE;
    RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Values != 0;
}

static VOID
ClearValues(HKEY Key)
{
    WCHAR Name[MAX_PATH];
    DWORD Length;

    for (;;)
    {
        Length = _countof(Name);
        if (RegEnumValueW(Key, 0, Name, &Length, NULL, NULL, NULL, NULL) || RegDeleteValueW(Key, Name))
            break;
    }
}

static BOOL
SaveRunList(UINT List)
{
    HKEY Saved, Run;
    DWORD Disposition;
    LSTATUS Status;

    Status = RegCreateKeyExW(RunLists[List].Root, SAVED_KEY, 0, NULL, 0, KEY_ALL_ACCESS | RunLists[List].View, NULL,
                             &Saved, &Disposition);
    if (Status)
    {
        skip("Saving the startup entries failed with %ld\n", Status);
        return FALSE;
    }
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Saved);
        skip("The startup entries of an earlier run are still saved under %ls\n", SAVED_KEY);
        return FALSE;
    }
    Status = RegCreateKeyExW(RunLists[List].Root, RUN_KEY, 0, NULL, 0, KEY_ALL_ACCESS | RunLists[List].View, NULL,
                             &Run, NULL);
    if (!Status)
    {
        Status = RegCopyTreeW(Run, NULL, Saved);
        if (!Status)
            ClearValues(Run);
        RegCloseKey(Run);
    }
    RegCloseKey(Saved);
    ok(Status == ERROR_SUCCESS, "Saving the startup entries failed with %ld\n", Status);
    if (Status)
        RegDeleteKeyExW(RunLists[List].Root, SAVED_KEY, RunLists[List].View, 0);
    return Status == ERROR_SUCCESS;
}

static VOID
RestoreRunList(UINT List)
{
    HKEY Saved, Run;
    LSTATUS Status;

    Status = RegOpenKeyExW(RunLists[List].Root, SAVED_KEY, 0, KEY_READ | RunLists[List].View, &Saved);
    if (Status)
        return;
    Status = RegCreateKeyExW(RunLists[List].Root, RUN_KEY, 0, NULL, 0, KEY_ALL_ACCESS | RunLists[List].View, NULL,
                             &Run, NULL);
    if (!Status)
    {
        Status = RegCopyTreeW(Saved, NULL, Run);
        RegCloseKey(Run);
    }
    RegCloseKey(Saved);
    ok(Status == ERROR_SUCCESS, "Restoring the startup entries failed with %ld\n", Status);
    if (!Status)
        ok_long(RegDeleteKeyExW(RunLists[List].Root, SAVED_KEY, RunLists[List].View, 0), ERROR_SUCCESS);
}

static VOID
ForgetStartup(VOID)
{
    PFN_SESSION_KEY SessionKey = (PFN_SESSION_KEY)GetProcAddress(LoadLibraryW(L"shell32.dll"), (LPCSTR)723);
    HKEY Key;

    if (SessionKey && SUCCEEDED(SessionKey(KEY_WRITE, &Key)))
    {
        RegDeleteKeyW(Key, L"StartupHasBeenRun");
        RegCloseKey(Key);
    }
}

static BOOL
StopShell(VOID)
{
    HWND Window = GetShellWindow();
    DWORD ProcessId = 0;
    HANDLE Shell;
    BOOL Stopped;

    if (!Window)
        return TRUE;
    GetWindowThreadProcessId(Window, &ProcessId);
    Shell = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, ProcessId);
    ok(Shell != NULL, "The shell (pid %lu) could not be opened: %lu\n", ProcessId, GetLastError());
    if (!Shell)
        return FALSE;
    Stopped = TerminateProcess(Shell, 1);
    ok(Stopped, "The shell could not be stopped: %lu\n", GetLastError());
    if (Stopped)
        WaitForSingleObject(Shell, INFINITE);
    CloseHandle(Shell);
    return Stopped;
}

static HANDLE
StartShell(VOID)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 4];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    GetWindowsDirectoryW(Path, _countof(Path));
    PathAppendW(Path, L"explorer.exe");
    StringCchPrintfW(Command, _countof(Command), L"\"%s\"", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "Starting explorer.exe failed with %lu\n", GetLastError());
        return NULL;
    }
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

static BOOL
WaitStarted(int Index, HANDLE Shell)
{
    HANDLE Handles[2] = { Started[Index], Shell };
    DWORD Wait = WaitForMultipleObjects(Shell ? 2 : 1, Handles, FALSE, INFINITE);

    ok(Wait == WAIT_OBJECT_0, "The shell ended before it started %ls\n", EntryNames[Index]);
    return Wait == WAIT_OBJECT_0;
}

static BOOL
WaitDeleted(int Index, HANDLE Shell)
{
    HANDLE Changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE Handles[2] = { Changed, Shell };
    BOOL Deleted = FALSE;
    HKEY Key;

    if (!Changed || RegOpenKeyExW(HKEY_CURRENT_USER, RUNONCE_KEY, 0, KEY_NOTIFY | KEY_QUERY_VALUE, &Key))
    {
        if (Changed)
            CloseHandle(Changed);
        return FALSE;
    }
    for (;;)
    {
        if (RegNotifyChangeKeyValue(Key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, Changed, TRUE))
            break;
        if (RegQueryValueExW(Key, EntryNames[Index], NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND)
        {
            Deleted = TRUE;
            break;
        }
        if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0)
            break;
    }
    RegCloseKey(Key);
    CloseHandle(Changed);
    ok(Deleted, "The shell did not delete %ls\n", EntryNames[Index]);
    return Deleted;
}

static VOID
RunScenario(VOID)
{
    HANDLE Launched = NULL, Shell = NULL;
    DWORD ShellId;
    UINT List;
    int Index;

    if (!OpenShared())
    {
        ok(FALSE, "Opening the shared objects failed with %lu\n", GetLastError());
        CloseShared();
        return;
    }
    for (List = 0; List < _countof(RunLists); List++)
    {
        if (!SaveRunList(List))
            goto Done;
    }
    for (Index = 0; Index < EntryCount; Index++)
    {
        if (!SetEntry(Index))
            goto Done;
    }
    if (!StopShell())
        goto Done;
    ForgetStartup();
    Launched = StartShell();
    if (!Launched || !WaitStarted(EntryOnce, NULL))
        goto Done;
    ShellId = Shared->Entry[EntryOnce].ParentId;
    ok(!lstrcmpiW(Shared->Entry[EntryOnce].Parent, L"explorer.exe"), "%ls was started by %ls\n",
       EntryNames[EntryOnce], Shared->Entry[EntryOnce].Parent);
    ok(!Shared->Entry[EntryOnce].ValuePresent, "%ls still existed while it ran\n", EntryNames[EntryOnce]);
    Shell = OpenProcess(SYNCHRONIZE, FALSE, ShellId);
    ok(Shell != NULL, "The shell (pid %lu) could not be opened: %lu\n", ShellId, GetLastError());
    if (!Shell)
        goto Done;
    for (Index = EntryKeepFirst; Index <= EntryKeepSecond; Index++)
    {
        if (WaitStarted(Index, Shell))
            ok(Shared->Entry[Index].ParentId == ShellId, "%ls was started by pid %lu instead of %lu\n",
               EntryNames[Index], Shared->Entry[Index].ParentId, ShellId);
    }
    SetEvent(Release);
    for (Index = 0; Index < EntryCount; Index++)
        WaitDeleted(Index, Shell);

Done:
    SetEvent(Release);
    if (Shell)
        CloseHandle(Shell);
    if (Launched)
        CloseHandle(Launched);
    CloseShared();
}

START_TEST(AutostartUser)
{
    DWORD Failures = 0;
    UINT List;
    int Index;

    if (CheckEntryCommand())
        return;
    if (!strcmp(ChildPart(), "scenario"))
    {
        RunScenario();
        return;
    }
    if (KeyHasValues(RUNONCE_KEY))
    {
        skip("Entries of other programs are waiting\n");
        return;
    }
    if (!OpenShared())
    {
        ok(FALSE, "Creating the shared objects failed with %lu\n", GetLastError());
        CloseShared();
        return;
    }
    ZeroMemory(Shared, sizeof(*Shared));
    ResetEvent(Release);
    for (Index = 0; Index < EntryCount; Index++)
        ResetEvent(Started[Index]);

    ok(RunBoundedChild(L"AutostartUser", L"scenario", 0, HANG_LIMIT_MS, &Failures), "The scenario did not end\n");
    ok(Failures == 0, "The scenario ended with %lu failures\n", Failures);
    SetEvent(Release);
    DeleteEntries();
    for (List = _countof(RunLists); List > 0; List--)
        RestoreRunList(List - 1);
    CloseShared();
}
