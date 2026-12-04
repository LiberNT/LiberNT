/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test which ends of a thread give its user stack back
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

static DWORD WINAPI ReturnFromThread(PVOID Context)
{
    *(PVOID *)Context = NtCurrentTeb()->DeallocationStack;
    return 0;
}

static DWORD WINAPI ExitFromThread(PVOID Context)
{
    *(PVOID *)Context = NtCurrentTeb()->DeallocationStack;
    ExitThread(0);
}

static DWORD WINAPI WaitInThread(PVOID Context)
{
    *(PVOID *)Context = NtCurrentTeb()->DeallocationStack;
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
    PVOID Stack = NULL;
    HANDLE Thread;
    ULONG Wait;

    Thread = CreateThread(NULL, 0, Routine, &Stack, 0, NULL);
    ok(Thread != NULL, "%s: CreateThread failed: %lu\n", Name, GetLastError());
    if (!Thread)
        return;
    for (Wait = 0; Wait < 100 && !*(volatile PVOID *)&Stack; Wait++)
        Sleep(10);
    ok(Stack != NULL, "%s: the thread did not report its stack\n", Name);
    if (Terminate)
        ok(TerminateThread(Thread, 1), "%s: TerminateThread failed: %lu\n", Name, GetLastError());
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "%s: the thread did not end\n", Name);
    CloseHandle(Thread);
    if (!Stack)
        return;
    for (Wait = 0; Wait < 100 && StackState(Stack) != Expected; Wait++)
        Sleep(10);
    ok(StackState(Stack) == Expected, "%s: the stack at %p is in state 0x%lx, expected 0x%lx\n", Name, Stack,
       StackState(Stack), Expected);
    if (StackState(Stack) != MEM_FREE)
    {
        SIZE_T Size = 0;
        NtFreeVirtualMemory(NtCurrentProcess(), &Stack, &Size, MEM_RELEASE);
    }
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
    TestCreateThreadEx(ReportAndReturn, FALSE, "NtCreateThreadEx return");
    TestCreateThreadEx(ReportAndWait, TRUE, "NtCreateThreadEx TerminateThread");
}
