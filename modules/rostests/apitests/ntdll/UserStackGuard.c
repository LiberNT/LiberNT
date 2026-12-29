/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test the size of the guard region below a thread stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

NTSTATUS NTAPI RtlCreateUserStack(SIZE_T Commit, SIZE_T Reserve, ULONG ZeroBits, SIZE_T CommitAlignment, SIZE_T ReserveAlignment, PINITIAL_TEB InitialTeb);
VOID NTAPI RtlFreeUserStack(PVOID AllocationBase);

#define TEST_PAGE 0x1000
#define TEST_RESERVE 0x100000

static ULONG GuardPages;

static ULONG QueryGuardSize(HANDLE Process, PVOID StackLimit)
{
    MEMORY_BASIC_INFORMATION Info;
    ULONG_PTR Address = (ULONG_PTR)StackLimit;
    ULONG Size = 0;

    while (VirtualQueryEx(Process, (PVOID)(Address - TEST_PAGE), &Info, sizeof(Info)) == sizeof(Info) &&
           Info.State == MEM_COMMIT && Info.Protect == (PAGE_READWRITE | PAGE_GUARD))
    {
        Address -= TEST_PAGE;
        Size += TEST_PAGE;
    }
    return Size;
}

static void TestFreshStack(HANDLE Process, HANDLE Thread, const char *Creator)
{
    NT_TIB Tib;
    THREAD_BASIC_INFORMATION Basic;
    NTSTATUS Status;
    ULONG Size;

    Status = NtQueryInformationThread(Thread, ThreadBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(ReadProcessMemory(Process, Basic.TebBaseAddress, &Tib, sizeof(Tib), NULL), "%s: TEB not readable, error %lu\n", Creator, GetLastError());
        Size = QueryGuardSize(Process, Tib.StackLimit);
        ok(Size == GuardPages * TEST_PAGE, "%s: guard is 0x%lx bytes, expected 0x%lx\n", Creator, Size, GuardPages * TEST_PAGE);
    }
}

static void TestFreshThread(HANDLE Thread, const char *Creator)
{
    TestFreshStack(GetCurrentProcess(), Thread, Creator);
    ok(ResumeThread(Thread) == 1, "%s: ResumeThread failed, error %lu\n", Creator, GetLastError());
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
}

static void TestFreshProcess(HANDLE Process, HANDLE Thread, const char *Creator)
{
    TestFreshStack(Process, Thread, Creator);
    TerminateProcess(Process, 0);
    WaitForSingleObject(Process, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Process);
}

static void TestProcesses(void)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    RTL_USER_PROCESS_INFORMATION Information = { sizeof(Information) };
    UNICODE_STRING NtPath;
    WCHAR Path[MAX_PATH];
    NTSTATUS Status;

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    if (CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process))
        TestFreshProcess(Process.hProcess, Process.hThread, "CreateProcess");
    else
        ok(0, "CreateProcess failed, error %lu\n", GetLastError());

    ok(RtlDosPathNameToNtPathName_U(Path, &NtPath, NULL, NULL), "No NT path\n");
    Status = RtlCreateProcessParameters(&Parameters, &NtPath, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = RtlCreateUserProcess(&NtPath, OBJ_CASE_INSENSITIVE, Parameters, NULL, NULL, NULL, FALSE, NULL, NULL, &Information);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status)) TestFreshProcess(Information.ProcessHandle, Information.ThreadHandle, "RtlCreateUserProcess");
        RtlDestroyProcessParameters(Parameters);
    }
    RtlFreeUnicodeString(&NtPath);
}

static void TestRtlStack(void)
{
    INITIAL_TEB Stack;
    NTSTATUS Status;
    ULONG Size;

    Status = RtlCreateUserStack(TEST_PAGE, TEST_RESERVE, 0, TEST_PAGE, 0x10000, &Stack);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Size = QueryGuardSize(GetCurrentProcess(), Stack.StackLimit);
    ok(Size == GuardPages * TEST_PAGE, "RtlCreateUserStack: guard is 0x%lx bytes, expected 0x%lx\n", Size, GuardPages * TEST_PAGE);
    RtlFreeUserStack(Stack.AllocatedStackBase);
}

static DWORD WINAPI EmptyThread(PVOID Parameter)
{
    return 0;
}

static DWORD WINAPI GrowThread(PVOID Parameter)
{
    PNT_TIB Tib = (PNT_TIB)NtCurrentTeb();
    ULONG_PTR Limit;
    ULONG Skipped, Size;

    /* Room for the reports, so that only the writes below move the limit */
    for (Size = 0; Size < 16; Size++) *(volatile UCHAR *)((ULONG_PTR)Tib->StackLimit - 1) = 1;

    for (Skipped = 0; Skipped < GuardPages; Skipped++)
    {
        Limit = (ULONG_PTR)Tib->StackLimit;
        Size = QueryGuardSize(GetCurrentProcess(), (PVOID)Limit);
        ok(Size == GuardPages * TEST_PAGE, "Guard is 0x%lx bytes, expected 0x%lx\n", Size, GuardPages * TEST_PAGE);
        if (Size <= Skipped * TEST_PAGE) break;
        *(volatile UCHAR *)(Limit - Skipped * TEST_PAGE - 1) = 1;
        ok(Limit - (ULONG_PTR)Tib->StackLimit == (Skipped + 1) * TEST_PAGE, "Skipping %lu pages moved the limit by 0x%lx\n",
           Skipped, (ULONG)(Limit - (ULONG_PTR)Tib->StackLimit));
    }
    return 0;
}

#ifdef _M_IX86
static ULONG_PTR ResumeAddress, ResumeStack;
static ULONG ExceptionCode;

static LONG CALLBACK StackHandler(PEXCEPTION_POINTERS Info)
{
    if (!ResumeAddress) return EXCEPTION_CONTINUE_SEARCH;
    ExceptionCode = Info->ExceptionRecord->ExceptionCode;
    Info->ContextRecord->Eip = ResumeAddress;
    Info->ContextRecord->Esp = ResumeStack;
    ResumeAddress = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static DWORD WINAPI RaiseThread(PVOID Parameter)
{
    ULONG_PTR Stack = (ULONG_PTR)((PNT_TIB)NtCurrentTeb())->StackLimit - (ULONG_PTR)Parameter;

    __asm__ __volatile__(
        "pushal\n\t"
        "movl %%esp, %0\n\t"
        "movl $1f, %1\n\t"
        "movl %2, %%esp\n\t"
        "ud2\n"
        "1:\tpopal\n\t"
        : "=m"(ResumeStack), "=m"(ResumeAddress)
        : "r"(Stack)
        : "memory", "cc");
    return 0;
}

static void TestExceptions(void)
{
    static const ULONG Offsets[] = { 0x10, 0x800, 0xF00, 0x1000, 0x1800 };
    WCHAR Command[MAX_PATH + 40];
    ULONG i, ExitCode;

    for (i = 0; i < RTL_NUMBER_OF(Offsets); i++)
    {
        STARTUPINFOW Startup = { sizeof(Startup) };
        PROCESS_INFORMATION Process;
        WCHAR Path[MAX_PATH];

        GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
        _snwprintf(Command, RTL_NUMBER_OF(Command), L"\"%ls\" UserStackGuard %lx", Path, Offsets[i]);
        if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        {
            ok(0, "CreateProcess failed, error %lu\n", GetLastError());
            continue;
        }
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        ok(ExitCode == STATUS_ILLEGAL_INSTRUCTION, "ESP 0x%lx below the limit: exit code 0x%lx\n", Offsets[i], ExitCode);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
}
#endif

START_TEST(UserStackGuard)
{
    HANDLE Thread;
    NTSTATUS Status;
#ifdef _M_IX86
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) > 2)
    {
        AddVectoredExceptionHandler(1, StackHandler);
        Thread = CreateThread(NULL, TEST_RESERVE, RaiseThread, (PVOID)(ULONG_PTR)strtoul(Arguments[2], NULL, 16),
                              STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        WaitForSingleObject(Thread, INFINITE);
        ExitProcess(ExceptionCode);
    }
#endif

    if (sizeof(PVOID) == sizeof(ULONG) && !NtCurrentTeb()->WowTebOffset)
    {
        skip("The guard size of a native 32-bit system is not known\n");
        return;
    }
    GuardPages = sizeof(PVOID) == sizeof(ULONG) ? 2 : 3;

    Thread = CreateThread(NULL, TEST_RESERVE, EmptyThread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION | CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (Thread) TestFreshThread(Thread, "CreateThread");

    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS, NULL, NtCurrentProcess(), EmptyThread, NULL,
                              THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0, 0, TEST_RESERVE, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) TestFreshThread(Thread, "NtCreateThreadEx");

    Thread = CreateThread(NULL, TEST_RESERVE, GrowThread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }

    TestRtlStack();
    TestProcesses();

#ifdef _M_IX86
    TestExceptions();
#endif
}
