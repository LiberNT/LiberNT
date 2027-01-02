/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test toolhelp snapshots
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <tlhelp32.h>
#include <ndk/obfuncs.h>

#define KEPT 0xDEAD
#define EXPECT(Call, Result, Error) \
    do { BOOL _r; DWORD _e; SetLastError(KEPT); _r = (Call); _e = GetLastError(); \
         ok(_r == (Result) && _e == (Error), #Call ": %d/%lu\n", _r, _e); } while (0)

static void
TestAccess(void)
{
    static const DWORD Flags[] = { TH32CS_SNAPTHREAD, TH32CS_SNAPPROCESS, TH32CS_SNAPMODULE, TH32CS_SNAPALL };
    OBJECT_BASIC_INFORMATION Basic;
    HANDLE Snapshot;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Flags); i++)
    {
        Snapshot = CreateToolhelp32Snapshot(Flags[i], 0);
        ok(Snapshot != INVALID_HANDLE_VALUE, "flags %lx: CreateToolhelp32Snapshot failed %lu\n", Flags[i], GetLastError());
        if (Snapshot == INVALID_HANDLE_VALUE)
            continue;

        Status = NtQueryObject(Snapshot, ObjectBasicInformation, &Basic, sizeof(Basic), NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok(Basic.GrantedAccess == (STANDARD_RIGHTS_REQUIRED | SECTION_QUERY | SECTION_MAP_READ | SECTION_MAP_WRITE),
               "flags %lx: granted access %lx\n", Flags[i], Basic.GrantedAccess);
        }
        CloseHandle(Snapshot);
    }
}

static void
TestCreate(void)
{
    static const struct { DWORD Flags, Id, Error; } Tests[] =
    {
        { 0, 4, 0 }, { 0, 0x7FFFFFF0, 0 }, { 0x100, 0, 0 }, { TH32CS_SNAPPROCESS, 0x7FFFFFF0, 0 },
        { TH32CS_SNAPTHREAD, 4, 0 }, { TH32CS_SNAPMODULE32, 0, 0 },
        { TH32CS_SNAPHEAPLIST, 4, ERROR_ACCESS_DENIED }, { TH32CS_SNAPMODULE, 4, ERROR_ACCESS_DENIED },
        { TH32CS_SNAPMODULE32, 4, ERROR_ACCESS_DENIED }, { TH32CS_SNAPALL, 4, ERROR_ACCESS_DENIED },
        { TH32CS_SNAPHEAPLIST, 0x7FFFFFF0, ERROR_INVALID_PARAMETER }, { TH32CS_SNAPMODULE, 0x7FFFFFF0, ERROR_INVALID_PARAMETER },
        { TH32CS_SNAPMODULE32, 0x7FFFFFF0, ERROR_INVALID_PARAMETER },
    };
    HANDLE Snapshot;
    DWORD Error, Flags, i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        SetLastError(KEPT);
        Snapshot = CreateToolhelp32Snapshot(Tests[i].Flags, Tests[i].Id);
        Error = GetLastError();
        ok((Snapshot != INVALID_HANDLE_VALUE) == !Tests[i].Error && Snapshot != NULL, "%lu: handle %p\n", i, Snapshot);
        ok(Error == (Tests[i].Error ? Tests[i].Error : KEPT), "%lu: error %lu\n", i, Error);
        if (Snapshot && Snapshot != INVALID_HANDLE_VALUE)
            CloseHandle(Snapshot);
    }

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId() + 1);
    ok(Snapshot != INVALID_HANDLE_VALUE, "the low bits of an id count for modules\n");
    CloseHandle(Snapshot);
    EXPECT(CreateToolhelp32Snapshot(TH32CS_SNAPHEAPLIST, GetCurrentProcessId() + 1) != INVALID_HANDLE_VALUE, FALSE, ERROR_INVALID_PARAMETER);

    for (i = 0; i < 2; i++)
    {
        Snapshot = CreateToolhelp32Snapshot(i ? TH32CS_INHERIT : 0, 0);
        ok(GetHandleInformation(Snapshot, &Flags) && Flags == (i ? HANDLE_FLAG_INHERIT : 0), "flags %lx\n", Flags);
        CloseHandle(Snapshot);
    }
}

typedef BOOL (WINAPI *PFN_ENTRY)(HANDLE, PVOID);

static void
CheckSizes(int Line, HANDLE Snapshot, PFN_ENTRY Function, SIZE_T Size, BOOL Narrow, BOOL Larger, DWORD Error)
{
    union { DWORD Small; SIZE_T Large; UCHAR Bytes[2048]; } Entry;
    LONG Delta;

    for (Delta = -8; Delta <= 8; Delta += 4)
    {
        BOOL Expected = !Delta || (Delta > 0 && Larger), Result;
        DWORD Last;

        memset(&Entry, 0x55, sizeof(Entry));
        if (Narrow)
            Entry.Small = (DWORD)(Size + Delta);
        else
            Entry.Large = Size + Delta;
        SetLastError(KEPT);
        Result = Function(Snapshot, &Entry);
        Last = GetLastError();
        ok_(__FILE__, Line)(Result == Expected && Last == (Expected ? KEPT : Error), "%ld: %d/%lu\n", Delta, Result, Last);
        ok_(__FILE__, Line)((Narrow ? Entry.Small : Entry.Large) == Size + Delta, "%ld: size changed\n", Delta);
        ok_(__FILE__, Line)(Entry.Bytes[Size] == 0x55, "%ld: wrote past the entry\n", Delta);
    }
    if (Narrow)
        Entry.Small = (DWORD)Size;
    else
        Entry.Large = Size;
    SetLastError(KEPT);
    ok_(__FILE__, Line)(!Function(NULL, &Entry) && GetLastError() == ERROR_INVALID_HANDLE, "error %lu\n", GetLastError());
    memset(&Entry, 0, sizeof(Entry));
    SetLastError(KEPT);
    ok_(__FILE__, Line)(!Function(NULL, &Entry) && GetLastError() == Error, "error %lu\n", GetLastError());
}

static void
TestSizes(void)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPALL, 0);

#define SIZES(Function, Type, Narrow, Larger, Error) \
    CheckSizes(__LINE__, Snapshot, (PFN_ENTRY)Function, sizeof(Type), Narrow, Larger, Error)
    SIZES(Process32FirstW, PROCESSENTRY32W, TRUE, FALSE, ERROR_BAD_LENGTH);
    SIZES(Process32NextW, PROCESSENTRY32W, TRUE, FALSE, ERROR_BAD_LENGTH);
    SIZES(Process32First, PROCESSENTRY32, TRUE, TRUE, ERROR_BAD_LENGTH);
    SIZES(Thread32First, THREADENTRY32, TRUE, FALSE, ERROR_BAD_LENGTH);
    SIZES(Thread32Next, THREADENTRY32, TRUE, FALSE, ERROR_BAD_LENGTH);
    SIZES(Module32FirstW, MODULEENTRY32W, TRUE, FALSE, ERROR_BAD_LENGTH);
    SIZES(Module32NextW, MODULEENTRY32W, TRUE, FALSE, ERROR_BAD_LENGTH);
    SIZES(Module32First, MODULEENTRY32, TRUE, TRUE, ERROR_INVALID_PARAMETER);
    SIZES(Heap32ListFirst, HEAPLIST32, FALSE, FALSE, ERROR_BAD_LENGTH);
    CloseHandle(Snapshot);
}

static void
TestProcesses(void)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    PROCESSENTRY32 EntryA = { sizeof(EntryA) };
    THREADENTRY32 Thread = { sizeof(Thread) };
    MODULEENTRY32W Module = { sizeof(Module) };
    HEAPLIST32 List = { sizeof(List) };
    BOOL Self = FALSE, SelfThread = FALSE;
    HANDLE Snapshot;
    WCHAR Path[MAX_PATH];
    CHAR Name[MAX_PATH];

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    Entry.th32ProcessID = EntryA.th32ProcessID = Thread.th32ThreadID = 7;
    EXPECT(Process32NextW(Snapshot, &Entry), FALSE, ERROR_NO_MORE_FILES);
    ok(Entry.th32ProcessID == 7, "process %lu\n", Entry.th32ProcessID);
    EXPECT(Process32FirstW(Snapshot, &Entry), FALSE, ERROR_NO_MORE_FILES);
    ok(Entry.dwSize == sizeof(Entry) && !Entry.th32ProcessID, "size %lu, process %lu\n", Entry.dwSize, Entry.th32ProcessID);
    EXPECT(Process32First(Snapshot, &EntryA), FALSE, ERROR_NO_MORE_FILES);
    ok(EntryA.dwSize == sizeof(EntryA) && !EntryA.th32ProcessID, "size %lu, process %lu\n", EntryA.dwSize, EntryA.th32ProcessID);
    EXPECT(Thread32First(Snapshot, &Thread), FALSE, ERROR_NO_MORE_FILES);
    ok(Thread.dwSize == sizeof(Thread) && !Thread.th32ThreadID, "size %lu, thread %lu\n", Thread.dwSize, Thread.th32ThreadID);
    CloseHandle(Snapshot);

    /* The entries are only filled in for the flag of their own */
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    EXPECT(Process32FirstW(Snapshot, &Entry), TRUE, KEPT);
    CloseHandle(Snapshot);
    Entry.dwSize = sizeof(Entry);

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS | TH32CS_SNAPTHREAD, 0);
    EXPECT(Process32NextW(Snapshot, &Entry), TRUE, KEPT);
    EXPECT(Process32FirstW(Snapshot, &Entry), TRUE, KEPT);
    ok(!Entry.th32ProcessID && !Entry.cntUsage && !Entry.th32DefaultHeapID && !Entry.th32ModuleID &&
       !Entry.th32ParentProcessID && !Entry.pcPriClassBase && !Entry.dwFlags, "wrong first process\n");
    ok(!wcscmp(Entry.szExeFile, L"[System Process]"), "name '%S'\n", Entry.szExeFile);
    EXPECT(Process32NextW(Snapshot, &Entry), TRUE, KEPT);
    ok(!wcscmp(Entry.szExeFile, L"System") && Entry.th32ProcessID == 4, "name '%S'\n", Entry.szExeFile);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    do
    {
        if (Entry.th32ProcessID == GetCurrentProcessId())
        {
            Self = TRUE;
            ok(!_wcsicmp(Entry.szExeFile, wcsrchr(Path, L'\\') + 1), "name '%S'\n", Entry.szExeFile);
            ok(Entry.cntThreads >= 1 && Entry.pcPriClassBase == 8, "threads %lu priority %ld\n", Entry.cntThreads, Entry.pcPriClassBase);
        }
    } while (Process32NextW(Snapshot, &Entry));
    ok(Self, "this process is missing\n");
    Entry.th32ProcessID = 1;
    EXPECT(Process32NextW(Snapshot, &Entry), FALSE, ERROR_NO_MORE_FILES);
    EXPECT(Process32NextW(Snapshot, &Entry), FALSE, ERROR_NO_MORE_FILES);
    ok(Entry.th32ProcessID == 1, "the entry changed\n");
    EXPECT(Process32First(Snapshot, &EntryA), TRUE, KEPT);
    ok(!strcmp(EntryA.szExeFile, "[System Process]"), "name '%s'\n", EntryA.szExeFile);
    WideCharToMultiByte(CP_ACP, 0, wcsrchr(Path, L'\\') + 1, -1, Name, sizeof(Name), NULL, NULL);
    while (Process32Next(Snapshot, &EntryA) && EntryA.th32ProcessID != GetCurrentProcessId());
    ok(!_stricmp(EntryA.szExeFile, Name), "name '%s'\n", EntryA.szExeFile);

    EXPECT(Thread32First(Snapshot, &Thread), TRUE, KEPT);
    do
    {
        if (Thread.th32ThreadID == GetCurrentThreadId())
        {
            SelfThread = TRUE;
            ok(Thread.th32OwnerProcessID == GetCurrentProcessId() && !Thread.cntUsage && !Thread.tpDeltaPri &&
               !Thread.dwFlags && Thread.tpBasePri == 8, "owner %lx priority %ld\n", Thread.th32OwnerProcessID, Thread.tpBasePri);
        }
    } while (Thread32Next(Snapshot, &Thread));
    ok(SelfThread, "this thread is missing\n");
    EXPECT(Module32FirstW(Snapshot, &Module), FALSE, ERROR_NO_MORE_FILES);
    EXPECT(Module32NextW(Snapshot, &Module), FALSE, ERROR_NO_MORE_FILES);
    EXPECT(Heap32ListFirst(Snapshot, &List), FALSE, ERROR_NO_MORE_FILES);
    CloseHandle(Snapshot);
}

static void
TestModules(void)
{
    MODULEENTRY32W Entry = { sizeof(Entry) };
    WCHAR Path[MAX_PATH];
    HMODULE Library;
    HANDLE Snapshot;
    ULONG Found = 0;

    Library = LoadLibraryW(L"cabinet.dll");
    LoadLibraryW(L"cabinet.dll");
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, 0);
    EXPECT(Module32FirstW(Snapshot, &Entry), TRUE, KEPT);
    ok(Entry.hModule == GetModuleHandleW(NULL), "first module %S\n", Entry.szModule);
    do
    {
        ok(Entry.th32ModuleID == 1 && Entry.th32ProcessID == GetCurrentProcessId(), "%S: id %lu\n", Entry.szModule, Entry.th32ModuleID);
        ok(Entry.GlblcntUsage == Entry.ProccntUsage && (HMODULE)Entry.modBaseAddr == Entry.hModule, "%S: count %lu\n", Entry.szModule, Entry.GlblcntUsage);
        GetModuleFileNameW(Entry.hModule, Path, ARRAYSIZE(Path));
        ok(!_wcsicmp(Path, Entry.szExePath), "path '%S' and '%S'\n", Entry.szExePath, Path);
        if (Entry.hModule == Library)
        {
            Found++;
            ok(Entry.GlblcntUsage == 2, "count %lu\n", Entry.GlblcntUsage);
        }
        else if (Entry.hModule == GetModuleHandleW(L"ntdll.dll") || Entry.hModule == GetModuleHandleW(NULL))
        {
            Found++;
            ok(Entry.GlblcntUsage == 0xFFFF, "count %lx\n", Entry.GlblcntUsage);
        }
    } while (Module32NextW(Snapshot, &Entry));
    ok(Found == 3, "%lu modules\n", Found);
    ok(GetLastError() == ERROR_NO_MORE_FILES, "error %lu\n", GetLastError());
    CloseHandle(Snapshot);
    FreeLibrary(Library);
    FreeLibrary(Library);

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE32, 0);
    EXPECT(Module32FirstW(Snapshot, &Entry), FALSE, ERROR_NO_MORE_FILES);
    CloseHandle(Snapshot);
}

static void
TestHeaps(void)
{
    static const SIZE_T Sizes[] = { 100, 200, 3000, 0x100000 };
    HANDLE Heap = HeapCreate(0, 0, 0), Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPHEAPLIST, 0);
    HEAPLIST32 List = { sizeof(List) };
    HEAPENTRY32 Entry = { sizeof(Entry) };
    BOOL Default = FALSE, Mine = FALSE, Found;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Sizes); i++)
        HeapAlloc(Heap, 0, Sizes[i]);

    EXPECT(Heap32ListFirst(Snapshot, &List), TRUE, KEPT);
    do
    {
        ok(List.th32ProcessID == GetCurrentProcessId(), "id %lx\n", List.th32ProcessID);
        ok(List.dwFlags == (List.th32HeapID == (ULONG_PTR)GetProcessHeap() ? HF32_DEFAULT : 0), "flags %lx\n", List.dwFlags);
        Default |= List.th32HeapID == (ULONG_PTR)GetProcessHeap();
        Mine |= List.th32HeapID == (ULONG_PTR)Heap;
    } while (Heap32ListNext(Snapshot, &List));
    ok(Default && Mine, "a heap is missing\n");
    EXPECT(Heap32ListNext(Snapshot, &List), FALSE, ERROR_NO_MORE_FILES);
    CloseHandle(Snapshot);

    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        Found = FALSE;
        EXPECT(Heap32First(&Entry, GetCurrentProcessId(), (ULONG_PTR)Heap), TRUE, KEPT);
        do
        {
            ok(Entry.dwSize == sizeof(Entry) && Entry.hHandle == Heap && Entry.dwFlags == LF32_FIXED && !Entry.dwLockCount &&
               Entry.th32ProcessID == GetCurrentProcessId() && Entry.th32HeapID == (ULONG_PTR)Heap, "wrong entry\n");
            Found |= Entry.dwBlockSize >= Sizes[i] && Entry.dwBlockSize < Sizes[i] + 32;
        } while (Heap32Next(&Entry));
        ok(GetLastError() == ERROR_NO_MORE_FILES, "error %lu\n", GetLastError());
        ok(Found, "block %lu is missing\n", i);
        EXPECT(Heap32Next(&Entry), FALSE, ERROR_NO_MORE_FILES);
    }
    HeapDestroy(Heap);

    EXPECT(Heap32First(&Entry, 0, (ULONG_PTR)GetProcessHeap()), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(Heap32First(&Entry, 0x7FFFFFF0, (ULONG_PTR)GetProcessHeap()), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(Heap32First(&Entry, GetCurrentProcessId(), 0x12340000), FALSE, KEPT);
    EXPECT(Heap32First(&Entry, GetCurrentProcessId(), 1), FALSE, KEPT);
    Entry.dwSize--;
    EXPECT(Heap32First(&Entry, GetCurrentProcessId(), (ULONG_PTR)GetProcessHeap()), FALSE, ERROR_BAD_LENGTH);
    EXPECT(Heap32Next(&Entry), FALSE, ERROR_BAD_LENGTH);
    Entry.dwSize += 2;
    EXPECT(Heap32First(&Entry, GetCurrentProcessId(), (ULONG_PTR)GetProcessHeap()), FALSE, ERROR_BAD_LENGTH);
}

static void
TestReadMemory(void)
{
    static const CHAR Source[8] = "toolhelp";
    DWORD Self = GetCurrentProcessId();
    CHAR Target[8];
    SIZE_T Read = 77;

    EXPECT(Toolhelp32ReadProcessMemory(Self, Source, Target, sizeof(Target), &Read), TRUE, KEPT);
    ok(Read == sizeof(Target) && !memcmp(Source, Target, sizeof(Target)), "read %Iu\n", (size_t)Read);
    EXPECT(Toolhelp32ReadProcessMemory(Self, Source, Target, sizeof(Target), NULL), TRUE, KEPT);
    EXPECT(Toolhelp32ReadProcessMemory(Self, (PVOID)8, Target, sizeof(Target), &Read), FALSE, ERROR_PARTIAL_COPY);
    ok(Read == 0, "read %Iu\n", (size_t)Read);
    Read = 77;
    EXPECT(Toolhelp32ReadProcessMemory(0, Source, Target, sizeof(Target), &Read), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(Toolhelp32ReadProcessMemory(0x7FFFFFF0, Source, Target, sizeof(Target), &Read), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(Toolhelp32ReadProcessMemory(4, Source, Target, sizeof(Target), &Read), FALSE, ERROR_ACCESS_DENIED);
    ok(Read == 77, "read %Iu\n", (size_t)Read);
}

START_TEST(ToolhelpSnapshot)
{
    TestAccess();
    TestCreate();
    TestSizes();
    TestProcesses();
    TestModules();
    TestHeaps();
    TestReadMemory();
}
