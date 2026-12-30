/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks that system libraries call the patched code of a hooked ntdll function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <winternl.h>
#include <stdio.h>
#include <string.h>

#define REFUSED ((NTSTATUS)0xC0000022)
#define STUB_SIZE 32

typedef NTSTATUS (NTAPI *POPEN_KEY_EX)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, ULONG);
typedef NTSTATUS (NTAPI *PCREATE_FILE)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, PLARGE_INTEGER,
                                       ULONG, ULONG, ULONG, ULONG, PVOID, ULONG);
typedef NTSTATUS (NTAPI *PCLOSE)(HANDLE);
typedef NTSTATUS (NTAPI *PTERMINATE)(HANDLE, NTSTATUS);
typedef NTSTATUS (NTAPI *POPEN_FILE)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PIO_STATUS_BLOCK, ULONG, ULONG);
typedef NTSTATUS (NTAPI *PQUERY_ATTRIBUTES)(POBJECT_ATTRIBUTES, PVOID);

typedef struct _HOOK
{
    PCSTR Name;
    PVOID Replacement;
    PBYTE Function;
    PBYTE Original;
    BYTE Saved[STUB_SIZE];
    LONG Calls;
    BOOL Refuse;
} HOOK, *PHOOK;

static LONG Checks, Failures;
static DWORD TestThread;
static WCHAR RealName[MAX_PATH];
static LONG Redirected;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static NTSTATUS NTAPI HookOpenKeyEx(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Options);
static NTSTATUS NTAPI HookCreateFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Block,
                                     PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options,
                                     PVOID Ea, ULONG EaLength);
static NTSTATUS NTAPI HookClose(HANDLE Handle);
static NTSTATUS NTAPI HookLoadDll(PWSTR Path, PULONG Flags, PUNICODE_STRING Name, PVOID *Base);

static NTSTATUS NTAPI HookTerminateThread(HANDLE Thread, NTSTATUS Status);
static NTSTATUS NTAPI HookTerminateProcess(HANDLE Process, NTSTATUS Status);

static NTSTATUS NTAPI HookOpenFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Block,
                                   ULONG Share, ULONG Options);
static NTSTATUS NTAPI HookQueryAttributes(POBJECT_ATTRIBUTES Attributes, PVOID Information);

static HOOK OpenKeyHook = {"NtOpenKeyEx", HookOpenKeyEx};
static HOOK CreateFileHook = {"NtCreateFile", HookCreateFile};
static HOOK CloseHook = {"NtClose", HookClose};
static HOOK LoadDllHook = {"LdrLoadDll", HookLoadDll};
static HOOK OpenFileHook = {"NtOpenFile", HookOpenFile};
static HOOK QueryAttributesHook = {"NtQueryAttributesFile", HookQueryAttributes};
static HOOK TerminateThreadHook = {"NtTerminateThread", HookTerminateThread};
static HOOK TerminateProcessHook = {"NtTerminateProcess", HookTerminateProcess};

static BOOL Enter(PHOOK Hook)
{
    if (GetCurrentThreadId() != TestThread)
        return FALSE;
    Hook->Calls++;
    return Hook->Refuse;
}

static NTSTATUS NTAPI HookOpenKeyEx(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG Options)
{
    if (Enter(&OpenKeyHook))
        return REFUSED;
    return ((POPEN_KEY_EX)OpenKeyHook.Original)(Key, Access, Attributes, Options);
}

/* The folder "lntvirtual" exists only for the hooks, which open the file of the same name in the system folder */
static POBJECT_ATTRIBUTES Redirect(POBJECT_ATTRIBUTES Attributes, POBJECT_ATTRIBUTES NewAttributes, PUNICODE_STRING NewName)
{
    static const WCHAR Folder[] = L"\\lntvirtual\\";
    const DWORD Length = ARRAYSIZE(Folder) - 1;
    PUNICODE_STRING Name = Attributes->ObjectName;
    DWORD i;

    if (GetCurrentThreadId() != TestThread || !Name)
        return Attributes;
    for (i = 0; i + Length <= Name->Length / sizeof(WCHAR); i++)
    {
        if (_wcsnicmp(Name->Buffer + i, Folder, Length))
            continue;
        Redirected++;
        NewName->Buffer = RealName;
        NewName->Length = lstrlenW(RealName) * sizeof(WCHAR);
        NewName->MaximumLength = NewName->Length + sizeof(WCHAR);
        *NewAttributes = *Attributes;
        NewAttributes->RootDirectory = NULL;
        NewAttributes->ObjectName = NewName;
        return NewAttributes;
    }
    return Attributes;
}

static NTSTATUS NTAPI HookOpenFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Block,
                                   ULONG Share, ULONG Options)
{
    OBJECT_ATTRIBUTES NewAttributes;
    UNICODE_STRING NewName;

    Enter(&OpenFileHook);
    return ((POPEN_FILE)OpenFileHook.Original)(File, Access, Redirect(Attributes, &NewAttributes, &NewName), Block, Share, Options);
}

static NTSTATUS NTAPI HookQueryAttributes(POBJECT_ATTRIBUTES Attributes, PVOID Information)
{
    OBJECT_ATTRIBUTES NewAttributes;
    UNICODE_STRING NewName;

    Enter(&QueryAttributesHook);
    return ((PQUERY_ATTRIBUTES)QueryAttributesHook.Original)(Redirect(Attributes, &NewAttributes, &NewName), Information);
}

static NTSTATUS NTAPI HookCreateFile(PHANDLE File, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Block,
                                     PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options,
                                     PVOID Ea, ULONG EaLength)
{
    OBJECT_ATTRIBUTES NewAttributes;
    UNICODE_STRING NewName;

    if (Enter(&CreateFileHook))
        return REFUSED;
    Attributes = Redirect(Attributes, &NewAttributes, &NewName);
    return ((PCREATE_FILE)CreateFileHook.Original)(File, Access, Attributes, Block, Size, FileAttributes, Share, Disposition,
                                                   Options, Ea, EaLength);
}

static NTSTATUS NTAPI HookClose(HANDLE Handle)
{
    Enter(&CloseHook);
    return ((PCLOSE)CloseHook.Original)(Handle);
}

static NTSTATUS NTAPI HookLoadDll(PWSTR Path, PULONG Flags, PUNICODE_STRING Name, PVOID *Base)
{
    Enter(&LoadDllHook);
    return REFUSED;
}

static NTSTATUS NTAPI HookTerminateThread(HANDLE Thread, NTSTATUS Status)
{
    Enter(&TerminateThreadHook);
    return ((PTERMINATE)TerminateThreadHook.Original)(Thread, Status);
}

static NTSTATUS NTAPI HookTerminateProcess(HANDLE Process, NTSTATUS Status)
{
    Enter(&TerminateProcessHook);
    return ((PTERMINATE)TerminateProcessHook.Original)(Process, Status);
}

static BOOL Write(PBYTE Address, const BYTE *Data, SIZE_T Size)
{
    DWORD Protection;

    if (!VirtualProtect(Address, Size, PAGE_EXECUTE_READWRITE, &Protection))
        return FALSE;
    CopyMemory(Address, Data, Size);
    VirtualProtect(Address, Size, Protection, &Protection);
    return FlushInstructionCache(GetCurrentProcess(), Address, Size);
}

static BOOL Install(PHOOK Hook)
{
    BYTE Jump[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};

    if (!Hook->Function)
    {
        Hook->Function = (PBYTE)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), Hook->Name);
        Hook->Original = VirtualAlloc(NULL, STUB_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!Hook->Function || !Hook->Original)
            return FALSE;
        CopyMemory(Hook->Saved, Hook->Function, STUB_SIZE);
        CopyMemory(Hook->Original, Hook->Function, STUB_SIZE);
        FlushInstructionCache(GetCurrentProcess(), Hook->Original, STUB_SIZE);
    }
    CopyMemory(Jump + 2, &Hook->Replacement, sizeof(PVOID));
    return Write(Hook->Function, Jump, sizeof(Jump));
}

static VOID Set(PHOOK Hook, BOOL Refuse)
{
    Hook->Calls = 0;
    Hook->Refuse = Refuse;
}

static LSTATUS OpenKey(VOID)
{
    HKEY Key = NULL;
    LSTATUS Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft", 0, KEY_READ, &Key);

    if (Key)
        RegCloseKey(Key);
    return Status;
}

static DWORD TryFile(PCWSTR Path)
{
    HANDLE File;

    SetLastError(ERROR_SUCCESS);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    CloseHandle(File);
    return ERROR_SUCCESS;
}

static VOID TestVirtualLibrary(VOID)
{
    PHOOK Hooks[] = {&OpenFileHook, &QueryAttributesHook, &CreateFileHook, &CloseHook};
    WCHAR Path[MAX_PATH], System[MAX_PATH];
    HMODULE Module;
    DWORD Error, i;

    GetSystemDirectoryW(System, MAX_PATH);
    wsprintfW(RealName, L"\\??\\%s\\mscms.dll", System);
    GetTempPathW(MAX_PATH, Path);
    lstrcatW(Path, L"lntvirtual\\mscms.dll");
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "%ls exists\n", Path);
    ok(GetModuleHandleW(L"mscms.dll") == NULL, "mscms.dll is already loaded\n");

    for (i = 0; i < ARRAYSIZE(Hooks); i++)
    {
        ok(Install(Hooks[i]), "%s was not patched\n", Hooks[i]->Name);
        Set(Hooks[i], FALSE);
    }
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%ls does not exist for the hooks\n", Path);
    Redirected = 0;
    CloseHook.Calls = 0;
    SetLastError(ERROR_SUCCESS);
    Module = LoadLibraryW(Path);
    Error = GetLastError();
    ok(Module != NULL && Redirected > 0, "the virtual library gave %p, error %lu, after %ld redirected calls\n", Module, Error, Redirected);
    ok(CloseHook.Calls > 0, "the loader closed no handle through the hook\n");
    ok(Module && GetProcAddress(Module, "OpenColorProfileW"), "the virtual library has no functions\n");
    if (Module)
        FreeLibrary(Module);
    for (i = 0; i < ARRAYSIZE(Hooks); i++)
        ok(Write(Hooks[i]->Function, Hooks[i]->Saved, STUB_SIZE), "%s was not restored\n", Hooks[i]->Name);

    SetLastError(ERROR_SUCCESS);
    Module = LoadLibraryW(Path);
    Error = GetLastError();
    ok(!Module && Error == ERROR_MOD_NOT_FOUND, "without the hooks the virtual library gave %p, error %lu\n", Module, Error);
}

static DWORD WINAPI ExitingThread(PVOID Parameter)
{
    ExitThread(3);
}

static DWORD Child(BOOL Hooked)
{
    DWORD Code = 0;
    HANDLE Thread;

    if (Hooked && (!Install(&TerminateThreadHook) || !Install(&TerminateProcessHook)))
        return 1;
    Thread = CreateThread(NULL, 0, ExitingThread, NULL, 0, NULL);
    if (!Thread || WaitForSingleObject(Thread, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeThread(Thread, &Code) || Code != 3)
        return 2;
    return 5;
}

static VOID TestExit(PCWSTR Path, PCWSTR Mode)
{
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 16];
    DWORD Unhandled = 0, Exception = 0, Code = 0, Status;
    DEBUG_EVENT Event;
    BOOL Created;

    wsprintfW(Command, L"\"%s\" %s", Path, Mode);
    Created = CreateProcessW(NULL, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Process);
    ok(Created, "CreateProcessW failed with %lu\n", GetLastError());
    if (!Created)
        return;

    for (Event.dwDebugEventCode = 0; Event.dwDebugEventCode != EXIT_PROCESS_DEBUG_EVENT && WaitForDebugEvent(&Event, INFINITE);)
    {
        Status = DBG_CONTINUE;
        if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT)
        {
            if (Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                Status = DBG_EXCEPTION_NOT_HANDLED;
            if (!Event.u.Exception.dwFirstChance)
            {
                Unhandled++;
                Exception = Event.u.Exception.ExceptionRecord.ExceptionCode;
            }
        }
        else if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT)
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        else if (Event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT)
            CloseHandle(Event.u.LoadDll.hFile);
        else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT)
            Code = Event.u.ExitProcess.dwExitCode;
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    ok(!Unhandled, "%ls: %lu unhandled exceptions, the last one is %#lx\n", Mode, Unhandled, Exception);
    ok(Code == 5, "%ls: the exit code is %#lx\n", Mode, Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

int main(int argc, char **argv)
{
    WCHAR Path[MAX_PATH];
    HANDLE Event;
    HMODULE Module;
    LSTATUS Status;
    DWORD Error;
    BOOL Closed;
    int Round;

    TestThread = GetCurrentThreadId();
    if (argc > 1)
        ExitProcess(Child(!strcmp(argv[1], "hooked")));

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    TestExit(Path, L"plain");
    TestExit(Path, L"hooked");
    ok(OpenKey() == ERROR_SUCCESS, "the key cannot be opened\n");
    ok(TryFile(Path) == ERROR_SUCCESS, "the file cannot be opened\n");

    for (Round = 0; Round < 2; Round++)
    {
        ok(Install(&OpenKeyHook), "NtOpenKeyEx was not patched\n");
        Set(&OpenKeyHook, FALSE);
        Status = OpenKey();
        ok(Status == ERROR_SUCCESS && OpenKeyHook.Calls > 0, "round %d: RegOpenKeyExW returned %ld after %ld hook calls\n", Round, Status, OpenKeyHook.Calls);
        Set(&OpenKeyHook, TRUE);
        Status = OpenKey();
        ok(Status == ERROR_ACCESS_DENIED && OpenKeyHook.Calls > 0, "round %d: a refused RegOpenKeyExW returned %ld after %ld hook calls\n", Round, Status, OpenKeyHook.Calls);
        ok(Write(OpenKeyHook.Function, OpenKeyHook.Saved, STUB_SIZE), "NtOpenKeyEx was not restored\n");
        Set(&OpenKeyHook, TRUE);
        Status = OpenKey();
        ok(Status == ERROR_SUCCESS && !OpenKeyHook.Calls, "round %d: the restored RegOpenKeyExW returned %ld after %ld hook calls\n", Round, Status, OpenKeyHook.Calls);

        ok(Install(&CreateFileHook), "NtCreateFile was not patched\n");
        Set(&CreateFileHook, FALSE);
        Error = TryFile(Path);
        ok(Error == ERROR_SUCCESS && CreateFileHook.Calls > 0, "round %d: CreateFileW gave %lu after %ld hook calls\n", Round, Error, CreateFileHook.Calls);
        Set(&CreateFileHook, TRUE);
        Error = TryFile(Path);
        ok(Error == ERROR_ACCESS_DENIED && CreateFileHook.Calls > 0, "round %d: a refused CreateFileW gave %lu after %ld hook calls\n", Round, Error, CreateFileHook.Calls);
        ok(Write(CreateFileHook.Function, CreateFileHook.Saved, STUB_SIZE), "NtCreateFile was not restored\n");
        Set(&CreateFileHook, TRUE);
        Error = TryFile(Path);
        ok(Error == ERROR_SUCCESS && !CreateFileHook.Calls, "round %d: the restored CreateFileW gave %lu after %ld hook calls\n", Round, Error, CreateFileHook.Calls);

        Event = CreateEventW(NULL, TRUE, FALSE, NULL);
        ok(Event != NULL, "CreateEventW failed with %lu\n", GetLastError());
        ok(Install(&CloseHook), "NtClose was not patched\n");
        Set(&CloseHook, FALSE);
        Closed = CloseHandle(Event);
        ok(Closed && CloseHook.Calls == 1, "round %d: CloseHandle returned %d after %ld hook calls\n", Round, Closed, CloseHook.Calls);
        ok(Write(CloseHook.Function, CloseHook.Saved, STUB_SIZE), "NtClose was not restored\n");

        ok(GetModuleHandleW(L"mscms.dll") == NULL, "round %d: mscms.dll is already loaded\n", Round);
        ok(Install(&LoadDllHook), "LdrLoadDll was not patched\n");
        Set(&LoadDllHook, TRUE);
        SetLastError(ERROR_SUCCESS);
        Module = LoadLibraryW(L"mscms.dll");
        Error = GetLastError();
        ok(!Module && Error == ERROR_ACCESS_DENIED && LoadDllHook.Calls == 1, "round %d: a refused LoadLibraryW returned %p, error %lu, after %ld hook calls\n", Round, Module, Error, LoadDllHook.Calls);
        if (Module)
            FreeLibrary(Module);
        ok(Write(LoadDllHook.Function, LoadDllHook.Saved, STUB_SIZE), "LdrLoadDll was not restored\n");
        Set(&LoadDllHook, TRUE);
        Module = LoadLibraryW(L"mscms.dll");
        ok(Module && !LoadDllHook.Calls, "round %d: the restored LoadLibraryW returned %p after %ld hook calls\n", Round, Module, LoadDllHook.Calls);
        if (Module)
            FreeLibrary(Module);
    }

    TestVirtualLibrary();
    printf("hooked_import_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
    return Failures != 0;
}
