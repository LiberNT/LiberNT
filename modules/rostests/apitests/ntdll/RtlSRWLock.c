/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests slim reader/writer lock wait-block handoff contracts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define STRESS_THREADS 8
#define STRESS_ITERATIONS 20000
#define STRESS_GUARD_MS 10000
#define QUEUED_READERS 6
#define JOIN_TIMEOUT_MS 5000
#define QUEUE_SETTLE_MS 32
#define TURN_READERS 4
#define TURN_ITERATIONS 300000
#define TURN_WRITES 256

typedef struct _SRW_STRESS_CONTEXT
{
    RTL_SRWLOCK Lock;
    volatile LONG Readers;
    volatile LONG Writers;
    volatile LONG Stop;
    volatile LONG Failures;
    volatile LONG Iterations;
} SRW_STRESS_CONTEXT, *PSRW_STRESS_CONTEXT;

typedef struct _SRW_QUEUED_CONTEXT
{
    RTL_SRWLOCK Lock;
    volatile LONG Entered;
    volatile LONG Failures;
    HANDLE Release;
} SRW_QUEUED_CONTEXT, *PSRW_QUEUED_CONTEXT;

/*
 * Every acquirer must leave the lock only through its own wait block hand-
 * off.  A releaser that publishes an uncontended lock word before it has
 * finished walking the wait chain lets waiters return while their stack-
 * allocated wait entries are still referenced.  This stress mix exercises
 * shared chains queued behind exclusive owners and exclusive waiters queued
 * behind shared owners; a use-after-return shows up as an invariant failure,
 * a crash, or a lost wakeup (a thread that never finishes).
 */
static
DWORD
WINAPI
StressThread(
    _In_ LPVOID Parameter)
{
    PSRW_STRESS_CONTEXT Context = Parameter;
    ULONG Seed = GetCurrentThreadId() * 2654435761u + 1;
    volatile LONG Spin;

    while (InterlockedCompareExchange(&Context->Stop, 0, 0) == 0)
    {
        Seed = Seed * 1103515245u + 12345u;
        if (((Seed >> 16) & 0xFF) < 160)
        {
            RtlAcquireSRWLockShared(&Context->Lock);
            InterlockedIncrement(&Context->Readers);
            if (InterlockedCompareExchange(&Context->Writers, 0, 0) != 0)
                InterlockedIncrement(&Context->Failures);
            for (Spin = 0; Spin < 20; Spin++)
                ;
            InterlockedDecrement(&Context->Readers);
            RtlReleaseSRWLockShared(&Context->Lock);
        }
        else
        {
            RtlAcquireSRWLockExclusive(&Context->Lock);
            if (InterlockedIncrement(&Context->Writers) != 1 ||
                InterlockedCompareExchange(&Context->Readers, 0, 0) != 0)
            {
                InterlockedIncrement(&Context->Failures);
            }
            for (Spin = 0; Spin < 50; Spin++)
                ;
            InterlockedDecrement(&Context->Writers);
            RtlReleaseSRWLockExclusive(&Context->Lock);
        }
        InterlockedIncrement(&Context->Iterations);
    }
    return 0;
}

static
VOID
TestStress(VOID)
{
    SRW_STRESS_CONTEXT Context;
    HANDLE Threads[STRESS_THREADS];
    ULONG Index;
    DWORD WaitStatus, Start;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlInitializeSRWLock(&Context.Lock);

    for (Index = 0; Index < STRESS_THREADS; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, StressThread, &Context, 0, NULL);
        ok(Threads[Index] != NULL, "CreateThread failed with %lu\n", GetLastError());
    }

    Start = GetTickCount();
    while (InterlockedCompareExchange(&Context.Iterations, 0, 0) < STRESS_ITERATIONS &&
           GetTickCount() - Start < STRESS_GUARD_MS)
    {
        Sleep(10);
    }
    InterlockedExchange(&Context.Stop, 1);

    WaitStatus = WaitForMultipleObjects(STRESS_THREADS, Threads, TRUE, JOIN_TIMEOUT_MS);
    ok(WaitStatus == WAIT_OBJECT_0,
       "Stress threads did not finish (wait=%lu); a waiter lost its wakeup\n",
       WaitStatus);
    ok(Context.Failures == 0, "Mutual exclusion violated %ld times\n", Context.Failures);
    ok(Context.Iterations >= STRESS_ITERATIONS, "Only %ld of %u iterations completed\n", Context.Iterations, STRESS_ITERATIONS);
    ok(Context.Lock.Ptr == NULL, "Lock word not idle after stress: %p\n", Context.Lock.Ptr);
    trace("SRW stress: %ld iterations, %u wanted, on %u threads\n", Context.Iterations, STRESS_ITERATIONS, STRESS_THREADS);

    for (Index = 0; Index < STRESS_THREADS; Index++)
    {
        if (Threads[Index] != NULL)
        {
            if (WaitStatus != WAIT_OBJECT_0)
                TerminateThread(Threads[Index], 0);
            CloseHandle(Threads[Index]);
        }
    }
}

static
DWORD
WINAPI
QueuedReader(
    _In_ LPVOID Parameter)
{
    PSRW_QUEUED_CONTEXT Context = Parameter;

    RtlAcquireSRWLockShared(&Context->Lock);
    InterlockedIncrement(&Context->Entered);
    /* Hold the shared lock until every reader has been admitted so the
       whole chain is released by one exclusive release. */
    if (WaitForSingleObject(Context->Release, JOIN_TIMEOUT_MS) != WAIT_OBJECT_0)
        InterlockedIncrement(&Context->Failures);
    RtlReleaseSRWLockShared(&Context->Lock);
    return 0;
}

/*
 * Queue several shared acquirers behind an exclusive owner.  The exclusive
 * release must admit the whole shared chain, and the lock must return to
 * idle after the readers leave.
 */
static
VOID
TestQueuedSharedChain(VOID)
{
    SRW_QUEUED_CONTEXT Context;
    HANDLE Threads[QUEUED_READERS];
    ULONG Index;
    ULONG Start;
    DWORD WaitStatus;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlInitializeSRWLock(&Context.Lock);
    Context.Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Context.Release != NULL, "CreateEvent failed with %lu\n", GetLastError());

    RtlAcquireSRWLockExclusive(&Context.Lock);
    for (Index = 0; Index < QUEUED_READERS; Index++)
    {
        Threads[Index] = CreateThread(NULL, 0, QueuedReader, &Context, 0, NULL);
        ok(Threads[Index] != NULL, "CreateThread failed with %lu\n", GetLastError());
    }

    /* Give the readers time to queue up on the wait chain. */
    Sleep(QUEUE_SETTLE_MS);
    ok(Context.Entered == 0, "%ld readers entered while the lock was exclusive\n", Context.Entered);
    ok(Context.Lock.Ptr != NULL, "Readers did not queue on the lock word\n");

    RtlReleaseSRWLockExclusive(&Context.Lock);

    Start = GetTickCount();
    while (InterlockedCompareExchange(&Context.Entered, 0, 0) < QUEUED_READERS &&
           GetTickCount() - Start < JOIN_TIMEOUT_MS)
    {
        Sleep(1);
    }
    ok(Context.Entered == QUEUED_READERS,
       "Only %ld of %u queued readers were admitted\n", Context.Entered, QUEUED_READERS);

    SetEvent(Context.Release);
    WaitStatus = WaitForMultipleObjects(QUEUED_READERS, Threads, TRUE, JOIN_TIMEOUT_MS);
    ok(WaitStatus == WAIT_OBJECT_0, "Queued readers did not finish (wait=%lu)\n", WaitStatus);
    ok(Context.Failures == 0, "%ld readers timed out holding the lock\n", Context.Failures);
    ok(Context.Lock.Ptr == NULL, "Lock word not idle after chain release: %p\n", Context.Lock.Ptr);

    for (Index = 0; Index < QUEUED_READERS; Index++)
    {
        if (Threads[Index] != NULL)
        {
            if (WaitStatus != WAIT_OBJECT_0)
                TerminateThread(Threads[Index], 0);
            CloseHandle(Threads[Index]);
        }
    }
    CloseHandle(Context.Release);
}

/*
 * The try-acquire routines must encode the shared count exactly like the
 * blocking routines so that the matching release returns the lock to idle.
 */
static
VOID
TestTryAcquireEncoding(VOID)
{
    RTL_SRWLOCK Lock;

    RtlInitializeSRWLock(&Lock);

    ok(RtlTryAcquireSRWLockShared(&Lock), "First shared try-acquire failed\n");
    ok(RtlTryAcquireSRWLockShared(&Lock), "Second shared try-acquire failed\n");
    ok(!RtlTryAcquireSRWLockExclusive(&Lock), "Exclusive try-acquire succeeded on a shared lock\n");
    RtlReleaseSRWLockShared(&Lock);
    ok(Lock.Ptr != NULL, "Lock idle with one shared owner remaining\n");
    RtlReleaseSRWLockShared(&Lock);
    ok(Lock.Ptr == NULL, "Lock not idle after releasing both shared owners: %p\n", Lock.Ptr);

    ok(RtlTryAcquireSRWLockExclusive(&Lock), "Exclusive try-acquire failed on an idle lock\n");
    ok(!RtlTryAcquireSRWLockShared(&Lock), "Shared try-acquire succeeded on an exclusive lock\n");
    ok(!RtlTryAcquireSRWLockExclusive(&Lock), "Exclusive try-acquire succeeded twice\n");
    RtlReleaseSRWLockExclusive(&Lock);
    ok(Lock.Ptr == NULL, "Lock not idle after exclusive release: %p\n", Lock.Ptr);

    RtlAcquireSRWLockShared(&Lock);
    ok(RtlTryAcquireSRWLockShared(&Lock), "Shared try-acquire failed on a shared lock\n");
    RtlReleaseSRWLockShared(&Lock);
    RtlReleaseSRWLockShared(&Lock);
    ok(Lock.Ptr == NULL, "Lock not idle after mixed shared release: %p\n", Lock.Ptr);
}

typedef struct _SRW_TURN_CONTEXT
{
    RTL_SRWLOCK Lock;
    HANDLE Start;
    HANDLE Held;
    HANDLE Release;
    volatile LONG Failures;
    volatile LONG Reads;
    LONG Value;
    LONG Mirror;
    ULONG Writes;
} SRW_TURN_CONTEXT, *PSRW_TURN_CONTEXT;

static
DWORD
WINAPI
TurnReader(
    _In_ LPVOID Parameter)
{
    PSRW_TURN_CONTEXT Context = Parameter;
    LONG Torn = 0;
    ULONG Index;

    if (WaitForSingleObject(Context->Start, JOIN_TIMEOUT_MS) != WAIT_OBJECT_0)
    {
        InterlockedIncrement(&Context->Failures);
        return 0;
    }
    for (Index = 0; Index < TURN_ITERATIONS; Index++)
    {
        RtlAcquireSRWLockShared(&Context->Lock);
        if (Context->Mirror != ~Context->Value)
            Torn++;
        RtlReleaseSRWLockShared(&Context->Lock);
    }
    InterlockedExchangeAdd(&Context->Failures, Torn);
    InterlockedExchangeAdd(&Context->Reads, TURN_ITERATIONS);
    return 0;
}

static
DWORD
WINAPI
TurnWriter(
    _In_ LPVOID Parameter)
{
    PSRW_TURN_CONTEXT Context = Parameter;
    ULONG Index;

    if (WaitForSingleObject(Context->Start, JOIN_TIMEOUT_MS) != WAIT_OBJECT_0)
    {
        InterlockedIncrement(&Context->Failures);
        return 0;
    }
    for (Index = 0; Index < Context->Writes; Index++)
    {
        RtlAcquireSRWLockExclusive(&Context->Lock);
        Context->Value++;
        Context->Mirror = ~Context->Value;
        RtlReleaseSRWLockExclusive(&Context->Lock);
    }
    return 0;
}

static
DWORD
WINAPI
TurnHolder(
    _In_ LPVOID Parameter)
{
    PSRW_TURN_CONTEXT Context = Parameter;

    RtlAcquireSRWLockShared(&Context->Lock);
    SetEvent(Context->Held);
    if (WaitForSingleObject(Context->Release, JOIN_TIMEOUT_MS) != WAIT_OBJECT_0)
        InterlockedIncrement(&Context->Failures);
    RtlReleaseSRWLockShared(&Context->Lock);
    return 0;
}

static
VOID
TestSharedTurns(
    _In_ BOOLEAN WithHolder,
    _In_ ULONG Writes)
{
    SRW_TURN_CONTEXT Context;
    HANDLE Threads[TURN_READERS + 1];
    HANDLE Holder = NULL;
    ULONG Count = 0, Index;
    DWORD WaitStatus;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlInitializeSRWLock(&Context.Lock);
    Context.Mirror = ~Context.Value;
    Context.Writes = Writes;
    Context.Start = CreateEventW(NULL, TRUE, FALSE, NULL);
    Context.Held = CreateEventW(NULL, TRUE, FALSE, NULL);
    Context.Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Context.Start && Context.Held && Context.Release, "CreateEventW failed with %lu\n", GetLastError());
    if (!Context.Start || !Context.Held || !Context.Release)
        goto Cleanup;

    if (WithHolder)
    {
        Holder = CreateThread(NULL, 0, TurnHolder, &Context, 0, NULL);
        ok(Holder != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Holder == NULL)
            goto Cleanup;
        WaitStatus = WaitForSingleObject(Context.Held, JOIN_TIMEOUT_MS);
        ok(WaitStatus == WAIT_OBJECT_0, "Shared owner did not acquire the lock: %lu\n", WaitStatus);
    }

    for (Index = 0; Index < TURN_READERS; Index++)
    {
        Threads[Count] = CreateThread(NULL, 0, TurnReader, &Context, 0, NULL);
        ok(Threads[Count] != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Threads[Count] != NULL)
            Count++;
    }
    if (Writes != 0)
    {
        Threads[Count] = CreateThread(NULL, 0, TurnWriter, &Context, 0, NULL);
        ok(Threads[Count] != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Threads[Count] != NULL)
            Count++;
    }

    SetEvent(Context.Start);
    WaitStatus = Count ? WaitForMultipleObjects(Count, Threads, TRUE, JOIN_TIMEOUT_MS) : WAIT_FAILED;
    ok(WaitStatus == WAIT_OBJECT_0, "Readers did not finish (owner=%u, writes=%lu, wait=%lu)\n", WithHolder, Writes, WaitStatus);
    ok(Context.Reads == TURN_READERS * TURN_ITERATIONS, "Readers completed %ld of %d acquisitions\n", Context.Reads, TURN_READERS * TURN_ITERATIONS);
    ok(Context.Value == (LONG)Writes, "Writer completed %ld of %lu updates\n", Context.Value, Writes);
    ok(Context.Failures == 0, "A reader saw a half-written value or a wait failed, %ld times\n", Context.Failures);

    if (Holder != NULL)
    {
        ok(Context.Lock.Ptr != NULL, "Lock idle while a shared owner remains\n");
        SetEvent(Context.Release);
        WaitStatus = WaitForSingleObject(Holder, JOIN_TIMEOUT_MS);
        ok(WaitStatus == WAIT_OBJECT_0, "Shared owner did not leave: %lu\n", WaitStatus);
    }
    ok(Context.Lock.Ptr == NULL, "Lock word not idle after the readers left: %p\n", Context.Lock.Ptr);

Cleanup:
    for (Index = 0; Index < Count; Index++)
    {
        if (WaitForSingleObject(Threads[Index], 0) != WAIT_OBJECT_0)
            TerminateThread(Threads[Index], 0);
        CloseHandle(Threads[Index]);
    }
    if (Holder != NULL)
    {
        if (WaitForSingleObject(Holder, 0) != WAIT_OBJECT_0)
            TerminateThread(Holder, 0);
        CloseHandle(Holder);
    }
    if (Context.Start)
        CloseHandle(Context.Start);
    if (Context.Held)
        CloseHandle(Context.Held);
    if (Context.Release)
        CloseHandle(Context.Release);
}

typedef struct _SRW_PRIORITY_CONTEXT
{
    RTL_SRWLOCK Lock;
    HANDLE Held;
    HANDLE Release;
    HANDLE Entering;
    LONG Entered;
    BOOL SharedOwner;
    BOOL SharedWaiter;
} SRW_PRIORITY_CONTEXT, *PSRW_PRIORITY_CONTEXT;

static
DWORD
WINAPI
PriorityOwner(
    _In_ LPVOID Parameter)
{
    PSRW_PRIORITY_CONTEXT Context = Parameter;

    if (Context->SharedOwner)
        RtlAcquireSRWLockShared(&Context->Lock);
    else
        RtlAcquireSRWLockExclusive(&Context->Lock);
    SetEvent(Context->Held);
    WaitForSingleObject(Context->Release, INFINITE);
    if (Context->SharedOwner)
        RtlReleaseSRWLockShared(&Context->Lock);
    else
        RtlReleaseSRWLockExclusive(&Context->Lock);
    return 0;
}

static
DWORD
WINAPI
PriorityWaiter(
    _In_ LPVOID Parameter)
{
    PSRW_PRIORITY_CONTEXT Context = Parameter;

    if (InterlockedIncrement(&Context->Entered) == 2)
        SetEvent(Context->Entering);
    if (Context->SharedWaiter)
        RtlAcquireSRWLockShared(&Context->Lock);
    else
        RtlAcquireSRWLockExclusive(&Context->Lock);
    if (Context->SharedWaiter)
        RtlReleaseSRWLockShared(&Context->Lock);
    else
        RtlReleaseSRWLockExclusive(&Context->Lock);
    return 0;
}

static
VOID
TestPriorityProgress(VOID)
{
    DWORD_PTR ProcessMask, SystemMask, Cpu;
    ULONG Mode;
    BOOL Success;
    INT OldPriority;

    Success = GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask);
    ok(Success, "GetProcessAffinityMask failed with %lu\n", GetLastError());
    if (!Success)
        return;
    Cpu = ProcessMask & (0 - ProcessMask);
    OldPriority = GetThreadPriority(GetCurrentThread());
    Success = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    ok(Success, "Setting supervisor priority failed with %lu\n", GetLastError());
    if (!Success)
        return;

    for (Mode = 0; Mode < 3; ++Mode)
    {
        SRW_PRIORITY_CONTEXT Context = {0};
        HANDLE Threads[3] = {NULL, NULL, NULL};
        DWORD WaitStatus = WAIT_FAILED;
        ULONG Index;

        Context.SharedOwner = Mode == 1;
        Context.SharedWaiter = Mode == 2;
        Context.Held = CreateEventW(NULL, TRUE, FALSE, NULL);
        Context.Release = CreateEventW(NULL, TRUE, FALSE, NULL);
        Context.Entering = CreateEventW(NULL, TRUE, FALSE, NULL);
        Threads[0] = CreateThread(NULL, 0, PriorityOwner, &Context, CREATE_SUSPENDED, NULL);
        Threads[1] = CreateThread(NULL, 0, PriorityWaiter, &Context, CREATE_SUSPENDED, NULL);
        Threads[2] = CreateThread(NULL, 0, PriorityWaiter, &Context, CREATE_SUSPENDED, NULL);
        Success = Context.Held && Context.Release && Context.Entering && Threads[0] && Threads[1] && Threads[2];
        ok(Success, "Priority test setup failed with %lu\n", GetLastError());
        if (!Success)
            goto Cleanup;

        Success = SetThreadAffinityMask(Threads[0], Cpu) != 0 && SetThreadAffinityMask(Threads[1], Cpu) != 0 && SetThreadAffinityMask(Threads[2], Cpu) != 0;
        ok(Success, "SetThreadAffinityMask failed with %lu\n", GetLastError());
        if (!Success)
            goto Cleanup;
        Success = SetThreadPriority(Threads[0], THREAD_PRIORITY_LOWEST) && SetThreadPriority(Threads[1], THREAD_PRIORITY_HIGHEST) && SetThreadPriority(Threads[2], THREAD_PRIORITY_HIGHEST);
        ok(Success, "SetThreadPriority failed with %lu\n", GetLastError());
        if (!Success)
            goto Cleanup;
        Success = SetThreadPriorityBoost(Threads[0], TRUE) && SetThreadPriorityBoost(Threads[1], TRUE) && SetThreadPriorityBoost(Threads[2], TRUE);
        ok(Success, "SetThreadPriorityBoost failed with %lu\n", GetLastError());
        if (!Success)
            goto Cleanup;

        ResumeThread(Threads[0]);
        WaitStatus = WaitForSingleObject(Context.Held, JOIN_TIMEOUT_MS);
        ok(WaitStatus == WAIT_OBJECT_0, "Owner did not acquire the lock: %lu\n", WaitStatus);
        if (WaitStatus != WAIT_OBJECT_0)
            goto Cleanup;
        ResumeThread(Threads[1]);
        ResumeThread(Threads[2]);
        WaitStatus = WaitForSingleObject(Context.Entering, JOIN_TIMEOUT_MS);
        ok(WaitStatus == WAIT_OBJECT_0, "Waiter did not start: %lu\n", WaitStatus);
        if (WaitStatus != WAIT_OBJECT_0)
            goto Cleanup;

        Sleep(QUEUE_SETTLE_MS);
        SetEvent(Context.Release);
        WaitStatus = WaitForMultipleObjects(3, Threads, TRUE, 2000);
        ok(WaitStatus == WAIT_OBJECT_0, "Higher-priority waiter starved the %s owner (%s waiter, wait=%lu)\n", Context.SharedOwner ? "shared" : "exclusive", Context.SharedWaiter ? "shared" : "exclusive", WaitStatus);
        if (WaitStatus != WAIT_OBJECT_0)
        {
            SetThreadPriority(Threads[0], THREAD_PRIORITY_TIME_CRITICAL);
            WaitStatus = WaitForMultipleObjects(3, Threads, TRUE, JOIN_TIMEOUT_MS);
            ok(WaitStatus == WAIT_OBJECT_0, "Priority test threads failed to finish after recovery: %lu\n", WaitStatus);
        }

Cleanup:
        for (Index = 0; Index < 3; ++Index)
        {
            if (Threads[Index])
            {
                if (WaitForSingleObject(Threads[Index], 0) != WAIT_OBJECT_0)
                    TerminateThread(Threads[Index], 0);
                CloseHandle(Threads[Index]);
            }
        }
        if (Context.Held)
            CloseHandle(Context.Held);
        if (Context.Release)
            CloseHandle(Context.Release);
        if (Context.Entering)
            CloseHandle(Context.Entering);
    }
    SetThreadPriority(GetCurrentThread(), OldPriority);
}

#if defined(_M_IX86) || defined(_M_AMD64)

#define STEP_BEGIN_CODE 0xE0535257
#define TRAP_FLAG 0x100
#define BACKOFF_FIRST 64
#define BACKOFF_LAST 8192
#define BACKOFF_CYCLES 10
#define BACKOFF_FAILURES 9
#define BACKOFF_ROUNDS 16
#define STEPS_PER_PAUSE 16
#define STEPS_OUTSIDE 0x4000

typedef struct _SRW_STEP_CONTEXT
{
    RTL_SRWLOCK Lock;
    ULONG_PTR Entry;
    ULONG_PTR Return;
    ULONG ThreadId;
    ULONG Wanted;
    ULONG Failures;
    ULONG Limit;
    ULONG Budget;
    BOOLEAN Inside;
    BOOLEAN Restore;
    BOOLEAN Exchanged;
    BOOLEAN Expired;
    ULONG Pauses[BACKOFF_FAILURES];
} SRW_STEP_CONTEXT, *PSRW_STEP_CONTEXT;

static SRW_STEP_CONTEXT Step;

static
ULONG
BackoffPauses(
    _In_ ULONG Window)
{
    return Window * BACKOFF_CYCLES / SharedUserData->CyclesPerYield;
}

/*
 * Executes the acquisition one instruction at a time. The lock is owned only
 * while a locked instruction executes, so every exchange fails although the
 * acquirer has just read a free lock. An acquisition that uses up its budget
 * gets the lock back and runs on without the trap flag.
 */
static
LONG
CALLBACK
StepHandler(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    PCONTEXT Context = Pointers->ContextRecord;
    ULONG Code = Pointers->ExceptionRecord->ExceptionCode;
    ULONG_PTR Pc, *Stack;
    const UCHAR *Bytes;

    if (GetCurrentThreadId() != Step.ThreadId)
        return EXCEPTION_CONTINUE_SEARCH;
    if (Code == STEP_BEGIN_CODE)
    {
        Context->EFlags |= TRAP_FLAG;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (Code != (ULONG)EXCEPTION_SINGLE_STEP)
        return EXCEPTION_CONTINUE_SEARCH;

#ifdef _M_AMD64
    Pc = Context->Rip;
    Stack = (PULONG_PTR)Context->Rsp;
#else
    Pc = Context->Eip;
    Stack = (PULONG_PTR)Context->Esp;
#endif
    Bytes = (const UCHAR *)Pc;

    if (Step.Restore)
    {
        Step.Restore = FALSE;
        Step.Lock.Ptr = NULL;
    }
    if (Step.Budget == 0)
    {
        Step.Expired = TRUE;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    Step.Budget--;

    if (!Step.Inside)
    {
        if (Pc == Step.Entry)
        {
            Step.Inside = TRUE;
            Step.Return = *Stack;
        }
        Context->EFlags |= TRAP_FLAG;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (Pc == Step.Return)
        return EXCEPTION_CONTINUE_EXECUTION;

    if (Bytes[0] == 0xF0 && Step.Failures < Step.Wanted)
    {
        Step.Exchanged = TRUE;
        Step.Restore = TRUE;
        Step.Lock.Ptr = (PVOID)1;
    }
    else if (Bytes[0] == 0xF3 && Bytes[1] == 0x90 && (Step.Exchanged || Step.Failures != 0))
    {
        if (Step.Exchanged)
            Step.Failures++;
        Step.Exchanged = FALSE;
        if (++Step.Pauses[Step.Failures - 1] > Step.Limit)
        {
            Step.Expired = TRUE;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    Context->EFlags |= TRAP_FLAG;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static
BOOLEAN
StepAcquire(
    _In_ ULONG Failures)
{
    RtlZeroMemory(Step.Pauses, sizeof(Step.Pauses));
    Step.Budget = STEPS_OUTSIDE + Failures * (Step.Limit + 1) * STEPS_PER_PAUSE;
    Step.Wanted = Failures;
    Step.Failures = 0;
    Step.Inside = FALSE;
    Step.Restore = FALSE;
    Step.Exchanged = FALSE;
    Step.Expired = FALSE;
    RtlInitializeSRWLock(&Step.Lock);
    RaiseException(STEP_BEGIN_CODE, 0, 0, NULL);
    RtlAcquireSRWLockExclusive(&Step.Lock);
    ok(Step.Lock.Ptr == (PVOID)1, "The lock is not owned after the acquisition: %p\n", Step.Lock.Ptr);
    RtlReleaseSRWLockExclusive(&Step.Lock);
    ok(Step.Lock.Ptr == NULL, "The lock is not idle after the release: %p\n", Step.Lock.Ptr);
    ok(Step.Inside, "The acquisition was not followed\n");
    ok(!Step.Expired, "The acquisition used up its budget after %lu back-offs\n", Step.Failures);
    return Step.Inside && !Step.Expired;
}

static
VOID
TestExclusiveBackoff(VOID)
{
    ULONG Index, Window, Low, High;
    PVOID Handler;

    ok(SharedUserData->CyclesPerYield != 0, "The cost of a processor yield was not measured\n");
    if (SharedUserData->CyclesPerYield == 0 || NtCurrentPeb()->NumberOfProcessors == 1)
    {
        skip("No back-off without a yield cost or on one processor\n");
        return;
    }
    if (BackoffPauses(BACKOFF_FIRST) == 0)
    {
        skip("The first window is shorter than one yield\n");
        return;
    }
    Step.ThreadId = GetCurrentThreadId();
    Step.Entry = (ULONG_PTR)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlAcquireSRWLockExclusive");
    ok(Step.Entry != 0, "RtlAcquireSRWLockExclusive was not found\n");
    if (Step.Entry == 0)
        return;
    Step.Limit = BackoffPauses(2 * BACKOFF_LAST);
    Handler = AddVectoredExceptionHandler(1, StepHandler);
    ok(Handler != NULL, "AddVectoredExceptionHandler failed with %lu\n", GetLastError());
    if (Handler == NULL)
        return;

    /* Each failure in one acquisition doubles the window up to its limit. */
    if (!StepAcquire(BACKOFF_FAILURES))
    {
        RemoveVectoredExceptionHandler(Handler);
        return;
    }
    ok(Step.Failures == BACKOFF_FAILURES, "The acquirer backed off %lu times\n", Step.Failures);
    for (Index = 0; Index < BACKOFF_FAILURES; Index++)
    {
        Window = min(BACKOFF_FIRST << Index, BACKOFF_LAST);
        Low = BackoffPauses(Window);
        High = BackoffPauses(2 * Window - 1);
        ok(Step.Pauses[Index] >= Low && Step.Pauses[Index] <= High,
           "Failure %lu paused %lu times, expected %lu to %lu\n", Index, Step.Pauses[Index], Low, High);
    }

    /* An acquisition starts again from the first window, whatever happened before it. */
    Low = BackoffPauses(BACKOFF_FIRST);
    High = BackoffPauses(2 * BACKOFF_FIRST - 1);
    for (Index = 0; Index < BACKOFF_ROUNDS; Index++)
    {
        if (!StepAcquire(1))
            break;
        ok(Step.Pauses[0] >= Low && Step.Pauses[0] <= High,
           "Round %lu paused %lu times, expected %lu to %lu\n", Index, Step.Pauses[0], Low, High);
    }
    RemoveVectoredExceptionHandler(Handler);
}

#endif

START_TEST(RtlSRWLock)
{
    TestTryAcquireEncoding();
    TestQueuedSharedChain();
    TestStress();
    TestSharedTurns(FALSE, 0);
    TestSharedTurns(TRUE, 0);
    TestSharedTurns(FALSE, TURN_WRITES);
    TestPriorityProgress();
#if defined(_M_IX86) || defined(_M_AMD64)
    TestExclusiveBackoff();
#endif
}
