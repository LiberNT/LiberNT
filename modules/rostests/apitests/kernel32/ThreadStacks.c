/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Size, guard and release of the stacks threads are given
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>

#define STACK_UNIT 0x10000
#define STACK_STEP 0x100000

static DWORD WINAPI
NothingThread(PVOID Parameter)
{
    return 42;
}

static HANDLE InFiber;
static PVOID FiberStack;

static VOID WINAPI
WaitingFiber(PVOID Parameter)
{
    FiberStack = NtCurrentTeb()->DeallocationStack;
    SetEvent(InFiber);
    WaitForSingleObject(GetCurrentProcess(), INFINITE);
}

static DWORD WINAPI
FiberThread(PVOID Parameter)
{
    ConvertThreadToFiber(NULL);
    SwitchToFiber(CreateFiber(0, WaitingFiber, Parameter));
    return 0;
}

static SIZE_T
Up(SIZE_T Value, SIZE_T Unit)
{
    return (Value + Unit - 1) / Unit * Unit;
}

static PVOID
CheckStack(HANDLE Thread, SIZE_T Reserve, SIZE_T Commit, const char *What, SIZE_T First, SIZE_T Second)
{
    THREAD_BASIC_INFORMATION Basic;
    MEMORY_BASIC_INFORMATION Memory;
    PVOID Allocation;
    PUCHAR Address, Base, Guard = NULL;
    SIZE_T Committed = 0, Guarded = 0, GuardSize, PageSize;
    SYSTEM_INFO Info;
    BOOL Wow64;
    PTEB Teb;
    NTSTATUS Status;

    GetSystemInfo(&Info);
    PageSize = Info.dwPageSize;
    Status = NtQueryInformationThread(Thread, ThreadBasicInformation, &Basic, sizeof(Basic), NULL);
    ok(NT_SUCCESS(Status), "%s %Ix/%Ix: status %lx\n", What, (size_t)First, (size_t)Second, Status);
    if (!NT_SUCCESS(Status))
        return NULL;
    Teb = Basic.TebBaseAddress;
    Allocation = Teb->DeallocationStack;
    Base = Teb->NtTib.StackBase;

    ok((SIZE_T)(Base - (PUCHAR)Allocation) == Reserve, "%s %Ix/%Ix: reserve %Ix, expected %Ix\n",
       What, (size_t)First, (size_t)Second, (size_t)(SIZE_T)(Base - (PUCHAR)Allocation), (size_t)Reserve);
    ok((SIZE_T)(Base - (PUCHAR)Teb->NtTib.StackLimit) == Commit, "%s %Ix/%Ix: commit %Ix, expected %Ix\n",
       What, (size_t)First, (size_t)Second, (size_t)(SIZE_T)(Base - (PUCHAR)Teb->NtTib.StackLimit), (size_t)Commit);

    for (Address = Allocation; Address < Base; Address = (PUCHAR)Memory.BaseAddress + Memory.RegionSize)
    {
        if (!VirtualQuery(Address, &Memory, sizeof(Memory)))
            break;
        if (Memory.State != MEM_COMMIT)
            continue;
        if (Memory.Protect & PAGE_GUARD)
        {
            Guard = Memory.BaseAddress;
            Guarded += Memory.RegionSize;
        }
        else
        {
            Committed += Memory.RegionSize;
        }
    }
    ok(Committed == Commit, "%s %Ix/%Ix: %Ix committed, expected %Ix\n", What, (size_t)First, (size_t)Second, (size_t)Committed, (size_t)Commit);

    /* The guard is there only where the whole of it fits below the committed part */
    if (sizeof(PVOID) == sizeof(ULONG64))
        GuardSize = 3 * PageSize;
    else if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
        GuardSize = 2 * PageSize;
    else
        GuardSize = PageSize;
    if (Reserve - Commit < GuardSize)
        GuardSize = 0;
    ok(Guarded == GuardSize, "%s %Ix/%Ix: guard %Ix, expected %Ix\n", What, (size_t)First, (size_t)Second, (size_t)Guarded, (size_t)GuardSize);
    ok(!GuardSize || Guard + GuardSize == (PUCHAR)Teb->NtTib.StackLimit, "%s %Ix/%Ix: guard at %p\n",
       What, (size_t)First, (size_t)Second, Guard);
    return Allocation;
}

static void
EndThread(HANDLE Thread)
{
    ok(TerminateThread(Thread, 0), "error %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

START_TEST(ThreadStacks)
{
    static const struct
    {
        SIZE_T Commit, Reserve;
    } Sizes[] =
    {
        { 0, 0 }, { 0x1000, 0 }, { 0x8000, 0 }, { 0x100000, 0 }, { 0x100001, 0 }, { 0x1ff000, 0 }, { 0x200000, 0 },
        { 0, 0x1000 }, { 0, 0x10000 }, { 0, 0x12345 }, { 0, 0x20000 }, { 0, 0x200000 }, { 0x20000, 0x10000 },
        { 0xc000, 0x10000 }, { 0xd000, 0x10000 }, { 0xe000, 0x10000 }, { 0xf000, 0x10000 }, { 0x100000, 0x100000 },
    };
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(GetModuleHandleW(NULL));
    MEMORY_BASIC_INFORMATION Memory;
    SIZE_T Commit, Reserve;
    HANDLE Thread;
    NTSTATUS Status;
    PVOID Stack;
    BOOL Wow64;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        Commit = Sizes[i].Commit ? Sizes[i].Commit : Headers->OptionalHeader.SizeOfStackCommit;
        Reserve = Sizes[i].Reserve ? Sizes[i].Reserve : Headers->OptionalHeader.SizeOfStackReserve;
        Reserve = Commit >= Reserve ? Up(Commit, STACK_STEP) : Up(Reserve, STACK_UNIT);

        Thread = NULL;
        Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), NothingThread, NULL,
                                  THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0, Sizes[i].Commit, Sizes[i].Reserve, NULL);
        ok(NT_SUCCESS(Status), "%Ix/%Ix: status %lx\n", (size_t)Sizes[i].Commit, (size_t)Sizes[i].Reserve, Status);
        if (!NT_SUCCESS(Status))
            continue;
        CheckStack(Thread, Reserve, Up(Commit, 0x1000), "NtCreateThreadEx", Sizes[i].Commit, Sizes[i].Reserve);
        EndThread(Thread);

        if (Sizes[i].Commit && Sizes[i].Reserve)
            continue;
        Thread = CreateThread(NULL, Sizes[i].Commit ? Sizes[i].Commit : Sizes[i].Reserve, NothingThread, NULL,
                              CREATE_SUSPENDED | (Sizes[i].Reserve ? STACK_SIZE_PARAM_IS_A_RESERVATION : 0), NULL);
        ok(Thread != NULL, "error %lu\n", GetLastError());
        CheckStack(Thread, Reserve, Up(Commit, 0x1000), "CreateThread", Sizes[i].Commit, Sizes[i].Reserve);
        EndThread(Thread);
    }

    /* The stack goes with a thread another thread ended */
    Thread = NULL;
    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), NothingThread, NULL,
                              THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0, 0, 0x70000, NULL);
    ok(NT_SUCCESS(Status), "status %lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Commit = Headers->OptionalHeader.SizeOfStackCommit;
        Stack = CheckStack(Thread, 0x70000, Up(Commit, 0x1000), "NtCreateThreadEx", 0, 0x70000);
        EndThread(Thread);
        ok(VirtualQuery(Stack, &Memory, sizeof(Memory)) && Memory.State == MEM_FREE, "state %lx\n", Memory.State);
    }

    /* A thread ended on a fiber takes the stack of that fiber with it. Windows 11 often keeps the stack in a
     * 32-bit process on a 64-bit system. */
    if (!IsWow64Process(GetCurrentProcess(), &Wow64) || !Wow64)
    {
        InFiber = CreateEventW(NULL, FALSE, FALSE, NULL);
        Thread = CreateThread(NULL, 0, FiberThread, InFiber, 0, NULL);
        ok(Thread != NULL, "error %lu\n", GetLastError());
        WaitForSingleObject(InFiber, INFINITE);
        EndThread(Thread);
        ok(FiberStack && VirtualQuery(FiberStack, &Memory, sizeof(Memory)) && Memory.State == MEM_FREE,
           "state %lx\n", Memory.State);
        CloseHandle(InFiber);
    }

    /* Ending a thread that already ended succeeds and keeps the exit code */
    Thread = CreateThread(NULL, 0, NothingThread, NULL, 0, NULL);
    ok(Thread != NULL, "error %lu\n", GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    Status = NtTerminateThread(Thread, 77);
    ok(Status == STATUS_SUCCESS, "status %lx\n", Status);
    ok(GetExitCodeThread(Thread, &i) && i == 42, "exit code %lu\n", i);
    CloseHandle(Thread);
}
