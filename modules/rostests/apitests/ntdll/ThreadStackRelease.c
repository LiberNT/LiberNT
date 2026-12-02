/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test which ends of a thread give its user stack back
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

typedef struct _THREAD_STACKS
{
    PVOID Stack;
    ULONG64 NativeStack;
    HANDLE Started;
} THREAD_STACKS, *PTHREAD_STACKS;

static VOID ReportStacks(PTHREAD_STACKS Stacks)
{
    PTEB Teb = NtCurrentTeb();

    if (sizeof(PVOID) == sizeof(ULONG) && Teb->WowTebOffset != 0)
        Stacks->NativeStack = ((PNT_TIB64)((PUCHAR)Teb + Teb->WowTebOffset))->StackBase - sizeof(ULONG64);
    *(volatile PVOID *)&Stacks->Stack = Teb->DeallocationStack;
    if (Stacks->Started)
        SetEvent(Stacks->Started);
}

static DWORD WINAPI ReturnFromThread(PVOID Context)
{
    ReportStacks(Context);
    return 0;
}

static DWORD WINAPI ExitFromThread(PVOID Context)
{
    ReportStacks(Context);
    ExitThread(0);
}

static DWORD WINAPI WaitInThread(PVOID Context)
{
    ReportStacks(Context);
    Sleep(INFINITE);
    return 0;
}

static DWORD StackState(PVOID Stack)
{
    MEMORY_BASIC_INFORMATION Info;

    if (VirtualQuery(Stack, &Info, sizeof(Info)) != sizeof(Info))
        return 0;
    return Info.State;
}

static VOID TestEnd(LPTHREAD_START_ROUTINE Routine, BOOL Terminate, DWORD Expected, PCSTR Name)
{
    THREAD_STACKS Stacks = { NULL, 0, NULL };
    PVOID Stack;
    HANDLE Thread;
    ULONG Wait;

    Thread = CreateThread(NULL, 0, Routine, &Stacks, 0, NULL);
    ok(Thread != NULL, "%s: CreateThread failed: %lu\n", Name, GetLastError());
    if (!Thread)
        return;
    for (Wait = 0; Wait < 100 && !*(volatile PVOID *)&Stacks.Stack; Wait++)
        Sleep(10);
    Stack = Stacks.Stack;
    ok(Stack != NULL, "%s: the thread did not report its stack\n", Name);
    if (Terminate)
        ok(TerminateThread(Thread, 1), "%s: TerminateThread failed: %lu\n", Name, GetLastError());
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "%s: the thread did not end\n", Name);
    CloseHandle(Thread);
    if (Stacks.NativeStack != 0 && Stacks.NativeStack < MAXULONG)
    {
        PVOID NativeStack = (PVOID)(ULONG_PTR)Stacks.NativeStack;

        for (Wait = 0; Wait < 100 && StackState(NativeStack) != Expected; Wait++)
            Sleep(10);
        /* Windows on ARM64 keeps the native stack of a WoW64 thread that another thread terminated */
        ok(StackState(NativeStack) == Expected || (Terminate && !is_reactos()),
           "%s: the native stack at %p is in state 0x%lx, expected 0x%lx\n",
           Name, NativeStack, StackState(NativeStack), Expected);
    }
    else if (sizeof(PVOID) == sizeof(ULONG) && NtCurrentTeb()->WowTebOffset != 0)
    {
        skip("%s: the native stack at 0x%I64x is out of reach\n", Name, Stacks.NativeStack);
    }
    if (!Stack)
        return;
    for (Wait = 0; Wait < 100 && StackState(Stack) != Expected; Wait++)
        Sleep(10);
    /* Under WoW64 on ARM64 Windows the range of a released stack is reserved again at once */
    ok(StackState(Stack) == Expected || (NtCurrentTeb()->WowTebOffset != 0 && !is_reactos()),
       "%s: the stack at %p is in state 0x%lx, expected 0x%lx\n", Name, Stack,
       StackState(Stack), Expected);
    if (StackState(Stack) != MEM_FREE)
    {
        SIZE_T Size = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &Stack, &Size, MEM_RELEASE);
    }
}

static SIZE_T UsedAddressSpace(VOID)
{
    MEMORY_BASIC_INFORMATION Info;
    PUCHAR Address = NULL;
    SIZE_T Used = 0;

    while (VirtualQuery(Address, &Info, sizeof(Info)) == sizeof(Info))
    {
        if (Info.State != MEM_FREE)
            Used += Info.RegionSize;
        if ((PUCHAR)Info.BaseAddress + Info.RegionSize <= Address)
            break;
        Address = (PUCHAR)Info.BaseAddress + Info.RegionSize;
    }
    return Used;
}

static VOID EndThreads(LPTHREAD_START_ROUTINE Routine, BOOL Terminate, ULONG Count, PCSTR Name)
{
    THREAD_STACKS Stacks = { NULL, 0, NULL };
    HANDLE Thread;
    ULONG i;

    Stacks.Started = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Stacks.Started != NULL, "%s: CreateEventW failed: %lu\n", Name, GetLastError());
    for (i = 0; i < Count; i++)
    {
        Thread = CreateThread(NULL, 0, Routine, &Stacks, 0, NULL);
        ok(Thread != NULL, "%s: CreateThread failed: %lu\n", Name, GetLastError());
        if (!Thread)
            break;
        if (Terminate)
        {
            ok(WaitForSingleObject(Stacks.Started, 5000) == WAIT_OBJECT_0, "%s: the thread did not start\n", Name);
            ok(TerminateThread(Thread, 1), "%s: TerminateThread failed: %lu\n", Name, GetLastError());
        }
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "%s: the thread did not end\n", Name);
        CloseHandle(Thread);
    }
    CloseHandle(Stacks.Started);
}

static VOID TestAddressSpace(LPTHREAD_START_ROUTINE Routine, BOOL Terminate, PCSTR Name)
{
    const ULONG Count = 50;
    SYSTEM_INFO SystemInfo;
    SIZE_T Before, After = 0, Limit;
    ULONG Wait;

    GetSystemInfo(&SystemInfo);
    Limit = (SIZE_T)Count * SystemInfo.dwAllocationGranularity;

    EndThreads(Routine, Terminate, 8, Name);
    Before = UsedAddressSpace();
    EndThreads(Routine, Terminate, Count, Name);
    for (Wait = 0; Wait < 10; Wait++)
    {
        After = UsedAddressSpace();
        if (After < Before + Limit)
            break;
        Sleep(10);
    }
    /* Windows on ARM64 leaves memory behind for each WoW64 thread that another thread terminated */
    ok(After < Before + Limit || (Terminate && NtCurrentTeb()->WowTebOffset != 0 && !is_reactos()),
       "%s: %lu ended threads left %lu KB of address space in use\n",
       Name, Count, After > Before ? (ULONG)((After - Before) / 1024) : 0);
}

typedef struct _STACK_REPORT
{
    PVOID DeallocationStack;
    PVOID StackBase;
} STACK_REPORT;

static DWORD WINAPI ReportAndReturn(PVOID Context)
{
    STACK_REPORT *Report = (STACK_REPORT *)Context;

    Report->StackBase = NtCurrentTeb()->NtTib.StackBase;
    InterlockedExchangePointer(&Report->DeallocationStack, NtCurrentTeb()->DeallocationStack);
    return 0;
}

static DWORD WINAPI ReportAndWait(PVOID Context)
{
    STACK_REPORT *Report = (STACK_REPORT *)Context;

    Report->StackBase = NtCurrentTeb()->NtTib.StackBase;
    InterlockedExchangePointer(&Report->DeallocationStack, NtCurrentTeb()->DeallocationStack);
    Sleep(INFINITE);
    return 0;
}

static SIZE_T CurrentImageStackReserve(VOID)
{
    PUCHAR Base = (PUCHAR)GetModuleHandleW(NULL);
    PIMAGE_DOS_HEADER Dos = (PIMAGE_DOS_HEADER)Base;
    PIMAGE_NT_HEADERS Nt = (PIMAGE_NT_HEADERS)(Base + Dos->e_lfanew);

    return Nt->OptionalHeader.SizeOfStackReserve;
}

static VOID TestCreateThreadEx(PVOID Routine, BOOL Terminate, PCSTR Name)
{
    STACK_REPORT Report = { NULL, NULL };
    HANDLE Thread = NULL;
    NTSTATUS Status;
    SIZE_T ExpectedReserve;
    SIZE_T ActualReserve;
    ULONG Wait;

    Status = NtCreateThreadEx(&Thread,
                              THREAD_ALL_ACCESS,
                              NULL,
                              NtCurrentProcess(),
                              Routine,
                              &Report,
                              0,
                              0,
                              0,
                              0,
                              NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Thread == NULL)
        return;

    for (Wait = 0; Wait < 100 && !*(volatile PVOID *)&Report.DeallocationStack; Wait++)
        Sleep(10);
    ok(Report.DeallocationStack != NULL, "%s: thread did not report stack\n", Name);

    if (Report.DeallocationStack != NULL && Report.StackBase != NULL)
    {
        ExpectedReserve = CurrentImageStackReserve();
        ActualReserve = (ULONG_PTR)Report.StackBase - (ULONG_PTR)Report.DeallocationStack;
        ok(ActualReserve >= ExpectedReserve,
           "%s: stack reserve 0x%Ix smaller than image SizeOfStackReserve 0x%Ix\n",
           Name, ActualReserve, ExpectedReserve);
    }

    if (Terminate)
        ok(TerminateThread(Thread, 1), "%s: TerminateThread failed: %lu\n", Name, GetLastError());
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "%s: thread did not end\n", Name);
    CloseHandle(Thread);

    if (Report.DeallocationStack == NULL)
        return;

    for (Wait = 0; Wait < 100 && StackState(Report.DeallocationStack) != MEM_FREE; Wait++)
        Sleep(10);
    ok(StackState(Report.DeallocationStack) == MEM_FREE,
       "%s: stack at %p is in state 0x%lx, expected MEM_FREE\n",
       Name, Report.DeallocationStack, StackState(Report.DeallocationStack));
    if (StackState(Report.DeallocationStack) != MEM_FREE)
    {
        SIZE_T Size = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &Report.DeallocationStack, &Size, MEM_RELEASE);
    }
}

START_TEST(ThreadStackRelease)
{
    TestEnd(ReturnFromThread, FALSE, MEM_FREE, "return");
    TestEnd(ExitFromThread, FALSE, MEM_FREE, "ExitThread");
    TestEnd(WaitInThread, TRUE, MEM_FREE, "TerminateThread");
    TestAddressSpace(ReturnFromThread, FALSE, "return");
    TestAddressSpace(ExitFromThread, FALSE, "ExitThread");
    TestAddressSpace(WaitInThread, TRUE, "TerminateThread");
    TestCreateThreadEx(ReportAndReturn, FALSE, "NtCreateThreadEx return");
    TestCreateThreadEx(ReportAndWait, TRUE, "NtCreateThreadEx TerminateThread");
}
