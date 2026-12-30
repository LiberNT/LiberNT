/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Portable AMD64-on-ARM64 thread suspension parity probe
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define SPIN_RBX 0x1122334455667788ULL
#define SPIN_R12 0x99AABBCCDDEEFF00ULL
#define SPIN_NEW_R12 0x0123456789ABCDEFULL
#define FIRST_LOOP 36
#define FIRST_LOOP_END 51
#define SECOND_LOOP 51
#define SECOND_LOOP_END 65
#define SPIN_ROUNDS 200
#define WORKER_COUNT 4
#define STRESS_ROUNDS 5000
#define STRESS_TIME 10000
#define STALL_TIME 20000
#define CODE_SIZE 0x10000
#define CODE_STEP 16
#define REDIRECT_TIME 30000
#define REDIRECT_DEPTH 9
#define REDIRECT_INPUTS 64

typedef INT (WINAPI *PCODE_FUNCTION)(VOID);
typedef VOID (NTAPI *PRESTORE_CONTEXT)(PCONTEXT, PVOID);

typedef struct _SPIN_STATE
{
    volatile LONG64 FirstCount;
    volatile ULONG64 FirstValue;
    volatile LONG Stop;
    LONG Reserved;
    volatile LONG64 SecondCount;
    volatile ULONG64 SecondValue;
} SPIN_STATE, *PSPIN_STATE;

typedef struct _WORKER
{
    HANDLE Thread;
    volatile LONG64 Calls;
    volatile LONG Errors;
} WORKER, *PWORKER;

static const BYTE SpinCode[] =
{
    0x53,
    0x41, 0x54,
    0x48, 0x83, 0xEC, 0x18,
    0x0F, 0x11, 0x34, 0x24,
    0x48, 0xBB, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
    0x49, 0xBC, 0x00, 0xFF, 0xEE, 0xDD, 0xCC, 0xBB, 0xAA, 0x99,
    0x66, 0x48, 0x0F, 0x6E, 0xF3,
    0x48, 0xFF, 0x01,
    0x4C, 0x89, 0x61, 0x08,
    0x83, 0x79, 0x10, 0x00,
    0x74, 0xF3,
    0xEB, 0x0E,
    0x48, 0xFF, 0x41, 0x18,
    0x4C, 0x89, 0x61, 0x20,
    0x83, 0x79, 0x10, 0x00,
    0x74, 0xF2,
    0x0F, 0x10, 0x34, 0x24,
    0x48, 0x83, 0xC4, 0x18,
    0x41, 0x5C,
    0x5B,
    0x31, 0xC0,
    0xC3
};

static LONG Checks;
static LONG Failures;
static volatile LONG StopWorkers;
static volatile LONG Progress;
static volatile LONG Finished;
static PRESTORE_CONTEXT RestoreContext;
static CONTEXT InterruptedContext;
static volatile LONG RedirectPending;
static volatile LONG64 RedirectCount;
static volatile LONG64 ResultCount;
static volatile LONG ResultErrors;
static volatile ULONG64 RedirectValue;
static ULONG64 Expected[REDIRECT_INPUTS];

static void
report(BOOL Success, PCSTR Format, ...)
{
    CHAR Text[256];
    CHAR Line[320];
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(Text, sizeof(Text), Format, Arguments);
    va_end(Arguments);
    Text[sizeof(Text) - 1] = ANSI_NULL;

    Checks++;
    if (!Success)
        Failures++;

    snprintf(Line, sizeof(Line), "%s: %s\n", Success ? "PASS" : "FAIL", Text);
    fputs(Line, stdout);
    fflush(stdout);
    OutputDebugStringA(Line);
}

static void
summary(void)
{
    printf("suspend_parity: %ld checks, %ld failures\n", Checks, Failures);
    fflush(stdout);
}

static LONG WINAPI
unhandled_exception(PEXCEPTION_POINTERS Information)
{
    report(FALSE, "a thread crashed with 0x%08lx at %p", Information->ExceptionRecord->ExceptionCode, Information->ExceptionRecord->ExceptionAddress);
    summary();
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}

static DWORD WINAPI
watchdog(PVOID Parameter)
{
    LONG Last = -1;

    UNREFERENCED_PARAMETER(Parameter);

    while (!Finished)
    {
        LONG Current = Progress;

        if (Current == Last)
        {
            report(FALSE, "a suspended thread kept the program from running, round %ld", Current);
            summary();
            TerminateProcess(GetCurrentProcess(), 2);
        }

        Last = Current;
        Sleep(STALL_TIME);
    }

    return 0;
}

static BOOL
wait_for_change(volatile LONG64 *Counter)
{
    LONG64 Start = *Counter;
    DWORD Tick = GetTickCount();

    while (*Counter == Start)
    {
        if (GetTickCount() - Tick > 5000)
            return FALSE;
        Sleep(0);
    }

    return TRUE;
}

static BOOL
get_context(HANDLE Thread, PCONTEXT Context)
{
    ZeroMemory(Context, sizeof(*Context));
    Context->ContextFlags = CONTEXT_FULL;
    return GetThreadContext(Thread, Context);
}

static void
test_spinning_thread(void)
{
    static SPIN_STATE State;
    CONTEXT Context;
    HANDLE Thread;
    PBYTE Code;
    LONG Round;
    LONG SuspendErrors = 0, ContextErrors = 0, RipErrors = 0, RegisterErrors = 0, VectorErrors = 0;
    LONG MoveErrors = 0, ResumeErrors = 0, StuckErrors = 0;
    ULONG64 FirstBadRip = 0;

    Code = VirtualAlloc(NULL, sizeof(SpinCode), MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CopyMemory(Code, SpinCode, sizeof(SpinCode));
    FlushInstructionCache(GetCurrentProcess(), Code, sizeof(SpinCode));

    Thread = CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)Code, &State, 0, NULL);
    report(Thread != NULL && wait_for_change(&State.FirstCount), "the thread runs");

    for (Round = 0; Round < SPIN_ROUNDS; Round++)
    {
        LONG64 Count;
        ULONG64 Rip;

        Progress++;

        if (SuspendThread(Thread) != 0)
            SuspendErrors++;

        if (!get_context(Thread, &Context))
            ContextErrors++;

        Count = State.FirstCount;
        Rip = Context.Rip - (ULONG64)Code;
        if (Rip < FIRST_LOOP || Rip >= FIRST_LOOP_END)
        {
            if (RipErrors++ == 0)
                FirstBadRip = Context.Rip;
        }
        if (Context.Rbx != SPIN_RBX || Context.R12 != SPIN_R12 || Context.Rcx != (ULONG64)&State)
            RegisterErrors++;
        if (Context.Xmm6.Low != SPIN_RBX)
            VectorErrors++;

        Sleep(Round % 20 == 0 ? 20 : 0);
        if (State.FirstCount != Count)
            MoveErrors++;

        if (ResumeThread(Thread) != 1)
            ResumeErrors++;
        if (!wait_for_change(&State.FirstCount))
            StuckErrors++;
    }

    report(SuspendErrors == 0, "SuspendThread returns 0 for a running thread, %ld wrong", SuspendErrors);
    report(ContextErrors == 0, "GetThreadContext works for a suspended thread, %ld wrong", ContextErrors);
    report(RipErrors == 0, "Rip is inside the x64 loop at %p, %ld of %d wrong, first %p", Code, RipErrors, SPIN_ROUNDS, (PVOID)FirstBadRip);
    report(RegisterErrors == 0, "Rbx, Rcx and R12 have the values of the x64 code, %ld of %d wrong", RegisterErrors, SPIN_ROUNDS);
    report(VectorErrors == 0, "Xmm6 has the value of the x64 code, %ld of %d wrong", VectorErrors, SPIN_ROUNDS);
    report(MoveErrors == 0, "the thread does not run while it is suspended, %ld wrong", MoveErrors);
    report(ResumeErrors == 0, "ResumeThread returns 1, %ld wrong", ResumeErrors);
    report(StuckErrors == 0, "the thread runs again after ResumeThread, %ld wrong", StuckErrors);

    for (Round = 0; Round < SPIN_ROUNDS; Round++)
    {
        Progress++;
        SuspendThread(Thread);
        ResumeThread(Thread);
    }
    report(wait_for_change(&State.FirstCount), "the thread runs after quick suspend and resume pairs");

    SuspendThread(Thread);
    report(SuspendThread(Thread) == 1, "a second SuspendThread returns 1");
    report(ResumeThread(Thread) == 2, "ResumeThread returns 2 for a thread suspended twice");
    report(get_context(Thread, &Context), "GetThreadContext works before the context is changed");

    Context.Rip = (ULONG64)Code + SECOND_LOOP;
    Context.R12 = SPIN_NEW_R12;
    report(SetThreadContext(Thread, &Context), "SetThreadContext works for a suspended thread");

    report(get_context(Thread, &Context) && Context.Rip == (ULONG64)Code + SECOND_LOOP && Context.R12 == SPIN_NEW_R12,
           "the new context can be read back, Rip %p", (PVOID)Context.Rip);
    report(State.SecondCount == 0, "the thread does not run before it is resumed");

    ResumeThread(Thread);
    report(wait_for_change(&State.SecondCount), "the thread runs from the new Rip");
    report(State.SecondValue == SPIN_NEW_R12, "the thread has the new R12, got %016I64x", State.SecondValue);

    SuspendThread(Thread);
    report(get_context(Thread, &Context) && Context.Rip >= (ULONG64)Code + SECOND_LOOP && Context.Rip < (ULONG64)Code + SECOND_LOOP_END,
           "Rip is inside the second x64 loop, got %p", (PVOID)Context.Rip);
    ResumeThread(Thread);

    State.Stop = 1;
    report(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the thread ends");
    CloseHandle(Thread);
    VirtualFree(Code, 0, MEM_RELEASE);
}

static LONG
run_new_code(PBYTE Code, ULONG Index)
{
    PBYTE Entry = Code + (Index * CODE_STEP) % CODE_SIZE;

    Entry[0] = 0xB8;
    *(ULONG UNALIGNED *)(Entry + 1) = Index;
    Entry[5] = 0xC3;
    FlushInstructionCache(GetCurrentProcess(), Entry, 6);

    return ((PCODE_FUNCTION)Entry)() == (INT)Index ? 0 : 1;
}

static DWORD WINAPI
worker_thread(PVOID Parameter)
{
    PWORKER Worker = Parameter;
    PBYTE Code = VirtualAlloc(NULL, CODE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    ULONG Index = 0;

    while (!StopWorkers)
    {
        Worker->Errors += run_new_code(Code, Index++);
        Worker->Calls++;
    }

    return 0;
}

static void
test_code_generation(void)
{
    static WORKER Workers[WORKER_COUNT];
    PBYTE Code = VirtualAlloc(NULL, CODE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    LONG SuspendErrors = 0, ContextErrors = 0, CodeErrors = 0, WorkerErrors = 0, Ended = 0, Alive = 0;
    DWORD Start;
    ULONG Index, Round;
    CONTEXT Context;

    for (Index = 0; Index < WORKER_COUNT; Index++)
        Workers[Index].Thread = CreateThread(NULL, 0, worker_thread, &Workers[Index], 0, NULL);

    Start = GetTickCount();
    for (Round = 0; Round < STRESS_ROUNDS && GetTickCount() - Start < STRESS_TIME; Round++)
    {
        PWORKER Worker = &Workers[Round % WORKER_COUNT];

        Progress++;
        if (SuspendThread(Worker->Thread) != 0)
            SuspendErrors++;
        if (!get_context(Worker->Thread, &Context) || Context.Rip == 0)
            ContextErrors++;
        CodeErrors += run_new_code(Code, Round);
        if (ResumeThread(Worker->Thread) != 1)
            SuspendErrors++;
    }

    for (Index = 0; Index < WORKER_COUNT; Index++)
    {
        Progress++;
        if (wait_for_change(&Workers[Index].Calls))
            Alive++;
    }

    StopWorkers = 1;
    for (Index = 0; Index < WORKER_COUNT; Index++)
    {
        Progress++;
        if (WaitForSingleObject(Workers[Index].Thread, 5000) == WAIT_OBJECT_0)
            Ended++;
        WorkerErrors += Workers[Index].Errors;
        CloseHandle(Workers[Index].Thread);
    }

    report(SuspendErrors == 0, "threads that generate code can be suspended and resumed, %ld wrong", SuspendErrors);
    report(ContextErrors == 0, "their contexts can be read, %ld wrong", ContextErrors);
    report(CodeErrors == 0, "new code runs while one of them is suspended, %ld wrong", CodeErrors);
    report(WorkerErrors == 0, "their own new code gives the right results, %ld wrong", WorkerErrors);
    report(Alive == WORKER_COUNT, "they still run, %ld of %d", Alive, WORKER_COUNT);
    report(Ended == WORKER_COUNT, "they end, %ld of %d", Ended, WORKER_COUNT);
}

static __declspec(noinline) ULONG64
mix(ULONG64 Value, INT Depth)
{
    ULONG64 First;

    if (Depth <= 0)
        return Value * 0x9E3779B97F4A7C15ULL;

    First = mix(Value ^ Depth, Depth - 1);
    return ((First << 13) | (First >> 51)) + mix(Value + Depth, Depth - 2);
}

static DWORD WINAPI
mix_thread(PVOID Parameter)
{
    ULONG Index = 0;

    UNREFERENCED_PARAMETER(Parameter);

    while (!StopWorkers)
    {
        if (mix(Index, REDIRECT_DEPTH) != Expected[Index])
            ResultErrors++;
        Index = (Index + 1) % REDIRECT_INPUTS;
        ResultCount++;
    }

    return 0;
}

static void
redirected_code(void)
{
    CONTEXT Context = InterruptedContext;

    RedirectValue += mix(RedirectValue, REDIRECT_DEPTH);
    RedirectCount++;
    RedirectPending = 0;
    RestoreContext(&Context, NULL);
}

static void
test_redirection(void)
{
    ULONG64 Base = (ULONG64)GetModuleHandleW(NULL);
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    ULONG64 Size = Headers->OptionalHeader.SizeOfImage;
    LONG ContextErrors = 0, Rounds = 0, Inside = 0, Sent = 0;
    CONTEXT Context;
    HANDLE Thread;
    DWORD Start;
    ULONG Index;

    RestoreContext = (PRESTORE_CONTEXT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlRestoreContext");
    for (Index = 0; Index < REDIRECT_INPUTS; Index++)
        Expected[Index] = mix(Index, REDIRECT_DEPTH);

    StopWorkers = 0;
    Thread = CreateThread(NULL, 0, mix_thread, NULL, 0, NULL);
    Start = GetTickCount();

    while (GetTickCount() - Start < REDIRECT_TIME)
    {
        Progress++;
        Rounds++;
        SuspendThread(Thread);
        if (!get_context(Thread, &Context))
            ContextErrors++;

        if (Context.Rip - Base < Size)
        {
            Inside++;
            if (Rounds % 8 == 0 && !RedirectPending)
            {
                RedirectPending = 1;
                InterruptedContext = Context;
                Context.Rsp = ((Context.Rsp - 512) & ~15ULL) - 8;
                Context.Rip = (ULONG64)redirected_code;
                if (SetThreadContext(Thread, &Context))
                    Sent++;
            }
        }
        ResumeThread(Thread);
        if (Rounds % 8 == 0)
            Sleep(0);
    }

    Sleep(100);
    StopWorkers = 1;
    report(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "the redirected thread ends");
    CloseHandle(Thread);

    printf("%ld rounds, %ld inside the program, %ld redirections, %I64d results\n", Rounds, Inside, Sent, (LONGLONG)ResultCount);
    report(ContextErrors == 0, "its context can be read, %ld wrong", ContextErrors);
    report(Inside > Rounds / 10, "Rip is inside the program, %ld of %ld rounds", Inside, Rounds);
    report(Sent != 0 && RedirectCount == Sent, "every redirection runs, %I64d of %ld", RedirectCount, Sent);
    report(ResultErrors == 0, "its results are right, %ld wrong", ResultErrors);
}

int
main(int argc, char **argv)
{
    HANDLE Watchdog;

    SetUnhandledExceptionFilter(unhandled_exception);
    Watchdog = CreateThread(NULL, 0, watchdog, NULL, 0, NULL);

    if (argc < 2 || strcmp(argv[1], "context") == 0)
        test_spinning_thread();
    if (argc < 2 || strcmp(argv[1], "code") == 0)
        test_code_generation();
    if (argc < 2 || strcmp(argv[1], "redirect") == 0)
        test_redirection();

    Finished = 1;
    CloseHandle(Watchdog);
    summary();
    return Failures != 0;
}
