/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the loader lock and what the loader tells about loaded modules
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

#define HEADER_SIZE FIELD_OFFSET(RTL_PROCESS_MODULES, Modules)
#ifdef _WIN64
#define COOKIE_THREAD_SHIFT 48
#else
#define COOKIE_THREAD_SHIFT 16
#endif

typedef struct _TRY_CONTEXT
{
    NTSTATUS Status;
    ULONG Disposition;
    ULONG_PTR Cookie;
} TRY_CONTEXT;

static DWORD WINAPI TryLock(PVOID Parameter)
{
    TRY_CONTEXT *Context = Parameter;

    Context->Disposition = 0x55;
    Context->Cookie = 0x55;
    Context->Status = LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_TRY_ONLY, &Context->Disposition, &Context->Cookie);
    if (NT_SUCCESS(Context->Status) && Context->Disposition == LDR_LOCK_LOADER_LOCK_DISPOSITION_LOCK_ACQUIRED)
        LdrUnlockLoaderLock(0, Context->Cookie);
    return 0;
}

/* A thread created while the loader lock is held waits for it before it runs: this one is there before */
static HANDLE Ask, Answered;
static TRY_CONTEXT Answer;
static BOOL Stop;

static DWORD WINAPI Asker(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    while (WaitForSingleObject(Ask, INFINITE) == WAIT_OBJECT_0 && !Stop)
    {
        TryLock(&Answer);
        SetEvent(Answered);
    }
    return 0;
}

static BOOL IsLockFree(void)
{
    SetEvent(Ask);
    if (WaitForSingleObject(Answered, 5000) != WAIT_OBJECT_0)
        return FALSE;
    ok(Answer.Status == STATUS_SUCCESS, "try from another thread gave 0x%lx\n", Answer.Status);
    ok((Answer.Disposition == 1 && Answer.Cookie != 0) || (Answer.Disposition == 2 && Answer.Cookie == 0),
       "try from another thread: disposition %lu, cookie %p\n", Answer.Disposition, (PVOID)Answer.Cookie);
    return Answer.Disposition == LDR_LOCK_LOADER_LOCK_DISPOSITION_LOCK_ACQUIRED;
}

static void TestLock(void)
{
    ULONG_PTR Cookie, Second;
    ULONG Disposition;
    NTSTATUS Status;

    Cookie = Disposition = 0x55;
    Status = LdrLockLoaderLock(4, &Disposition, &Cookie);
    ok(Status == STATUS_INVALID_PARAMETER_1 && !Disposition && !Cookie, "bad flag: 0x%lx, %lu, %p\n", Status, Disposition, (PVOID)Cookie);
    Status = LdrLockLoaderLock(0, &Disposition, NULL);
    ok(Status == STATUS_INVALID_PARAMETER_3, "no cookie: 0x%lx\n", Status);
    Status = LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_TRY_ONLY, NULL, &Cookie);
    ok(Status == STATUS_INVALID_PARAMETER_2, "no disposition: 0x%lx\n", Status);
    ok(IsLockFree(), "the lock is held after failed calls\n");

    Status = LdrLockLoaderLock(0, &Disposition, &Cookie);
    ok(Status == STATUS_SUCCESS && Disposition == 1 && Cookie, "lock: 0x%lx, %lu, %p\n", Status, Disposition, (PVOID)Cookie);
    ok(Cookie >> COOKIE_THREAD_SHIFT == (GetCurrentThreadId() & 0xFFF), "cookie %p of thread %lx\n", (PVOID)Cookie, GetCurrentThreadId());
    ok(!IsLockFree(), "another thread got the lock too\n");
    Status = LdrLockLoaderLock(0, NULL, &Second);
    ok(Status == STATUS_SUCCESS && Second, "second lock: 0x%lx, %p\n", Status, (PVOID)Second);
    Status = LdrUnlockLoaderLock(0, Second);
    ok(Status == STATUS_SUCCESS, "second unlock: 0x%lx\n", Status);
    ok(!IsLockFree(), "the lock does not count\n");

    Status = LdrUnlockLoaderLock(2, Cookie);
    ok(Status == STATUS_INVALID_PARAMETER_1, "unlock with a bad flag: 0x%lx\n", Status);
    Status = LdrUnlockLoaderLock(0, Cookie ^ ((ULONG_PTR)4 << COOKIE_THREAD_SHIFT));
    ok(Status == STATUS_INVALID_PARAMETER_2, "unlock with the cookie of another thread: 0x%lx\n", Status);
    Status = LdrUnlockLoaderLock(0, 0);
    ok(Status == STATUS_SUCCESS, "unlock without a cookie: 0x%lx\n", Status);
    ok(!IsLockFree(), "the lock was released by a failed call\n");
    Status = LdrUnlockLoaderLock(0, Cookie);
    ok(Status == STATUS_SUCCESS, "unlock: 0x%lx\n", Status);
    ok(IsLockFree(), "the lock is still held\n");
}

static void TestUnknownModule(void)
{
    WCHAR Buffer[MAX_PATH];
    UNICODE_STRING Name;
    PLDR_DATA_TABLE_ENTRY Entry;
    PVOID NoModule = VirtualAlloc(NULL, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    NTSTATUS Status;

    Status = LdrAddRefDll(0, NoModule);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrAddRefDll gave 0x%lx\n", Status);
    Status = LdrAddRefDll(LDR_ADDREF_DLL_PIN, NoModule);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrAddRefDll with a pin gave 0x%lx\n", Status);
    Status = LdrAddRefDll(0, NULL);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrAddRefDll(NULL) gave 0x%lx\n", Status);
    Status = LdrAddRefDll(2, NoModule);
    ok(Status == STATUS_INVALID_PARAMETER, "LdrAddRefDll with a bad flag gave 0x%lx\n", Status);
    Status = LdrUnloadDll(NoModule);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrUnloadDll gave 0x%lx\n", Status);
    Status = LdrDisableThreadCalloutsForDll(NoModule);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrDisableThreadCalloutsForDll gave 0x%lx\n", Status);
    Status = LdrFindEntryForAddress(NoModule, &Entry);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrFindEntryForAddress gave 0x%lx\n", Status);
    RtlInitEmptyUnicodeString(&Name, Buffer, sizeof(Buffer));
    Status = LdrGetDllFullName(NoModule, &Name);
    ok(Status == STATUS_DLL_NOT_FOUND, "LdrGetDllFullName gave 0x%lx\n", Status);

    Status = LdrGetDllFullName(NULL, &Name);
    ok(Status == STATUS_SUCCESS && Name.Length > 4 * sizeof(WCHAR), "LdrGetDllFullName(NULL) gave 0x%lx, %u bytes\n", Status, Name.Length);
    Name.MaximumLength = 8;
    Status = LdrGetDllFullName(NULL, &Name);
    ok(Status == STATUS_BUFFER_TOO_SMALL && Name.Length == 8, "small buffer: 0x%lx, %u bytes\n", Status, Name.Length);
    VirtualFree(NoModule, 0, MEM_RELEASE);
}

static UINT Calls, StopAfter;
static BOOL Raise;

static VOID NTAPI CountModule(PLDR_DATA_TABLE_ENTRY Entry, PVOID Context, PBOOLEAN StopEnumeration)
{
    if (Calls == 0)
        ok(Entry->DllBase == GetModuleHandleW(NULL) && Context == InvalidPointer, "first module %p, context %p\n", Entry->DllBase, Context);
    Calls++;
    if (Raise)
        RaiseException(STATUS_ILLEGAL_INSTRUCTION, 0, 0, NULL);
    *StopEnumeration = Calls == StopAfter;
}

static void TestEnumerate(void)
{
    NTSTATUS Status;

    Status = LdrEnumerateLoadedModules(1, CountModule, InvalidPointer);
    ok(Status == STATUS_INVALID_PARAMETER, "reserved: 0x%lx\n", Status);
    Status = LdrEnumerateLoadedModules(0, NULL, InvalidPointer);
    ok(Status == STATUS_INVALID_PARAMETER, "no callback: 0x%lx\n", Status);
    ok(Calls == 0, "%u calls\n", Calls);
    Status = LdrEnumerateLoadedModules(0, CountModule, InvalidPointer);
    ok(Status == STATUS_SUCCESS && Calls >= 3, "0x%lx, %u calls\n", Status, Calls);
    Calls = 0;
    StopAfter = 2;
    Status = LdrEnumerateLoadedModules(0, CountModule, InvalidPointer);
    ok(Status == STATUS_SUCCESS && Calls == 2, "stopped: 0x%lx, %u calls\n", Status, Calls);

    Calls = 0;
    Raise = TRUE;
    StartSeh()
        LdrEnumerateLoadedModules(0, CountModule, InvalidPointer);
    EndSeh(STATUS_ILLEGAL_INSTRUCTION);
    Raise = FALSE;
    ok(Calls == 1, "raised: %u calls\n", Calls);
    ok(IsLockFree(), "the lock is still held after an exception\n");
}

static ULONG CountedModules(void)
{
    Calls = StopAfter = 0;
    LdrEnumerateLoadedModules(0, CountModule, InvalidPointer);
    return Calls;
}

static void TestQuery(void)
{
    static const WCHAR Part[] = L"0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF\\";
    static WCHAR Path[1024], System[MAX_PATH];
    ULONG Size = HEADER_SIZE + 256 * sizeof(RTL_PROCESS_MODULE_INFORMATION), Needed, Expected, i, Total = CountedModules();
    PRTL_PROCESS_MODULES Modules = HeapAlloc(GetProcessHeap(), 0, Size);
    static const UINT Lengths[] = { 200, 255, 256, 300 };
    UNICODE_STRING Name;
    NTSTATUS Status;
    PVOID Base;
    size_t Root, Length;

    Expected = HEADER_SIZE + Total * sizeof(RTL_PROCESS_MODULE_INFORMATION);
    memset(Modules, 0, Size);
    Status = LdrQueryProcessModuleInformation(Modules, Size, &Needed);
    ok(Status == STATUS_SUCCESS && Needed == Expected, "all: 0x%lx, %lu of %lu bytes\n", Status, Needed, Expected);
    ok(Modules->NumberOfModules == Total, "%lu of %lu modules\n", Modules->NumberOfModules, Total);
    for (i = 0; i < Total; i++)
    {
        ok(Modules->Modules[i].Section == 0 && Modules->Modules[i].MappedBase == NULL && Modules->Modules[i].LoadOrderIndex == 0,
           "module %lu: section %lu, mapped at %p, order %u\n", i, Modules->Modules[i].Section, Modules->Modules[i].MappedBase,
           Modules->Modules[i].LoadOrderIndex);
        ok(Modules->Modules[i].InitOrderIndex >= 1 && Modules->Modules[i].InitOrderIndex <= Total, "module %lu: initialized as %u of %lu\n",
           i, Modules->Modules[i].InitOrderIndex, Total);
    }
    Status = LdrQueryProcessModuleInformation(Modules, HEADER_SIZE - 1, &Needed);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH && Needed == Expected, "no header: 0x%lx, %lu of %lu bytes\n", Status, Needed, Expected);
    Status = LdrQueryProcessModuleInformation(Modules, HEADER_SIZE, &Needed);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH && Needed == Expected, "header: 0x%lx, %lu of %lu bytes\n", Status, Needed, Expected);
    Modules->NumberOfModules = 0x55;
    Status = LdrQueryProcessModuleInformation(Modules, HEADER_SIZE + sizeof(RTL_PROCESS_MODULE_INFORMATION), &Needed);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH && Needed == Expected, "one: 0x%lx, %lu of %lu bytes\n", Status, Needed, Expected);
    ok(Modules->NumberOfModules == Total, "one: %lu of %lu modules\n", Modules->NumberOfModules, Total);

    /* A module whose path does not fit */
    GetSystemDirectoryW(System, _countof(System));
    StringCchCatW(System, _countof(System), L"\\version.dll");
    GetTempPathW(MAX_PATH, Path + 4);
    memcpy(Path, L"\\\\?\\", 4 * sizeof(WCHAR));
    Root = wcslen(Path);
    for (i = 0; i < _countof(Lengths); i++)
    {
        /* Each directory has at most 96 characters, the file name fills up */
        Path[Root] = UNICODE_NULL;
        for (Length = Root - 4; Lengths[i] - Length > _countof(Part) + 20; Length += _countof(Part) - 1)
        {
            StringCchCatW(Path, _countof(Path), Part);
            CreateDirectoryW(Path, NULL);
        }
        for (; Length < Lengths[i] - 4; Length++)
            Path[Length + 4] = L'm';
        StringCchCopyW(Path + Length + 4, _countof(Path) - Length - 4, L".dll");
        ok(CopyFileW(System, Path, FALSE), "%u characters: CopyFileW failed with error %lu\n", Lengths[i], GetLastError());

        RtlInitUnicodeString(&Name, Path + 4);
        Status = LdrLoadDll(NULL, NULL, &Name, &Base);
        ok(Status == STATUS_SUCCESS, "%u characters: load gave 0x%lx\n", Lengths[i], Status);
        if (NT_SUCCESS(Status))
        {
            Status = LdrQueryProcessModuleInformation(Modules, Size, &Needed);
            ok(Status == (Lengths[i] <= 255 ? STATUS_SUCCESS : STATUS_BUFFER_OVERFLOW), "%u characters: query gave 0x%lx, %lu modules, %lu bytes\n",
               Lengths[i], Status, Modules->NumberOfModules, Needed);
            LdrUnloadDll(Base);
        }
        DeleteFileW(Path);
        while (wcslen(Path) > Root)
        {
            *wcsrchr(Path, L'\\') = UNICODE_NULL;
            if (wcslen(Path) > Root)
                RemoveDirectoryW(Path);
        }
        Path[Root - 1] = L'\\';
    }
    HeapFree(GetProcessHeap(), 0, Modules);
}

static UINT Imports;

static VOID NTAPI CountImport(PVOID Context, PSTR Name)
{
    ok(Context == InvalidPointer && Name && *Name, "context %p, import %p\n", Context, Name);
    Imports++;
    if (Raise)
        RaiseException(STATUS_ILLEGAL_INSTRUCTION, 0, 0, NULL);
}

static void TestChecksum(void)
{
    WCHAR Path[MAX_PATH], Copy[MAX_PATH];
    USHORT Characteristics = 0;
    NTSTATUS Status;
    HANDLE File;
    DWORD Written;

    GetSystemDirectoryW(Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"\\kernel32.dll");
    File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with error %lu\n", GetLastError());
    Status = LdrVerifyImageMatchesChecksum(File, NULL, NULL, NULL);
    ok(Status == STATUS_SUCCESS, "no callback: 0x%lx\n", Status);
    Status = LdrVerifyImageMatchesChecksum(File, NULL, NULL, &Characteristics);
    ok(Status == STATUS_SUCCESS, "characteristics alone: 0x%lx\n", Status);
    ok(Characteristics & IMAGE_FILE_DLL, "characteristics alone: %x\n", Characteristics);
    Characteristics = 0;
    Status = LdrVerifyImageMatchesChecksum(File, CountImport, InvalidPointer, &Characteristics);
    ok(Status == STATUS_SUCCESS && Imports, "imports: 0x%lx, %u\n", Status, Imports);
    ok(Characteristics & IMAGE_FILE_DLL, "imports: %x\n", Characteristics);
    Raise = TRUE;
    Imports = 0;
    Status = LdrVerifyImageMatchesChecksum(File, CountImport, InvalidPointer, &Characteristics);
    ok(Status == STATUS_IMAGE_CHECKSUM_MISMATCH && Imports == 1, "exception: 0x%lx, %u\n", Status, Imports);
    Raise = FALSE;
    CloseHandle(File);

    /* One bit in the middle of a copy */
    GetTempPathW(_countof(Copy), Copy);
    StringCchCatW(Copy, _countof(Copy), L"ldrmodules.dll");
    CopyFileW(Path, Copy, FALSE);
    File = CreateFileW(Copy, GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with error %lu\n", GetLastError());
    SetFilePointer(File, 0x4000, NULL, FILE_BEGIN);
    ReadFile(File, Path, 2, &Written, NULL);
    Path[0] ^= 1;
    SetFilePointer(File, 0x4000, NULL, FILE_BEGIN);
    WriteFile(File, Path, 2, &Written, NULL);
    Imports = 0;
    Status = LdrVerifyImageMatchesChecksum(File, CountImport, InvalidPointer, &Characteristics);
    ok(Status == STATUS_IMAGE_CHECKSUM_MISMATCH && !Imports, "changed file: 0x%lx, %u\n", Status, Imports);
    Status = LdrVerifyImageMatchesChecksum((HANDLE)((ULONG_PTR)File | 1), CountImport, InvalidPointer, &Characteristics);
    ok(Status == STATUS_SUCCESS && Imports, "changed file, trusted: 0x%lx, %u\n", Status, Imports);
    CloseHandle(File);
    DeleteFileW(Copy);
}

START_TEST(LdrLoadedModules)
{
    HANDLE Thread;

    Ask = CreateEventW(NULL, FALSE, FALSE, NULL);
    Answered = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, Asker, NULL, 0, NULL);
    ok(IsLockFree(), "the lock is held at the start\n");

    TestLock();
    TestUnknownModule();
    TestEnumerate();
    TestQuery();
    TestChecksum();

    Stop = TRUE;
    SetEvent(Ask);
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    CloseHandle(Ask);
    CloseHandle(Answered);
}
