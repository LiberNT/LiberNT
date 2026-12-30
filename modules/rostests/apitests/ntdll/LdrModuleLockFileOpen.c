/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of loaded modules stays usable while the loader waits for a file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winioctl.h>

#ifndef FSCTL_REQUEST_BATCH_OPLOCK
#define FSCTL_REQUEST_BATCH_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

/* KTHREAD_STATE */
#define THREAD_WAITS 5

typedef struct _LOOKUP
{
    WCHAR Path[MAX_PATH];
    BOOLEAN Load;
    HMODULE Module;
    DWORD Error;
} LOOKUP, *PLOOKUP;

static volatile LONG AskerReady, AskerGo, AskerDone;
static PVOID AskedBase;
static HMODULE AskedModule, ReferencedModule;

static
DWORD
WINAPI
LookupThread(
    _In_ PVOID Parameter)
{
    PLOOKUP Lookup = Parameter;

    SetLastError(ERROR_SUCCESS);
    Lookup->Module = Lookup->Load ? LoadLibraryW(Lookup->Path) : GetModuleHandleW(Lookup->Path);
    Lookup->Error = GetLastError();
    return 0;
}

static
DWORD
WINAPI
AskerThread(
    _In_ PVOID Parameter)
{
    HMODULE Module = NULL;
    PVOID Base;

    UNREFERENCED_PARAMETER(Parameter);
    InterlockedExchange(&AskerReady, 1);
    while (InterlockedCompareExchange(&AskerGo, 0, 0) == 0) YieldProcessor();

    RtlPcToFileHeader((PVOID)NtClose, &Base);
    AskedBase = Base;
    AskedModule = GetModuleHandleW(L"kernel32.dll");
    GetModuleHandleExW(0, L"kernel32.dll", &Module);
    ReferencedModule = Module;
    InterlockedExchange(&AskerDone, 1);
    if (Module != NULL) FreeLibrary(Module);
    return 0;
}

static
BOOLEAN
IsThreadWaiting(
    _In_ HANDLE ThreadId)
{
    PSYSTEM_PROCESS_INFORMATION Process;
    BOOLEAN Waiting = FALSE;
    ULONG Size = 0x100000, i;
    PUCHAR Buffer;
    NTSTATUS Status;

    for (;;)
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
        if (Buffer == NULL) return FALSE;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Size, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH) break;
        HeapFree(GetProcessHeap(), 0, Buffer);
        Size *= 2;
    }
    if (NT_SUCCESS(Status))
    {
        for (Process = (PVOID)Buffer;; Process = (PVOID)((PUCHAR)Process + Process->NextEntryOffset))
        {
            if (Process->UniqueProcessId == NtCurrentTeb()->ClientId.UniqueProcess)
            {
                for (i = 0; i < Process->NumberOfThreads; i++)
                {
                    PSYSTEM_THREAD_INFORMATION Thread = (PSYSTEM_THREAD_INFORMATION)(Process + 1) + i;
                    if (Thread->ClientId.UniqueThread == ThreadId) Waiting = Thread->ThreadState == THREAD_WAITS;
                }
            }
            if (Process->NextEntryOffset == 0) break;
        }
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Waiting;
}

/* Every other open of the file waits until this handle is closed */
static
HANDLE
HoldFile(
    _In_ PCWSTR Path,
    _Inout_ LPOVERLAPPED Overlapped)
{
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_OVERLAPPED, NULL);
    if (File == INVALID_HANDLE_VALUE) return NULL;
    if (DeviceIoControl(File, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, NULL, Overlapped) ||
        GetLastError() != ERROR_IO_PENDING)
    {
        CloseHandle(File);
        return NULL;
    }
    return File;
}

static
VOID
TestBlockedLookup(
    _In_ PCWSTR Path,
    _In_ BOOLEAN Load)
{
    PCSTR Name = Load ? "LoadLibraryW" : "GetModuleHandleW";
    HANDLE File, Opened, Thread, Asker, Waits[2];
    OVERLAPPED Overlapped = {0};
    LOOKUP Lookup = {0};
    DWORD AskerId, Wait;

    AskerReady = AskerGo = AskerDone = 0;
    AskedBase = NULL;
    AskedModule = ReferencedModule = NULL;
    StringCchCopyW(Lookup.Path, ARRAYSIZE(Lookup.Path), Path);
    Lookup.Load = Load;

    Opened = CreateEventW(NULL, TRUE, FALSE, NULL);
    Overlapped.hEvent = Opened;
    File = HoldFile(Path, &Overlapped);
    ok(File != NULL, "%s: the file is not held, error %lu\n", Name, GetLastError());
    if (File == NULL)
    {
        CloseHandle(Opened);
        return;
    }

    Asker = CreateThread(NULL, 0, AskerThread, NULL, 0, &AskerId);
    while (InterlockedCompareExchange(&AskerReady, 0, 0) == 0) SwitchToThread();
    Thread = CreateThread(NULL, 0, LookupThread, &Lookup, 0, NULL);

    Waits[0] = Opened;
    Waits[1] = Thread;
    Wait = WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, INFINITE);
    trace("%s: %s\n", Name, Wait == WAIT_OBJECT_0 ? "the loader waits for the file" : "the loader did not open the file");

    /* The thread either ends its questions or blocks in one of them: both are states that stay */
    InterlockedExchange(&AskerGo, 1);
    while (InterlockedCompareExchange(&AskerDone, 0, 0) == 0 && !IsThreadWaiting(UlongToHandle(AskerId))) SwitchToThread();
    ok(InterlockedCompareExchange(&AskerDone, 0, 0) != 0, "%s: another thread waits for the loader's file\n", Name);

    CloseHandle(File);
    WaitForSingleObject(Thread, INFINITE);
    WaitForSingleObject(Asker, INFINITE);
    ok(AskedBase == GetModuleHandleW(L"ntdll.dll"), "%s: RtlPcToFileHeader gave %p\n", Name, AskedBase);
    ok(AskedModule == GetModuleHandleW(L"kernel32.dll"), "%s: GetModuleHandleW gave %p\n", Name, AskedModule);
    ok(ReferencedModule == AskedModule, "%s: GetModuleHandleExW gave %p\n", Name, ReferencedModule);
    if (Load)
    {
        ok(Lookup.Module != NULL, "%s failed with %lu\n", Name, Lookup.Error);
        if (Lookup.Module != NULL) FreeLibrary(Lookup.Module);
    }
    else
    {
        ok(Lookup.Module == NULL && Lookup.Error == ERROR_MOD_NOT_FOUND, "%s gave %p, error %lu\n", Name, Lookup.Module,
           Lookup.Error);
    }
    CloseHandle(Thread);
    CloseHandle(Asker);
    CloseHandle(Opened);
}

/* The same file under a second name is the same module */
static
VOID
TestSecondName(
    _In_ PCWSTR Path,
    _In_ PCWSTR Link)
{
    HMODULE Module, Second;

    ok(CreateHardLinkW(Link, Path, NULL), "CreateHardLinkW failed with %lu\n", GetLastError());
    SetLastError(ERROR_SUCCESS);
    ok(GetModuleHandleW(Link) == NULL && GetLastError() == ERROR_MOD_NOT_FOUND, "no module is loaded, error %lu\n",
       GetLastError());
    Module = LoadLibraryW(Path);
    ok(Module != NULL, "LoadLibraryW failed with %lu\n", GetLastError());
    if (Module == NULL) return;

    ok(GetModuleHandleW(Path) == Module, "GetModuleHandleW of the path gave %p\n", GetModuleHandleW(Path));
    ok(GetModuleHandleW(Link) == Module, "GetModuleHandleW of the link gave %p\n", GetModuleHandleW(Link));
    Second = LoadLibraryW(Link);
    ok(Second == Module, "LoadLibraryW of the link gave %p, not %p\n", Second, Module);
    if (Second != NULL) FreeLibrary(Second);
    ok(GetModuleHandleW(Path) == Module, "the first reference is gone\n");
    FreeLibrary(Module);
    ok(GetModuleHandleW(Path) == NULL, "the module is still loaded\n");
}

/* Not every file system can hold a file: the test's own directory is the second choice */
static
BOOLEAN
CopyToHold(
    _In_ PCWSTR Source,
    _In_ PCWSTR Directory,
    _Out_writes_(MAX_PATH) PWSTR Path)
{
    OVERLAPPED Overlapped = {0};
    BOOLEAN CanHold;
    HANDLE File;

    StringCchPrintfW(Path, MAX_PATH, L"%sldrlock3.dll", Directory);
    if (!CopyFileW(Source, Path, FALSE)) return FALSE;
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    File = HoldFile(Path, &Overlapped);
    CanHold = File != NULL;
    if (CanHold)
    {
        CloseHandle(File);
        WaitForSingleObject(Overlapped.hEvent, INFINITE);
    }
    else
    {
        DeleteFileW(Path);
    }
    CloseHandle(Overlapped.hEvent);
    return CanHold;
}

START_TEST(LdrModuleLockFileOpen)
{
    WCHAR Directory[MAX_PATH], Own[MAX_PATH], Path[MAX_PATH], Link[MAX_PATH], Held[MAX_PATH], Source[MAX_PATH];
    BOOLEAN CanHold;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%sldrlock1.dll", Directory);
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sldrlock2.dll", Directory);
    GetSystemDirectoryW(Source, ARRAYSIZE(Source));
    StringCchCatW(Source, ARRAYSIZE(Source), L"\\version.dll");
    GetModuleFileNameW(NULL, Own, ARRAYSIZE(Own));
    wcsrchr(Own, L'\\')[1] = UNICODE_NULL;

    CanHold = CopyToHold(Source, Directory, Held) || CopyToHold(Source, Own, Held);
    ok(CanHold, "no directory allows a batch oplock, error %lu\n", GetLastError());
    if (CanHold)
    {
        TestBlockedLookup(Held, FALSE);
        TestBlockedLookup(Held, TRUE);
        ok(DeleteFileW(Held), "DeleteFileW of the held file failed with %lu\n", GetLastError());
    }

    DeleteFileW(Link);
    ok(CopyFileW(Source, Path, FALSE), "CopyFileW failed with %lu\n", GetLastError());
    TestSecondName(Path, Link);
    ok(DeleteFileW(Link), "DeleteFileW of the link failed with %lu\n", GetLastError());
    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
}
