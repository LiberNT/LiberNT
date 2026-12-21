/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for minidumps of a process snapshot with captured threads
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <dbghelp.h>
#include <processsnapshot.h>
#include <wine/test.h>

#define REPORT_TYPE (MINIDUMP_TYPE)(MiniDumpWithHandleData | MiniDumpWithUnloadedModules | \
                                    MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithProcessThreadData | \
                                    MiniDumpWithFullMemoryInfo | MiniDumpWithThreadInfo | \
                                    MiniDumpWithTokenInformation)
#define MAX_THREADS 16

typedef DWORD (WINAPI *PSS_CAPTURE)(HANDLE, PSS_CAPTURE_FLAGS, DWORD, HPSS *);
typedef DWORD (WINAPI *PSS_FREE)(HANDLE, HPSS);
typedef DWORD (WINAPI *PSS_WALK)(HPSS, PSS_WALK_INFORMATION_CLASS, HPSSWALK, PVOID, DWORD);
typedef DWORD (WINAPI *PSS_MARKER_CREATE)(PSS_ALLOCATOR const *, HPSSWALK *);
typedef DWORD (WINAPI *PSS_MARKER_FREE)(HPSSWALK);

typedef struct _CHILD_CONTROL
{
    HANDLE Ready;
    HANDLE Stop;
    DWORD ThreadId;
    ULONG64 Marker;
} CHILD_CONTROL;

typedef struct _THREAD_STATE
{
    HPSS Snapshot;
    ULONG Included;
    ULONG Written;
    ULONG Unknown;
    const PSS_THREAD_ENTRY *Entries;
    ULONG Count;
} THREAD_STATE;

static PSS_CAPTURE Capture;
static PSS_FREE Free;
static PSS_WALK Walk;
static PSS_MARKER_CREATE MarkerCreate;
static PSS_MARKER_FREE MarkerFree;

static DWORD WINAPI
ChildThread(PVOID Parameter)
{
    CHILD_CONTROL *Control = Parameter;
    volatile BYTE Marker[64];
    ULONG Index;

    for (Index = 0; Index < sizeof(Marker); Index++) Marker[Index] = 0x5c;
    Control->Marker = (ULONG_PTR)Marker;
    Control->ThreadId = GetCurrentThreadId();
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    SetEvent(Control->Ready);
    WaitForSingleObject(Control->Stop, INFINITE);
    return Marker[0];
}

static void
RunChild(HANDLE Mapping)
{
    CHILD_CONTROL *Control = MapViewOfFile(Mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*Control));
    HANDLE Thread;

    if (!Control) ExitProcess(1);
    Thread = CreateThread(NULL, 0, ChildThread, Control, 0, NULL);
    if (!Thread) ExitProcess(2);
    WaitForSingleObject(Thread, INFINITE);
    ExitProcess(0);
}

static const PSS_THREAD_ENTRY *
FindEntry(const PSS_THREAD_ENTRY *Entries, ULONG Count, DWORD ThreadId)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
        if (Entries[Index].ThreadId == ThreadId) return &Entries[Index];
    return NULL;
}

static BOOL CALLBACK
ThreadsCallback(PVOID Parameter, PMINIDUMP_CALLBACK_INPUT Input, PMINIDUMP_CALLBACK_OUTPUT Output)
{
    THREAD_STATE *State = Parameter;

    switch (Input->CallbackType)
    {
        case IsProcessSnapshotCallback:
            Output->Status = S_FALSE;
            return TRUE;
        case IncludeThreadCallback:
            State->Included++;
            if (!FindEntry(State->Entries, State->Count, Input->IncludeThread.ThreadId)) State->Unknown++;
            return TRUE;
        case ThreadCallback:
            State->Written++;
            if (!FindEntry(State->Entries, State->Count, Input->Thread.ThreadId)) State->Unknown++;
            return TRUE;
        case IncludeModuleCallback:
        case ModuleCallback:
            return TRUE;
        default:
            return FALSE;
    }
}

static ULONG64
Time(FILETIME Value)
{
    return ((ULONG64)Value.dwHighDateTime << 32) | Value.dwLowDateTime;
}

static const BYTE *
FindMemory(const BYTE *Base, ULONG64 Address, ULONG Length)
{
    MINIDUMP_DIRECTORY *Directory;
    MINIDUMP_MEMORY_LIST *List = NULL;
    ULONG Size, Index;

    if (!MiniDumpReadDumpStream((PVOID)Base, MemoryListStream, &Directory, (PVOID *)&List, &Size) || !List) return NULL;
    for (Index = 0; Index < List->NumberOfMemoryRanges; Index++)
    {
        const MINIDUMP_MEMORY_DESCRIPTOR *Range = &List->MemoryRanges[Index];

        if (Address >= Range->StartOfMemoryRange &&
            Address + Length <= Range->StartOfMemoryRange + Range->Memory.DataSize)
        {
            return Base + Range->Memory.Rva + (SIZE_T)(Address - Range->StartOfMemoryRange);
        }
    }
    return NULL;
}

static void
CheckThreadList(const BYTE *Base, const THREAD_STATE *State, const CHILD_CONTROL *Control)
{
    MINIDUMP_DIRECTORY *Directory;
    MINIDUMP_THREAD_LIST *Threads = NULL;
    ULONG Size, Index, Byte;
    const BYTE *Frame;
    BOOL Result, Found = FALSE;

    Result = MiniDumpReadDumpStream((PVOID)Base, ThreadListStream, &Directory, (PVOID *)&Threads, &Size);
    ok(Result && Threads, "No thread list\n");
    if (!Result || !Threads) return;

    ok(Threads->NumberOfThreads == State->Count, "%u threads, expected %lu\n", Threads->NumberOfThreads, State->Count);
    for (Index = 0; Index < Threads->NumberOfThreads; Index++)
    {
        const MINIDUMP_THREAD *Thread = &Threads->Threads[Index];
        const PSS_THREAD_ENTRY *Entry = FindEntry(State->Entries, State->Count, Thread->ThreadId);

        ok(Entry != NULL, "Thread %u was not captured\n", Thread->ThreadId);
        if (!Entry) continue;

        ok(Thread->PriorityClass == BELOW_NORMAL_PRIORITY_CLASS, "Priority class %#x\n", Thread->PriorityClass);
        ok(Thread->Priority == (ULONG)Entry->BasePriority, "Priority %d, expected %d\n", Thread->Priority, Entry->BasePriority);
        ok(Thread->SuspendCount == Entry->SuspendCount, "Suspend count %u, expected %u\n", Thread->SuspendCount, Entry->SuspendCount);
        ok(Thread->ThreadContext.DataSize == sizeof(CONTEXT), "Context of %u bytes\n", Thread->ThreadContext.DataSize);
        if (Thread->ThreadId == Control->ThreadId)
        {
            Found = TRUE;
            ok(Thread->Priority == THREAD_PRIORITY_ABOVE_NORMAL, "The waiting thread has priority %d\n", Thread->Priority);
        }
        if (!Entry->ContextRecord)
        {
            ok(Thread->Teb == 0, "TEB %I64x without a context\n", Thread->Teb);
            ok(Thread->Stack.StartOfMemoryRange == 0 && Thread->Stack.Memory.DataSize == 0,
               "Stack %I64x of %u bytes without a context\n", Thread->Stack.StartOfMemoryRange, Thread->Stack.Memory.DataSize);
            continue;
        }

        ok(Thread->Teb == (ULONG_PTR)Entry->TebBaseAddress, "TEB %I64x, expected %p\n", Thread->Teb, Entry->TebBaseAddress);
        ok(!memcmp(Base + Thread->ThreadContext.Rva, Entry->ContextRecord, sizeof(CONTEXT)), "The context is not the captured one\n");
        if (Thread->ThreadId != Control->ThreadId) continue;
        ok(Control->Marker >= Thread->Stack.StartOfMemoryRange &&
           Control->Marker + 64 <= Thread->Stack.StartOfMemoryRange + Thread->Stack.Memory.DataSize,
           "The thread's frame %I64x is not in its stack %I64x of %u bytes\n", Control->Marker,
           Thread->Stack.StartOfMemoryRange, Thread->Stack.Memory.DataSize);
        Frame = FindMemory(Base, Control->Marker, 64);
        ok(Frame != NULL, "The thread's frame is not in the memory list\n");
        if (!Frame) continue;
        Byte = 0;
        while (Byte < 64 && Frame[Byte] == 0x5c) Byte++;
        ok(Byte == 64, "The thread's frame differs at byte %lu\n", Byte);
    }
    ok(Found, "The waiting thread is missing\n");
}

static void
CheckThreadInfo(const BYTE *Base, const THREAD_STATE *State)
{
    MINIDUMP_DIRECTORY *Directory;
    MINIDUMP_THREAD_INFO_LIST *List = NULL;
    ULONG Size, Index;
    BOOL Result;

    Result = MiniDumpReadDumpStream((PVOID)Base, ThreadInfoListStream, &Directory, (PVOID *)&List, &Size);
    ok(Result && List, "No thread information list\n");
    if (!Result || !List) return;

    ok(List->NumberOfEntries == State->Count, "%lu entries, expected %lu\n", List->NumberOfEntries, State->Count);
    for (Index = 0; Index < List->NumberOfEntries; Index++)
    {
        const MINIDUMP_THREAD_INFO *Info = (const MINIDUMP_THREAD_INFO *)
            ((const BYTE *)List + List->SizeOfHeader + Index * List->SizeOfEntry);
        const PSS_THREAD_ENTRY *Entry = FindEntry(State->Entries, State->Count, Info->ThreadId);

        ok(Entry != NULL, "Thread %u was not captured\n", Info->ThreadId);
        if (!Entry) continue;
        ok(Info->DumpFlags == (Entry->ContextRecord ? 0 : MINIDUMP_THREAD_INFO_INVALID_CONTEXT), "Flags %#x\n", Info->DumpFlags);
        ok(Info->DumpError == (Entry->ContextRecord ? 0 : (ULONG)E_INVALIDARG), "Error %#x\n", Info->DumpError);
        ok(Info->ExitStatus == Entry->ExitStatus, "Exit status %#x, expected %#lx\n", Info->ExitStatus, Entry->ExitStatus);
        ok(Info->CreateTime == Time(Entry->CreateTime), "Creation time %I64x, expected %I64x\n", Info->CreateTime, Time(Entry->CreateTime));
        ok(Info->ExitTime == Time(Entry->ExitTime), "Exit time %I64x, expected %I64x\n", Info->ExitTime, Time(Entry->ExitTime));
        ok(Info->KernelTime == Time(Entry->KernelTime), "Kernel time %I64x, expected %I64x\n", Info->KernelTime, Time(Entry->KernelTime));
        ok(Info->UserTime == Time(Entry->UserTime), "User time %I64x, expected %I64x\n", Info->UserTime, Time(Entry->UserTime));
        ok(Info->StartAddress == (ULONG_PTR)Entry->Win32StartAddress, "Start address %I64x, expected %p\n",
           Info->StartAddress, Entry->Win32StartAddress);
        ok(Info->Affinity == Entry->AffinityMask, "Affinity %I64x, expected %I64x\n", Info->Affinity, (ULONG64)Entry->AffinityMask);
    }
}

static void
CheckDump(const char *Name, HPSS Snapshot, DWORD ProcessId, MINIDUMP_TYPE Type, const PSS_THREAD_ENTRY *Entries,
          ULONG Count, const CHILD_CONTROL *Control)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    THREAD_STATE State = { Snapshot, 0, 0, 0, Entries, Count };
    MINIDUMP_CALLBACK_INFORMATION Callback = { ThreadsCallback, &State };
    HANDLE File, Mapping;
    PVOID Base;
    BOOL Result;

    winetest_push_context("%s", Name);
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetTempFileNameW(Directory, L"thr", 0, Path);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Result = MiniDumpWriteDump((HANDLE)Snapshot, ProcessId, File, Type, NULL, NULL, &Callback);
    ok(Result, "The dump failed with %#lx\n", GetLastError());
    ok(State.Included == Count, "%lu threads were offered, expected %lu\n", State.Included, Count);
    ok(State.Written == Count, "%lu threads were written, expected %lu\n", State.Written, Count);
    ok(State.Unknown == 0, "%lu callbacks named a thread that was not captured\n", State.Unknown);

    if (Result)
    {
        Mapping = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        Base = Mapping ? MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
        ok(Base != NULL, "The dump cannot be mapped, error %lu\n", GetLastError());
        if (Base)
        {
            CheckThreadList(Base, &State, Control);
            if (Type & MiniDumpWithThreadInfo) CheckThreadInfo(Base, &State);
            UnmapViewOfFile(Base);
        }
        if (Mapping) CloseHandle(Mapping);
    }
    CloseHandle(File);
    DeleteFileW(Path);
    winetest_pop_context();
}

static ULONG
ReadThreads(HPSS Snapshot, PSS_THREAD_ENTRY *Entries, CONTEXT *Contexts)
{
    HPSSWALK Marker = NULL;
    ULONG Count = 0;
    DWORD Error;

    Error = MarkerCreate(NULL, &Marker);
    ok(Error == ERROR_SUCCESS, "PssWalkMarkerCreate returned %lu\n", Error);
    if (Error) return 0;
    while (Count < MAX_THREADS && !(Error = Walk(Snapshot, PSS_WALK_THREADS, Marker, &Entries[Count], sizeof(*Entries))))
    {
        if (Entries[Count].ContextRecord)
        {
            ok(Entries[Count].SizeOfContextRecord == sizeof(CONTEXT), "A context of %u bytes was captured\n",
               Entries[Count].SizeOfContextRecord);
            Contexts[Count] = *Entries[Count].ContextRecord;
            Entries[Count].ContextRecord = &Contexts[Count];
        }
        Count++;
    }
    ok(Error == ERROR_NO_MORE_ITEMS, "PssWalkSnapshot returned %lu after %lu threads\n", Error, Count);
    MarkerFree(Marker);
    return Count;
}

START_TEST(MiniDumpThreads)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    STARTUPINFOA Startup = { sizeof(Startup) };
    static CONTEXT Contexts[MAX_THREADS], BareContexts[MAX_THREADS];
    PSS_THREAD_ENTRY Entries[MAX_THREADS], Bare[MAX_THREADS];
    PROCESS_INFORMATION Child;
    CHILD_CONTROL *Control;
    char **Arguments, Line[2 * MAX_PATH];
    HPSS Full = NULL, NoContext = NULL;
    ULONG Count, BareCount;
    HANDLE Mapping;
    DWORD Error;

    if (winetest_get_mainargs(&Arguments) == 4) RunChild((HANDLE)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 16));

    Capture = (PSS_CAPTURE)GetProcAddress(Kernel32, "PssCaptureSnapshot");
    Free = (PSS_FREE)GetProcAddress(Kernel32, "PssFreeSnapshot");
    Walk = (PSS_WALK)GetProcAddress(Kernel32, "PssWalkSnapshot");
    MarkerCreate = (PSS_MARKER_CREATE)GetProcAddress(Kernel32, "PssWalkMarkerCreate");
    MarkerFree = (PSS_MARKER_FREE)GetProcAddress(Kernel32, "PssWalkMarkerFree");
    ok(Capture && Free && Walk && MarkerCreate && MarkerFree, "The snapshot functions are missing\n");
    if (!Capture || !Free || !Walk || !MarkerCreate || !MarkerFree) return;

    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &Inherit, PAGE_READWRITE, 0, sizeof(*Control), NULL);
    Control = MapViewOfFile(Mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*Control));
    ok(Control != NULL, "The control block cannot be mapped, error %lu\n", GetLastError());
    if (!Control) return;
    Control->Ready = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Control->Stop = CreateEventW(&Inherit, TRUE, FALSE, NULL);

    sprintf(Line, "\"%s\" MiniDumpThreads child %I64x", Arguments[0], (ULONG64)(ULONG_PTR)Mapping);
    if (!CreateProcessA(NULL, Line, NULL, NULL, TRUE, BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &Startup, &Child))
    {
        ok(FALSE, "CreateProcessA failed with %lu\n", GetLastError());
        return;
    }
    Error = WaitForMultipleObjects(2, (HANDLE[]){ Control->Ready, Child.hProcess }, FALSE, INFINITE);
    ok(Error == WAIT_OBJECT_0, "The child ended early\n");

    Error = Capture(Child.hProcess, PSS_CAPTURE_VA_CLONE | PSS_CAPTURE_THREADS | PSS_CAPTURE_THREAD_CONTEXT, CONTEXT_ALL, &Full);
    ok(Error == ERROR_SUCCESS, "Capturing the contexts returned %lu\n", Error);
    Error = Capture(Child.hProcess, PSS_CAPTURE_VA_CLONE | PSS_CAPTURE_THREADS, 0, &NoContext);
    ok(Error == ERROR_SUCCESS, "Capturing the threads returned %lu\n", Error);
    if (Full && NoContext)
    {
        Count = ReadThreads(Full, Entries, Contexts);
        BareCount = ReadThreads(NoContext, Bare, BareContexts);
        ok(FindEntry(Entries, Count, Control->ThreadId) != NULL, "The waiting thread was not captured\n");

        CheckDump("normal", Full, Child.dwProcessId, MiniDumpNormal, Entries, Count, Control);
        CheckDump("report", Full, Child.dwProcessId, REPORT_TYPE, Entries, Count, Control);
        CheckDump("no context", NoContext, Child.dwProcessId, REPORT_TYPE, Bare, BareCount, Control);

        SetEvent(Control->Stop);
        WaitForSingleObject(Child.hProcess, INFINITE);
        CheckDump("after exit", Full, Child.dwProcessId, REPORT_TYPE, Entries, Count, Control);
    }
    SetEvent(Control->Stop);
    WaitForSingleObject(Child.hProcess, INFINITE);
    if (Full) Free(GetCurrentProcess(), Full);
    if (NoContext) Free(GetCurrentProcess(), NoContext);
    CloseHandle(Child.hThread);
    CloseHandle(Child.hProcess);
    CloseHandle(Control->Ready);
    CloseHandle(Control->Stop);
    UnmapViewOfFile(Control);
    CloseHandle(Mapping);
}
