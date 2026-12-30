/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for MiniDumpWriteDump on the calling process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdio.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <dbghelp.h>
#include <wine/test.h>

#define REPORT_TYPE (MINIDUMP_TYPE)(MiniDumpWithHandleData | MiniDumpWithUnloadedModules | \
                                    MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithProcessThreadData | \
                                    MiniDumpWithFullMemoryInfo | MiniDumpWithThreadInfo | \
                                    MiniDumpWithTokenInformation)

typedef LONG (NTAPI *LOCK_LOADER)(ULONG, ULONG *, ULONG_PTR *);
typedef LONG (NTAPI *UNLOCK_LOADER)(ULONG, ULONG_PTR);

typedef struct _SELF_STATE
{
    DWORD Caller;
    DWORD Waiter;
    ULONG Calls;
    ULONG ForeignCalls;
    ULONG CallerIncluded;
    ULONG WaiterIncluded;
    ULONG CallerWritten;
    ULONG WaiterWritten;
} SELF_STATE;

static DWORD WINAPI
WaiterThread(PVOID Parameter)
{
    HANDLE *Events = Parameter;

    SetEvent(Events[0]);
    return WaitForSingleObject(Events[1], INFINITE);
}

static BOOL CALLBACK
SelfCallback(PVOID Parameter, PMINIDUMP_CALLBACK_INPUT Input, PMINIDUMP_CALLBACK_OUTPUT Output)
{
    SELF_STATE *State = Parameter;

    State->Calls++;
    if (GetCurrentThreadId() != State->Caller) State->ForeignCalls++;
    if (Input->CallbackType == IncludeThreadCallback)
    {
        if (Input->IncludeThread.ThreadId == State->Caller) State->CallerIncluded++;
        if (Input->IncludeThread.ThreadId == State->Waiter) State->WaiterIncluded++;
    }
    if (Input->CallbackType == ThreadCallback)
    {
        if (Input->Thread.ThreadId == State->Caller) State->CallerWritten++;
        if (Input->Thread.ThreadId == State->Waiter) State->WaiterWritten++;
    }
    if (Input->CallbackType == IsProcessSnapshotCallback || Input->CallbackType == VmStartCallback ||
        Input->CallbackType == IoStartCallback || Input->CallbackType == WriteKernelMinidumpCallback ||
        Input->CallbackType == MemoryCallback || Input->CallbackType == RemoveMemoryCallback ||
        Input->CallbackType == CancelCallback)
    {
        return FALSE;
    }
    return TRUE;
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
CheckThreads(const BYTE *Base, const SELF_STATE *State, const BYTE *Marker, SIZE_T MarkerSize, BOOL Info)
{
    MINIDUMP_DIRECTORY *Directory;
    MINIDUMP_THREAD_LIST *Threads = NULL;
    MINIDUMP_THREAD_INFO_LIST *Infos = NULL;
    const NT_TIB *Tib = (const NT_TIB *)NtCurrentTeb();
    ULONG Size, Index, Callers = 0, Waiters = 0;
    const BYTE *Frame;
    BOOL Result;

    Result = MiniDumpReadDumpStream((PVOID)Base, ThreadListStream, &Directory, (PVOID *)&Threads, &Size);
    ok(Result && Threads, "No thread list\n");
    if (!Result || !Threads) return;

    for (Index = 0; Index < Threads->NumberOfThreads; Index++)
    {
        const MINIDUMP_THREAD *Thread = &Threads->Threads[Index];
        ULONG64 Start = Thread->Stack.StartOfMemoryRange, Address = (ULONG_PTR)Marker;

        if (Thread->ThreadId == State->Waiter)
        {
            Waiters++;
            ok(Thread->PriorityClass == GetPriorityClass(GetCurrentProcess()), "The waiting thread has priority class %#x\n",
               Thread->PriorityClass);
            ok(Thread->Priority == THREAD_PRIORITY_ABOVE_NORMAL, "The waiting thread has priority %d\n", Thread->Priority);
        }
        if (Thread->ThreadId != State->Caller) continue;

        Callers++;
        ok(Thread->Teb == (ULONG_PTR)NtCurrentTeb(), "The calling thread has TEB %I64x\n", Thread->Teb);
        ok(Thread->SuspendCount == 0, "The calling thread has suspend count %u\n", Thread->SuspendCount);
        ok(Thread->ThreadContext.DataSize >= sizeof(CONTEXT), "The calling thread has a context of %u bytes\n",
           Thread->ThreadContext.DataSize);
        ok(Start >= (ULONG_PTR)Tib->StackLimit && Start < (ULONG_PTR)Tib->StackBase,
           "The calling thread's stack starts at %I64x\n", Start);
        ok(Start + Thread->Stack.Memory.DataSize == (ULONG_PTR)Tib->StackBase,
           "The calling thread's stack ends at %I64x, expected %p\n", Start + Thread->Stack.Memory.DataSize, Tib->StackBase);
        ok(Start <= Address && Address + MarkerSize <= Start + Thread->Stack.Memory.DataSize,
           "The caller's frame %I64x is not in the stack from %I64x\n", Address, Start);
        Frame = FindMemory(Base, Address, (ULONG)MarkerSize);
        ok(Frame != NULL, "The caller's frame is not in the memory list\n");
        if (Frame) ok(!memcmp(Frame, Marker, MarkerSize), "The caller's frame was not written\n");
    }
    ok(Callers == 1, "The calling thread is listed %lu times\n", Callers);
    ok(Waiters == 1, "The waiting thread is listed %lu times\n", Waiters);

    Result = MiniDumpReadDumpStream((PVOID)Base, ThreadInfoListStream, &Directory, (PVOID *)&Infos, &Size);
    ok(Result == Info, "The thread information list is %s\n", Result ? "present" : "missing");
    if (!Result || !Infos) return;

    for (Index = 0; Index < Infos->NumberOfEntries; Index++)
    {
        const MINIDUMP_THREAD_INFO *Entry = (const MINIDUMP_THREAD_INFO *)
            ((const BYTE *)Infos + Infos->SizeOfHeader + Index * Infos->SizeOfEntry);

        if (Entry->ThreadId == State->Caller)
            ok(Entry->DumpFlags == MINIDUMP_THREAD_INFO_WRITING_THREAD, "The calling thread has flags %#x\n", Entry->DumpFlags);
        if (Entry->ThreadId == State->Waiter)
            ok(Entry->DumpFlags == 0, "The waiting thread has flags %#x\n", Entry->DumpFlags);
    }
}

static BOOL
WriteSelf(const char *Name, DWORD Waiter, HANDLE WaiterHandle, MINIDUMP_TYPE Type)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    SELF_STATE State = { GetCurrentThreadId(), Waiter };
    MINIDUMP_CALLBACK_INFORMATION Callback = { SelfCallback, &State };
    BYTE Marker[64];
    HANDLE File, Mapping;
    PVOID Base;
    BOOL Result;
    DWORD Count;

    winetest_push_context("%s", Name);
    memset(Marker, 0x5c, sizeof(Marker));
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetTempFileNameW(Directory, L"slf", 0, Path);
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        winetest_pop_context();
        return FALSE;
    }

    SetLastError(0xdeadbeef);
    Result = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), File, Type, NULL, NULL, &Callback);
    ok(Result, "The dump failed with %#lx\n", GetLastError());
    ok(State.Calls != 0, "The callback was not called\n");
    ok(State.ForeignCalls == 0, "%lu of %lu callbacks came from another thread\n", State.ForeignCalls, State.Calls);
    ok(State.CallerIncluded == 1, "The calling thread was offered %lu times\n", State.CallerIncluded);
    ok(State.WaiterIncluded == 1, "The waiting thread was offered %lu times\n", State.WaiterIncluded);
    ok(State.CallerWritten == 1, "The calling thread was written %lu times\n", State.CallerWritten);
    ok(State.WaiterWritten == 1, "The waiting thread was written %lu times\n", State.WaiterWritten);

    Count = SuspendThread(WaiterHandle);
    ok(Count == 0, "The waiting thread was left with suspend count %lu\n", Count);
    ResumeThread(WaiterHandle);

    if (Result)
    {
        Mapping = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        Base = Mapping ? MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0) : NULL;
        ok(Base != NULL, "The dump cannot be mapped, error %lu\n", GetLastError());
        if (Base)
        {
            CheckThreads(Base, &State, Marker, sizeof(Marker), (Type & MiniDumpWithThreadInfo) != 0);
            UnmapViewOfFile(Base);
        }
        if (Mapping) CloseHandle(Mapping);
    }
    CloseHandle(File);
    DeleteFileW(Path);
    winetest_pop_context();
    return Result && State.ForeignCalls == 0;
}

START_TEST(MiniDumpSelf)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    LOCK_LOADER LockLoader = (LOCK_LOADER)GetProcAddress(Ntdll, "LdrLockLoaderLock");
    UNLOCK_LOADER UnlockLoader = (UNLOCK_LOADER)GetProcAddress(Ntdll, "LdrUnlockLoaderLock");
    HANDLE Events[2], Thread;
    ULONG_PTR Cookie = 0;
    DWORD ThreadId;
    BOOL OwnThread;
    LONG Status;

    Events[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Events[1] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, WaiterThread, Events, 0, &ThreadId);
    ok(Events[0] && Events[1] && Thread, "The setup failed with %lu\n", GetLastError());
    if (!Events[0] || !Events[1] || !Thread) return;
    WaitForSingleObject(Events[0], INFINITE);
    SetThreadPriority(Thread, THREAD_PRIORITY_ABOVE_NORMAL);

    WriteSelf("normal", ThreadId, Thread, MiniDumpNormal);
    OwnThread = WriteSelf("report", ThreadId, Thread, REPORT_TYPE);

    /* A dump that needs another thread never ends while its caller keeps threads from starting. */
    if (!OwnThread)
    {
        skip("The dump is not written by its caller\n");
    }
    else
    {
        Status = LockLoader(0, NULL, &Cookie);
        ok(Status == STATUS_SUCCESS, "LdrLockLoaderLock returned %#lx\n", Status);
        WriteSelf("loader lock", ThreadId, Thread, REPORT_TYPE);
        Status = UnlockLoader(0, Cookie);
        ok(Status == STATUS_SUCCESS, "LdrUnlockLoaderLock returned %#lx\n", Status);
    }

    SetEvent(Events[1]);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Events[0]);
    CloseHandle(Events[1]);
}
