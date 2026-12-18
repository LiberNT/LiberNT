/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the one-time startup entries of the machine run
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <tlhelp32.h>

#define RUNONCE_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define SETUP_KEY RUNONCE_KEY L"\\Setup"
#define EXPLORER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer"
#define MAX_ENTRIES 3

typedef HRESULT(WINAPI *PFN_SESSION_KEY)(REGSAM, PHKEY);

typedef struct _ENTRY
{
    LONG Order;
    BOOL ValuePresent;
    BOOL PreviousAlive;
    WCHAR Parent[MAX_PATH];
} ENTRY;

typedef struct _SHARED
{
    LONG Sequence;
    ENTRY Entry[MAX_ENTRIES];
} SHARED;

static HANDLE Section, Started, Release;
static SHARED *Shared;

static BOOL
OpenShared(VOID)
{
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), L"LntRunOnceShared");
    Started = CreateEventW(NULL, TRUE, FALSE, L"LntRunOnceStarted");
    Release = CreateEventW(NULL, TRUE, FALSE, L"LntRunOnceRelease");
    Shared = Section ? MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0) : NULL;
    return Shared && Started && Release;
}

static VOID
CloseShared(VOID)
{
    if (Shared)
        UnmapViewOfFile(Shared);
    if (Section)
        CloseHandle(Section);
    if (Started)
        CloseHandle(Started);
    if (Release)
        CloseHandle(Release);
    Shared = NULL;
    Section = Started = Release = NULL;
}

static VOID
QueryParent(PWSTR Name, DWORD Size)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W Process = { sizeof(Process) };
    DWORD Parent = 0;
    BOOL Found;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return;
    for (Found = Process32FirstW(Snapshot, &Process); Found; Found = Process32NextW(Snapshot, &Process))
    {
        if (Process.th32ProcessID == GetCurrentProcessId())
            Parent = Process.th32ParentProcessID;
    }
    for (Found = Parent && Process32FirstW(Snapshot, &Process); Found; Found = Process32NextW(Snapshot, &Process))
    {
        if (Process.th32ProcessID == Parent)
            StringCchCopyW(Name, Size, PathFindFileNameW(Process.szExeFile));
    }
    CloseHandle(Snapshot);
}

/* Each entry holds an event of its own for as long as it runs, so the next one can tell whether it has ended. */
static VOID
RunEntry(int Index, REGSAM View, PCWSTR Value)
{
    WCHAR Name[64];
    HANDLE Alive, Previous;
    ENTRY *Entry;
    HKEY Key;

    if (Index < 0 || Index >= MAX_ENTRIES || !OpenShared())
        ExitProcess(1);
    Entry = &Shared->Entry[Index];
    StringCchPrintfW(Name, _countof(Name), L"LntRunOnceAlive%d", Index);
    Alive = CreateEventW(NULL, TRUE, FALSE, Name);
    StringCchPrintfW(Name, _countof(Name), L"LntRunOnceAlive%d", Index - 1);
    Previous = OpenEventW(SYNCHRONIZE, FALSE, Name);
    Entry->PreviousAlive = Previous != NULL;
    if (!RegOpenKeyExW(HKEY_LOCAL_MACHINE, RUNONCE_KEY, 0, KEY_QUERY_VALUE | View, &Key))
    {
        Entry->ValuePresent = !RegQueryValueExW(Key, Value, NULL, NULL, NULL, NULL);
        RegCloseKey(Key);
    }
    QueryParent(Entry->Parent, _countof(Entry->Parent));
    Entry->Order = InterlockedIncrement(&Shared->Sequence);
    if (!Index)
    {
        SetEvent(Started);
        WaitForSingleObject(Release, INFINITE);
    }
    ExitProcess(Alive ? 0 : 1);
}

static BOOL
CheckEntryCommand(VOID)
{
    char **Arguments;
    WCHAR Value[64];

    if (winetest_get_mainargs(&Arguments) < 6 || strcmp(Arguments[2], "entry"))
        return FALSE;
    MultiByteToWideChar(CP_ACP, 0, Arguments[5], -1, Value, _countof(Value));
    RunEntry(atoi(Arguments[3]), strtoul(Arguments[4], NULL, 16), Value);
    return TRUE;
}

static BOOL
KeyHasValues(PCWSTR Path, REGSAM View)
{
    DWORD Values = 0;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | View, &Key))
        return FALSE;
    RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Values != 0;
}

static BOOL
ValueExists(PCWSTR Value, REGSAM View)
{
    BOOL Exists;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RUNONCE_KEY, 0, KEY_QUERY_VALUE | View, &Key))
        return FALSE;
    Exists = !RegQueryValueExW(Key, Value, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Exists;
}

static VOID
DeleteEntry(PCWSTR Path, PCWSTR Value, REGSAM View)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_SET_VALUE | View, &Key))
        return;
    RegDeleteValueW(Key, Value);
    RegCloseKey(Key);
}

static BOOL
AddEntry(PCWSTR Path, PCWSTR Value, int Index, REGSAM View)
{
    WCHAR Program[MAX_PATH], Command[MAX_PATH + 80];
    LSTATUS Status;
    HKEY Key;

    GetModuleFileNameW(NULL, Program, _countof(Program));
    StringCchPrintfW(Command, _countof(Command), L"\"%s\" RunOnceEntries entry %d %x %s", Program, Index, View, Value);
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_SET_VALUE | View, NULL, &Key, NULL);
    ok(Status == ERROR_SUCCESS, "Creating the key failed with %ld\n", Status);
    if (Status)
        return FALSE;
    Status = RegSetValueExW(Key, Value, 0, REG_SZ, (BYTE *)Command, (lstrlenW(Command) + 1) * sizeof(WCHAR));
    ok(Status == ERROR_SUCCESS, "Writing the entry failed with %ld\n", Status);
    RegCloseKey(Key);
    return Status == ERROR_SUCCESS;
}

static HANDLE
StartSystemProgram(PCWSTR Program, PCWSTR Arguments, PWSTR Desktop)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup = { sizeof(Startup) };
    BOOL Result;

    if (!lstrcmpW(Program, L"explorer.exe"))
        GetWindowsDirectoryW(Path, _countof(Path));
    else
        GetSystemDirectoryW(Path, _countof(Path));
    PathAppendW(Path, Program);
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is not installed\n", Program);
        return NULL;
    }
    StringCchPrintfW(Command, _countof(Command), L"\"%s\"%s", Path, Arguments);
    Startup.lpDesktop = Desktop;
    Result = CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Result, "Starting %ls failed with %lu\n", Program, GetLastError());
    if (!Result)
        return NULL;
    CloseHandle(Process.hThread);
    return Process.hProcess;
}

/* Waits for the first entry or for the end of the program that should have run it. */
static BOOL
WaitFirstEntry(HANDLE Process)
{
    HANDLE Handles[2] = { Started, Process };
    DWORD Wait = WaitForMultipleObjects(2, Handles, FALSE, INFINITE);

    ok(Wait == WAIT_OBJECT_0, "The program ended without running the first entry\n");
    return Wait == WAIT_OBJECT_0;
}

static VOID
RunMachineEntries(PCWSTR Arguments)
{
    HANDLE Process;

    if (KeyHasValues(RUNONCE_KEY, 0))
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
    ResetEvent(Started);
    ResetEvent(Release);
    if (AddEntry(RUNONCE_KEY, L"LntZ", 0, 0) && AddEntry(RUNONCE_KEY, L"!LntA", 1, 0) &&
        AddEntry(RUNONCE_KEY, L"LntB", 2, 0) && (Process = StartSystemProgram(L"runonce.exe", Arguments, NULL)))
    {
        if (WaitFirstEntry(Process))
        {
            ok(WaitForSingleObject(Process, 0) == WAIT_TIMEOUT, "The program did not wait for the first entry\n");
            ok(ValueExists(L"!LntA", 0), "The second entry was deleted before its turn\n");
            ok(ValueExists(L"LntB", 0), "The third entry was deleted before its turn\n");
            SetEvent(Release);
            WaitForSingleObject(Process, INFINITE);
        }
        ok(Shared->Entry[0].Order == 1, "The first entry ran as number %ld\n", Shared->Entry[0].Order);
        ok(Shared->Entry[1].Order == 2, "The second entry ran as number %ld\n", Shared->Entry[1].Order);
        ok(Shared->Entry[2].Order == 3, "The third entry ran as number %ld\n", Shared->Entry[2].Order);
        ok(!Shared->Entry[0].ValuePresent, "The first entry still existed while it ran\n");
        ok(Shared->Entry[1].ValuePresent, "The entry marked with ! was deleted before it ended\n");
        ok(!Shared->Entry[2].ValuePresent, "The third entry still existed while it ran\n");
        ok(!Shared->Entry[1].PreviousAlive, "The second entry ran together with the first\n");
        ok(!Shared->Entry[2].PreviousAlive, "The third entry ran together with the second\n");
        ok(!ValueExists(L"LntZ", 0), "The first entry is left over\n");
        ok(!ValueExists(L"!LntA", 0), "The second entry is left over\n");
        ok(!ValueExists(L"LntB", 0), "The third entry is left over\n");
        CloseHandle(Process);
    }
    DeleteEntry(RUNONCE_KEY, L"LntZ", 0);
    DeleteEntry(RUNONCE_KEY, L"!LntA", 0);
    DeleteEntry(RUNONCE_KEY, L"LntB", 0);
    CloseShared();
}

static VOID
RunWow64Entry(VOID)
{
    WCHAR Path[MAX_PATH];
    HANDLE Process;

    if (!GetSystemWow64DirectoryW(Path, _countof(Path)) || !PathAppendW(Path, L"runonce.exe") ||
        GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("There are no 32-bit programs\n");
        return;
    }
    if (KeyHasValues(RUNONCE_KEY, KEY_WOW64_32KEY) || KeyHasValues(RUNONCE_KEY, KEY_WOW64_64KEY))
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
    ResetEvent(Started);
    ResetEvent(Release);
    if (AddEntry(RUNONCE_KEY, L"LntW", 0, KEY_WOW64_32KEY) &&
        (Process = StartSystemProgram(L"runonce.exe", L" /Explorer", NULL)))
    {
        if (WaitFirstEntry(Process))
        {
            ok(WaitForSingleObject(Process, 0) == WAIT_TIMEOUT, "The program did not wait for the entry\n");
            SetEvent(Release);
            WaitForSingleObject(Process, INFINITE);
        }
        ok(Shared->Entry[0].Order == 1, "The entry ran as number %ld\n", Shared->Entry[0].Order);
        ok(!Shared->Entry[0].ValuePresent, "The entry still existed while it ran\n");
        ok(!ValueExists(L"LntW", KEY_WOW64_32KEY), "The entry is left over\n");
        CloseHandle(Process);
    }
    DeleteEntry(RUNONCE_KEY, L"LntW", KEY_WOW64_32KEY);
    CloseShared();
}

START_TEST(RunOnceEntries)
{
    if (CheckEntryCommand())
        return;
    RunMachineEntries(L" /Explorer");
    RunWow64Entry();
}

START_TEST(RunOnceCommand)
{
    RunMachineEntries(L" -r");
}

START_TEST(RunOnceSetup)
{
    HANDLE Process;

    if (KeyHasValues(SETUP_KEY, 0))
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
    ResetEvent(Started);
    SetEvent(Release);
    if (AddEntry(SETUP_KEY, L"LntS", 0, 0) && (Process = StartSystemProgram(L"runonce.exe", L"", NULL)))
    {
        if (WaitFirstEntry(Process))
            WaitForSingleObject(Process, INFINITE);
        ok(Shared->Entry[0].Order == 1, "The entry ran as number %ld\n", Shared->Entry[0].Order);
        ok(!KeyHasValues(SETUP_KEY, 0), "The entry is left over\n");
        CloseHandle(Process);
    }
    DeleteEntry(SETUP_KEY, L"LntS", 0);
    CloseShared();
}

START_TEST(RunOnceLogon)
{
    static WCHAR DesktopName[] = L"LntRunOnceLogon";
    DWORD Value = 0, Size = sizeof(Value), Wait;
    PFN_SESSION_KEY SessionKey;
    HANDLE Handles[2];
    HANDLE Process, Ready;
    LSTATUS Status;
    HDESK Desktop;
    HKEY Key;

    Status = RegGetValueW(HKEY_LOCAL_MACHINE, EXPLORER_KEY, L"AsyncRunOnce", RRF_RT_REG_DWORD, NULL, &Value, &Size);
    ok(Status == ERROR_SUCCESS && Value == 1, "AsyncRunOnce is %lu with status %ld\n", Value, Status);
    if (KeyHasValues(RUNONCE_KEY, 0))
    {
        skip("Entries of other programs are waiting\n");
        return;
    }
    SessionKey = (PFN_SESSION_KEY)GetProcAddress(LoadLibraryW(L"shell32.dll"), (LPCSTR)723);
    if (SessionKey && SUCCEEDED(SessionKey(KEY_WRITE, &Key)))
    {
        RegDeleteKeyW(Key, L"RunStuffHasBeenRun");
        RegCloseKey(Key);
    }
    Desktop = CreateDesktopW(DesktopName, NULL, NULL, 0, GENERIC_ALL, NULL);
    Ready = CreateEventW(NULL, TRUE, FALSE, L"msgina: ShellReadyEvent");
    if (!Desktop || !Ready || !OpenShared())
    {
        ok(FALSE, "Creating the desktop and the shared objects failed with %lu\n", GetLastError());
        CloseShared();
        return;
    }
    ZeroMemory(Shared, sizeof(*Shared));
    ResetEvent(Started);
    ResetEvent(Release);
    ResetEvent(Ready);
    if (AddEntry(RUNONCE_KEY, L"LntL", 0, 0) && (Process = StartSystemProgram(L"explorer.exe", L"", DesktopName)))
    {
        if (WaitFirstEntry(Process))
        {
            ok(!lstrcmpiW(Shared->Entry[0].Parent, L"runonce.exe"), "The entry was started by %ls\n",
               Shared->Entry[0].Parent);
            if (!lstrcmpiW(Shared->Entry[0].Parent, L"runonce.exe"))
            {
                Handles[0] = Ready;
                Handles[1] = Process;
                Wait = WaitForMultipleObjects(2, Handles, FALSE, INFINITE);
                ok(Wait == WAIT_OBJECT_0, "The shell ended while an entry was running\n");
            }
            SetEvent(Release);
        }
        TerminateProcess(Process, 0);
        WaitForSingleObject(Process, INFINITE);
        CloseHandle(Process);
    }
    DeleteEntry(RUNONCE_KEY, L"LntL", 0);
    CloseShared();
    CloseHandle(Ready);
    CloseDesktop(Desktop);
}
