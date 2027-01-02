/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test reading and writing the registers of a thread interrupted in user mode
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define READ_ROUNDS 10
#define THREAD_EXIT_CODE 0x5150

#ifdef _M_AMD64
#define INTEGER_COUNT 8
#define VECTOR_COUNT 10
#define CONTEXT_PC(Context) ((Context)->Rip)
#else
#define INTEGER_COUNT 4
#define CONTEXT_PC(Context) ((Context)->Eip)
#endif

typedef struct _RUN_REGISTERS
{
    ULONG_PTR Integers[INTEGER_COUNT];
#ifdef _M_AMD64
    M128A Vectors[VECTOR_COUNT];
#endif
} RUN_REGISTERS, *PRUN_REGISTERS;

typedef struct _RUN_STATE
{
    RUN_REGISTERS Loaded;
    RUN_REGISTERS Stored;
    volatile LONG Turns;
    volatile LONG Stop;
    PVOID Service;
    HANDLE EnteredEvent;
    HANDLE LeaveEvent;
} RUN_STATE, *PRUN_STATE;

#ifdef _M_AMD64
C_ASSERT(FIELD_OFFSET(RUN_STATE, Loaded.Vectors) == 0x40);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Stored) == 0xE0);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Turns) == 0x1C0);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Stop) == 0x1C4);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Service) == 0x1C8);
C_ASSERT(FIELD_OFFSET(RUN_STATE, EnteredEvent) == 0x1D0);
C_ASSERT(FIELD_OFFSET(RUN_STATE, LeaveEvent) == 0x1D8);
#else
C_ASSERT(FIELD_OFFSET(RUN_STATE, Stored) == 0x10);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Turns) == 0x20);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Stop) == 0x24);
C_ASSERT(FIELD_OFFSET(RUN_STATE, Service) == 0x28);
C_ASSERT(FIELD_OFFSET(RUN_STATE, EnteredEvent) == 0x2C);
C_ASSERT(FIELD_OFFSET(RUN_STATE, LeaveEvent) == 0x30);
#endif

static const struct
{
    PCSTR Name;
    ULONG Offset;
} IntegerFields[INTEGER_COUNT] =
{
#ifdef _M_AMD64
    { "rbx", FIELD_OFFSET(CONTEXT, Rbx) },
    { "rbp", FIELD_OFFSET(CONTEXT, Rbp) },
    { "rsi", FIELD_OFFSET(CONTEXT, Rsi) },
    { "rdi", FIELD_OFFSET(CONTEXT, Rdi) },
    { "r12", FIELD_OFFSET(CONTEXT, R12) },
    { "r13", FIELD_OFFSET(CONTEXT, R13) },
    { "r14", FIELD_OFFSET(CONTEXT, R14) },
    { "r15", FIELD_OFFSET(CONTEXT, R15) },
#else
    { "ebx", FIELD_OFFSET(CONTEXT, Ebx) },
    { "ebp", FIELD_OFFSET(CONTEXT, Ebp) },
    { "esi", FIELD_OFFSET(CONTEXT, Esi) },
    { "edi", FIELD_OFFSET(CONTEXT, Edi) },
#endif
};

VOID __cdecl RunWithRegisters(PRUN_STATE State);
extern const UCHAR LoopStart[], LoopEnd[];

static RUN_STATE RunState;

static VOID FillRegisters(PRUN_REGISTERS Registers, ULONG Seed)
{
    ULONG Index;

    for (Index = 0; Index < INTEGER_COUNT; Index++)
        Registers->Integers[Index] = (ULONG_PTR)(0x0123456700000000ULL + Seed * 0x01010000 + Index);
#ifdef _M_AMD64
    for (Index = 0; Index < VECTOR_COUNT; Index++)
    {
        Registers->Vectors[Index].Low = 0x1122334400000000ULL + Seed * 0x01010000 + Index;
        Registers->Vectors[Index].High = 0x5566778800000000LL + Seed * 0x01010000 + Index;
    }
#endif
}

static VOID ContextToRegisters(const CONTEXT *Context, PRUN_REGISTERS Registers)
{
    ULONG Index;

    for (Index = 0; Index < INTEGER_COUNT; Index++)
        Registers->Integers[Index] = *(const ULONG_PTR *)((const UCHAR *)Context + IntegerFields[Index].Offset);
#ifdef _M_AMD64
    for (Index = 0; Index < VECTOR_COUNT; Index++)
        Registers->Vectors[Index] = (&Context->Xmm6)[Index];
#endif
}

static VOID RegistersToContext(const RUN_REGISTERS *Registers, PCONTEXT Context)
{
    ULONG Index;

    for (Index = 0; Index < INTEGER_COUNT; Index++)
        *(PULONG_PTR)((PUCHAR)Context + IntegerFields[Index].Offset) = Registers->Integers[Index];
#ifdef _M_AMD64
    for (Index = 0; Index < VECTOR_COUNT; Index++)
        (&Context->Xmm6)[Index] = Registers->Vectors[Index];
#endif
}

static VOID CheckRegisters(PCSTR What, const RUN_REGISTERS *Actual, const RUN_REGISTERS *Expected)
{
    ULONG Index;

    for (Index = 0; Index < INTEGER_COUNT; Index++)
    {
        ok(Actual->Integers[Index] == Expected->Integers[Index],
           "%s: %s is %p, expected %p\n",
           What,
           IntegerFields[Index].Name,
           (PVOID)Actual->Integers[Index],
           (PVOID)Expected->Integers[Index]);
    }
#ifdef _M_AMD64
    for (Index = 0; Index < VECTOR_COUNT; Index++)
    {
        ok(Actual->Vectors[Index].Low == Expected->Vectors[Index].Low &&
           Actual->Vectors[Index].High == Expected->Vectors[Index].High,
           "%s: xmm%lu is %016I64x%016I64x, expected %016I64x%016I64x\n",
           What,
           Index + 6,
           Actual->Vectors[Index].High,
           Actual->Vectors[Index].Low,
           Expected->Vectors[Index].High,
           Expected->Vectors[Index].Low);
    }
#endif
}

static DWORD WINAPI RunThread(PVOID Parameter)
{
    RunWithRegisters(Parameter);
    return THREAD_EXIT_CODE;
}

static BOOL WaitForNextTurn(HANDLE Thread)
{
    LONG Turns = RunState.Turns;

    while (RunState.Turns == Turns)
    {
        if (WaitForSingleObject(Thread, 0) != WAIT_TIMEOUT)
            return FALSE;
        SwitchToThread();
    }
    return TRUE;
}

static BOOL EndThread(HANDLE Thread)
{
    DWORD Result, ExitCode = 0;

    RunState.Stop = TRUE;
    if (RunState.LeaveEvent)
        ok(SetEvent(RunState.LeaveEvent), "SetEvent failed: %lu\n", GetLastError());
    Result = WaitForSingleObject(Thread, INFINITE);
    ok(Result == WAIT_OBJECT_0, "waiting for the thread returned %lu\n", Result);
    if (Result == WAIT_OBJECT_0)
    {
        ok(GetExitCodeThread(Thread, &ExitCode), "GetExitCodeThread failed: %lu\n", GetLastError());
        ok(ExitCode == THREAD_EXIT_CODE, "the thread ended with 0x%lx\n", ExitCode);
    }
    CloseHandle(Thread);
    return Result == WAIT_OBJECT_0 && ExitCode == THREAD_EXIT_CODE;
}

static HANDLE StartLoop(VOID)
{
    HANDLE Thread;
    BOOL Running;

    ZeroMemory(&RunState, sizeof(RunState));
    FillRegisters(&RunState.Loaded, 1);
    Thread = CreateThread(NULL, 0, RunThread, &RunState, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        return NULL;

    Running = WaitForNextTurn(Thread);
    ok(Running, "the thread does not run its loop\n");
    if (!Running)
    {
        EndThread(Thread);
        return NULL;
    }
    return Thread;
}

static BOOL ReadContext(HANDLE Thread, PCONTEXT Context)
{
    NTSTATUS Status;

    ZeroMemory(Context, sizeof(*Context));
    Context->ContextFlags = CONTEXT_FULL;
    Status = NtGetContextThread(Thread, Context);
    ok(Status == STATUS_SUCCESS, "NtGetContextThread returned 0x%lx\n", Status);
    return NT_SUCCESS(Status);
}

static BOOL ReadInLoop(HANDLE Thread, PCONTEXT Context)
{
    BOOL InLoop;

    if (!ReadContext(Thread, Context))
        return FALSE;

    InLoop = CONTEXT_PC(Context) >= (ULONG_PTR)LoopStart && CONTEXT_PC(Context) < (ULONG_PTR)LoopEnd;
    ok(InLoop,
       "the thread stopped at %p, outside its loop %p to %p\n",
       (PVOID)CONTEXT_PC(Context),
       LoopStart,
       LoopEnd);
    return InLoop;
}

static BOOL SuspendInLoop(HANDLE Thread, PCONTEXT Context)
{
    DWORD Count;
    LONG Turns;
    BOOL Stopped;

    Count = SuspendThread(Thread);
    ok(Count == 0, "SuspendThread returned %lu, error %lu\n", Count, GetLastError());
    if (Count == (DWORD)-1)
        return FALSE;

    if (ReadInLoop(Thread, Context))
    {
        Turns = RunState.Turns;
        SwitchToThread();
        Stopped = RunState.Turns == Turns;
        ok(Stopped, "the suspended thread still runs\n");
        if (Stopped)
            return TRUE;
    }
    ResumeThread(Thread);
    return FALSE;
}

static BOOL ResumeInLoop(HANDLE Thread)
{
    DWORD Count;
    BOOL Running;

    Count = ResumeThread(Thread);
    ok(Count == 1, "ResumeThread returned %lu, error %lu\n", Count, GetLastError());
    if (Count != 1)
        return FALSE;

    Running = WaitForNextTurn(Thread);
    ok(Running, "the resumed thread does not run its loop\n");
    return Running;
}

static VOID Test_ReadInLoop(VOID)
{
    RUN_REGISTERS Registers;
    CONTEXT Context;
    HANDLE Thread;
    ULONG Round;

    Thread = StartLoop();
    if (!Thread)
        return;

    for (Round = 0; Round < READ_ROUNDS; Round++)
    {
        if (!SuspendInLoop(Thread, &Context))
            break;
        ContextToRegisters(&Context, &Registers);
        CheckRegisters("read in the loop", &Registers, &RunState.Loaded);
        if (!ResumeInLoop(Thread))
            break;
    }

    if (EndThread(Thread))
        CheckRegisters("after the reads in the loop", &RunState.Stored, &RunState.Loaded);
}

static VOID Test_ReadInService(VOID)
{
    PVOID Ntdll = GetModuleHandleW(L"ntdll.dll");
    MEMORY_BASIC_INFORMATION Information;
    RUN_REGISTERS Registers;
    HANDLE Objects[2], Thread = NULL;
    CONTEXT Context;
    DWORD Result, Count;
    BOOL Found;

    ZeroMemory(&RunState, sizeof(RunState));
    FillRegisters(&RunState.Loaded, 3);
    RunState.Service = GetProcAddress(Ntdll, "NtSignalAndWaitForSingleObject");
    ok(RunState.Service != NULL, "NtSignalAndWaitForSingleObject was not found\n");
    RunState.EnteredEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(RunState.EnteredEvent != NULL, "CreateEventW failed: %lu\n", GetLastError());
    RunState.LeaveEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(RunState.LeaveEvent != NULL, "CreateEventW failed: %lu\n", GetLastError());

    if (RunState.Service && RunState.EnteredEvent && RunState.LeaveEvent)
    {
        Thread = CreateThread(NULL, 0, RunThread, &RunState, 0, NULL);
        ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    }
    if (!Thread)
        goto Cleanup;

    Objects[0] = RunState.EnteredEvent;
    Objects[1] = Thread;
    Result = WaitForMultipleObjects(ARRAYSIZE(Objects), Objects, FALSE, INFINITE);
    ok(Result == WAIT_OBJECT_0, "the thread did not enter the service: %lu\n", Result);
    if (Result == WAIT_OBJECT_0)
    {
        Count = SuspendThread(Thread);
        ok(Count == 0, "SuspendThread returned %lu, error %lu\n", Count, GetLastError());
        if (Count != (DWORD)-1)
        {
            if (ReadContext(Thread, &Context))
            {
                ZeroMemory(&Information, sizeof(Information));
                Found = VirtualQuery((PVOID)CONTEXT_PC(&Context), &Information, sizeof(Information)) != 0;
                ok(Found && Information.AllocationBase == Ntdll,
                   "the thread stopped at %p, outside ntdll\n",
                   (PVOID)CONTEXT_PC(&Context));
                ContextToRegisters(&Context, &Registers);
                CheckRegisters("read in a service", &Registers, &RunState.Loaded);
            }
            Count = ResumeThread(Thread);
            ok(Count == 1, "ResumeThread returned %lu, error %lu\n", Count, GetLastError());
        }
    }

    if (EndThread(Thread))
        CheckRegisters("after the read in a service", &RunState.Stored, &RunState.Loaded);

Cleanup:
    if (RunState.EnteredEvent)
        CloseHandle(RunState.EnteredEvent);
    if (RunState.LeaveEvent)
        CloseHandle(RunState.LeaveEvent);
}

START_TEST(ReadThreadRegisters)
{
    Test_ReadInLoop();
    Test_ReadInService();
}

START_TEST(WriteThreadRegisters)
{
    RUN_REGISTERS Written, Registers;
    BOOL Changed = FALSE;
    CONTEXT Context;
    HANDLE Thread;
    NTSTATUS Status;

    Thread = StartLoop();
    if (!Thread)
        return;

    FillRegisters(&Written, 2);
    if (SuspendInLoop(Thread, &Context))
    {
        RegistersToContext(&Written, &Context);
        Context.ContextFlags = CONTEXT_FULL;
        Status = NtSetContextThread(Thread, &Context);
        ok(Status == STATUS_SUCCESS, "NtSetContextThread returned 0x%lx\n", Status);
        Changed = NT_SUCCESS(Status);
        if (Changed && ReadInLoop(Thread, &Context))
        {
            ContextToRegisters(&Context, &Registers);
            CheckRegisters("read back", &Registers, &Written);
        }
        ResumeInLoop(Thread);
    }

    if (EndThread(Thread) && Changed)
        CheckRegisters("after the write", &RunState.Stored, &Written);
}
