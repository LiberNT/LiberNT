/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests priority-boost control state and wait-boost scheduler behavior
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "precomp.h"
#include "threadwait.h"

#include <ndk/psfuncs.h>

#define BOOST_ITERATIONS 5
#define BOOST_WAIT_STATE_MS 5000
#define BOOST_THREAD_WAIT_MS 2000

typedef struct _BOOST_CASE
{
    HANDLE Event;
    DWORD ThreadId;
    volatile LONG Done;
    volatile LONG StartPriority;
    volatile LONG Priority;
    volatile NTSTATUS StartStatus;
    volatile NTSTATUS Status;
} BOOST_CASE, *PBOOST_CASE;

typedef struct _BOOST_PAIR
{
    HANDLE Event;
    DWORD EnabledThreadId;
    DWORD DisabledThreadId;
    volatile LONG Done;
    volatile LONG EnabledStartPriority;
    volatile LONG EnabledPriority;
    volatile NTSTATUS EnabledStartStatus;
    volatile NTSTATUS EnabledStatus;
    volatile LONG DisabledStartPriority;
    volatile LONG DisabledPriority;
    volatile NTSTATUS DisabledStartStatus;
    volatile NTSTATUS DisabledStatus;
} BOOST_PAIR, *PBOOST_PAIR;

static
DWORD
WINAPI
RoundtripThread(
    _In_ PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return 0;
}

static
KPRIORITY
QueryCurrentPriority(
    _Out_ PNTSTATUS Status)
{
    THREAD_BASIC_INFORMATION Basic;

    ZeroMemory(&Basic, sizeof(Basic));
    *Status = NtQueryInformationThread(GetCurrentThread(),
                                     ThreadBasicInformation,
                                     &Basic,
                                     sizeof(Basic),
                                     NULL);
    return Basic.Priority;
}

static
DWORD
WINAPI
BoostWaiter(
    _Inout_ PVOID Parameter)
{
    PBOOST_CASE BoostCase = Parameter;
    NTSTATUS Status;

    BoostCase->StartPriority = QueryCurrentPriority(&Status);
    BoostCase->StartStatus = Status;
    WaitForSingleObject(BoostCase->Event, INFINITE);

    BoostCase->Priority = QueryCurrentPriority(&Status);
    BoostCase->Status = Status;
    InterlockedIncrement(&BoostCase->Done);
    return 0;
}

static
DWORD
WINAPI
EnabledBoostWaiter(
    _Inout_ PVOID Parameter)
{
    PBOOST_PAIR Pair = Parameter;
    NTSTATUS Status;

    Pair->EnabledStartPriority = QueryCurrentPriority(&Status);
    Pair->EnabledStartStatus = Status;
    WaitForSingleObject(Pair->Event, INFINITE);

    Pair->EnabledPriority = QueryCurrentPriority(&Status);
    Pair->EnabledStatus = Status;
    InterlockedIncrement(&Pair->Done);
    return 0;
}

static
DWORD
WINAPI
DisabledBoostWaiter(
    _Inout_ PVOID Parameter)
{
    PBOOST_PAIR Pair = Parameter;
    NTSTATUS Status;

    Pair->DisabledStartPriority = QueryCurrentPriority(&Status);
    Pair->DisabledStartStatus = Status;
    WaitForSingleObject(Pair->Event, INFINITE);

    Pair->DisabledPriority = QueryCurrentPriority(&Status);
    Pair->DisabledStatus = Status;
    InterlockedIncrement(&Pair->Done);
    return 0;
}

static
BOOL
RunProcessBoostCase(
    _In_ BOOL DisableBoost,
    _Out_ PLONG StartPriority,
    _Out_ PLONG Priority,
    _Out_ PBOOL SetSucceeded)
{
    BOOST_CASE BoostCase;
    HANDLE Thread = NULL;
    DWORD WaitResult = WAIT_TIMEOUT;
    BOOL Blocked;
    BOOL Result = FALSE;

    ZeroMemory(&BoostCase, sizeof(BoostCase));
    *StartPriority = 0;
    *Priority = 0;
    *SetSucceeded = FALSE;

    BoostCase.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (BoostCase.Event == NULL)
        return FALSE;

    Thread = CreateThread(NULL, 0, BoostWaiter, &BoostCase, 0, &BoostCase.ThreadId);
    if (Thread != NULL)
    {
        Blocked = WaitForThreadWaitState(BoostCase.ThreadId, NULL, UserRequest, BOOST_WAIT_STATE_MS);
        if (!Blocked)
        {
            trace("process boost waiter %lu did not block (state %lu, wait reason %lu)\n",
                  BoostCase.ThreadId, LastThreadState, LastWaitReason);
        }
        else
        {
            *SetSucceeded = SetProcessPriorityBoost(GetCurrentProcess(), DisableBoost);
            if (SetEvent(BoostCase.Event))
                WaitResult = WaitForSingleObject(Thread, BOOST_THREAD_WAIT_MS);

            if ((WaitResult == WAIT_OBJECT_0) &&
                (BoostCase.Done == 1) &&
                NT_SUCCESS(BoostCase.StartStatus) &&
                NT_SUCCESS(BoostCase.Status) &&
                *SetSucceeded)
            {
                *StartPriority = BoostCase.StartPriority;
                *Priority = BoostCase.Priority;
                Result = TRUE;
            }
        }

        if (WaitResult != WAIT_OBJECT_0)
            TerminateThread(Thread, 0);
        WaitForSingleObject(Thread, 1000);
        CloseHandle(Thread);
    }

    CloseHandle(BoostCase.Event);
    return Result;
}

static
BOOL
RunThreadBoostPair(
    _Out_ PLONG EnabledStartPriority,
    _Out_ PLONG EnabledPriority,
    _Out_ PLONG DisabledStartPriority,
    _Out_ PLONG DisabledPriority,
    _Out_ PBOOL SetSucceeded)
{
    BOOST_PAIR Pair;
    HANDLE EnabledThread = NULL;
    HANDLE DisabledThread = NULL;
    DWORD EnabledWait = WAIT_TIMEOUT;
    DWORD DisabledWait = WAIT_TIMEOUT;
    BOOL EnabledBlocked;
    BOOL DisabledBlocked;
    BOOL Result = FALSE;

    ZeroMemory(&Pair, sizeof(Pair));
    *EnabledStartPriority = 0;
    *EnabledPriority = 0;
    *DisabledStartPriority = 0;
    *DisabledPriority = 0;
    *SetSucceeded = FALSE;

    Pair.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Pair.Event == NULL)
        return FALSE;

    EnabledThread = CreateThread(NULL, 0, EnabledBoostWaiter, &Pair, CREATE_SUSPENDED, &Pair.EnabledThreadId);
    DisabledThread = CreateThread(NULL, 0, DisabledBoostWaiter, &Pair, CREATE_SUSPENDED, &Pair.DisabledThreadId);
    if ((EnabledThread != NULL) && (DisabledThread != NULL))
    {
        *SetSucceeded = SetThreadPriorityBoost(EnabledThread, FALSE) &&
                        SetThreadPriorityBoost(DisabledThread, TRUE);
        ResumeThread(EnabledThread);
        ResumeThread(DisabledThread);

        EnabledBlocked = WaitForThreadWaitState(Pair.EnabledThreadId, NULL, UserRequest, BOOST_WAIT_STATE_MS);
        DisabledBlocked = WaitForThreadWaitState(Pair.DisabledThreadId, NULL, UserRequest, BOOST_WAIT_STATE_MS);
        if (!EnabledBlocked || !DisabledBlocked)
        {
            trace("thread boost waiters did not block: enabled %lu %d (state %lu, reason %lu), disabled %lu %d\n",
                  Pair.EnabledThreadId, EnabledBlocked, LastThreadState, LastWaitReason,
                  Pair.DisabledThreadId, DisabledBlocked);
        }
        else
        {
            if (SetEvent(Pair.Event))
            {
                EnabledWait = WaitForSingleObject(EnabledThread, BOOST_THREAD_WAIT_MS);
                DisabledWait = WaitForSingleObject(DisabledThread, BOOST_THREAD_WAIT_MS);
            }

            if ((EnabledWait == WAIT_OBJECT_0) &&
                (DisabledWait == WAIT_OBJECT_0) &&
                (Pair.Done == 2) &&
                NT_SUCCESS(Pair.EnabledStartStatus) &&
                NT_SUCCESS(Pair.EnabledStatus) &&
                NT_SUCCESS(Pair.DisabledStartStatus) &&
                NT_SUCCESS(Pair.DisabledStatus) &&
                *SetSucceeded)
            {
                *EnabledStartPriority = Pair.EnabledStartPriority;
                *EnabledPriority = Pair.EnabledPriority;
                *DisabledStartPriority = Pair.DisabledStartPriority;
                *DisabledPriority = Pair.DisabledPriority;
                Result = TRUE;
            }
        }
    }

    if (EnabledThread != NULL)
    {
        if (EnabledWait != WAIT_OBJECT_0)
            TerminateThread(EnabledThread, 0);
        WaitForSingleObject(EnabledThread, 1000);
        CloseHandle(EnabledThread);
    }
    if (DisabledThread != NULL)
    {
        if (DisabledWait != WAIT_OBJECT_0)
            TerminateThread(DisabledThread, 0);
        WaitForSingleObject(DisabledThread, 1000);
        CloseHandle(DisabledThread);
    }

    CloseHandle(Pair.Event);
    return Result;
}

static
void
TestProcessRoundTrips(
    _Out_ PBOOL OriginalDisableBoost)
{
    BOOL DisableBoost = FALSE;
    BOOL Success;

    *OriginalDisableBoost = FALSE;
    Success = GetProcessPriorityBoost(GetCurrentProcess(), OriginalDisableBoost);
    ok(Success, "GetProcessPriorityBoost failed with %lu\n", GetLastError());
    if (!Success)
        return;
    trace("process initial disable=%d\n", *OriginalDisableBoost);
    ok(*OriginalDisableBoost == FALSE,
       "process initial disable=%d, expected normal boosting\n", *OriginalDisableBoost);

    Success = SetProcessPriorityBoost(GetCurrentProcess(), TRUE);
    ok(Success, "SetProcessPriorityBoost(TRUE) failed with %lu\n", GetLastError());
    Success = GetProcessPriorityBoost(GetCurrentProcess(), &DisableBoost);
    ok(Success && DisableBoost == TRUE,
       "process TRUE round trip: success %d disable %d\n", Success, DisableBoost);
    trace("process TRUE round trip: success %d disable %d\n", Success, DisableBoost);

    DisableBoost = TRUE;
    Success = SetProcessPriorityBoost(GetCurrentProcess(), FALSE);
    ok(Success, "SetProcessPriorityBoost(FALSE) failed with %lu\n", GetLastError());
    Success = GetProcessPriorityBoost(GetCurrentProcess(), &DisableBoost);
    ok(Success && DisableBoost == FALSE,
       "process FALSE round trip: success %d disable %d\n", Success, DisableBoost);
    trace("process FALSE round trip: success %d disable %d\n", Success, DisableBoost);
}

static
void
TestThreadRoundTrips(void)
{
    HANDLE Thread;
    BOOL DisableBoost = FALSE;
    BOOL OriginalDisableBoost = FALSE;
    BOOL Success;

    Thread = CreateThread(NULL, 0, RoundtripThread, NULL, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread == NULL)
        return;

    Success = GetThreadPriorityBoost(Thread, &OriginalDisableBoost);
    ok(Success, "GetThreadPriorityBoost failed with %lu\n", GetLastError());
    if (Success)
    {
        trace("thread initial disable=%d\n", OriginalDisableBoost);
        ok(OriginalDisableBoost == FALSE,
           "thread initial disable=%d, expected normal boosting\n", OriginalDisableBoost);

        Success = SetThreadPriorityBoost(Thread, TRUE);
        ok(Success, "SetThreadPriorityBoost(TRUE) failed with %lu\n", GetLastError());
        Success = GetThreadPriorityBoost(Thread, &DisableBoost);
        ok(Success && DisableBoost == TRUE,
           "thread TRUE round trip: success %d disable %d\n", Success, DisableBoost);
        trace("thread TRUE round trip: success %d disable %d\n", Success, DisableBoost);

        DisableBoost = TRUE;
        Success = SetThreadPriorityBoost(Thread, FALSE);
        ok(Success, "SetThreadPriorityBoost(FALSE) failed with %lu\n", GetLastError());
        Success = GetThreadPriorityBoost(Thread, &DisableBoost);
        ok(Success && DisableBoost == FALSE,
           "thread FALSE round trip: success %d disable %d\n", Success, DisableBoost);
        trace("thread FALSE round trip: success %d disable %d\n", Success, DisableBoost);
    }

    TerminateThread(Thread, 0);
    WaitForSingleObject(Thread, 1000);
    CloseHandle(Thread);
}

static
void
TestNativeNonzero(void)
{
    ULONG Value;
    ULONG Query = 0;
    NTSTATUS Status;

    Value = 2;
    Status = NtSetInformationProcess(GetCurrentProcess(),
                                     ProcessPriorityBoost,
                                     &Value,
                                     sizeof(Value));
    ok(NT_SUCCESS(Status), "NtSetInformationProcess(ProcessPriorityBoost, 2) returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = NtQueryInformationProcess(GetCurrentProcess(),
                                           ProcessPriorityBoost,
                                           &Query,
                                           sizeof(Query),
                                           NULL);
        ok(NT_SUCCESS(Status) && Query == 1,
           "process nonzero query: status 0x%08lx value %lu\n", Status, Query);
        trace("process nonzero query: status 0x%08lx value %lu\n", Status, Query);
    }

    Value = 2;
    Status = NtSetInformationThread(GetCurrentThread(),
                                    ThreadPriorityBoost,
                                    &Value,
                                    sizeof(Value));
    ok(NT_SUCCESS(Status), "NtSetInformationThread(ThreadPriorityBoost, 2) returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Query = 0;
        Status = NtQueryInformationThread(GetCurrentThread(),
                                          ThreadPriorityBoost,
                                          &Query,
                                          sizeof(Query),
                                          NULL);
        ok(NT_SUCCESS(Status) && Query == 1,
           "thread nonzero query: status 0x%08lx value %lu\n", Status, Query);
        trace("thread nonzero query: status 0x%08lx value %lu\n", Status, Query);
    }

    Value = 0;
    NtSetInformationProcess(GetCurrentProcess(),
                            ProcessPriorityBoost,
                            &Value,
                            sizeof(Value));
    NtSetInformationThread(GetCurrentThread(),
                           ThreadPriorityBoost,
                           &Value,
                           sizeof(Value));
}

static
void
TestProcessScheduler(void)
{
    LONG StartPriority = 0;
    LONG Priority = 0;
    BOOL SetSucceeded;
    BOOL Success;
    ULONG EnabledRuns = 0;
    ULONG EnabledBoosts = 0;
    ULONG DisabledRuns = 0;
    ULONG DisabledBoosts = 0;
    ULONG ReenabledRuns = 0;
    ULONG ReenabledBoosts = 0;
    ULONG Index;

    for (Index = 0; Index < BOOST_ITERATIONS; Index++)
    {
        Success = RunProcessBoostCase(FALSE, &StartPriority, &Priority, &SetSucceeded);
        if (Success)
        {
            EnabledRuns++;
            if (Priority > StartPriority)
                EnabledBoosts++;
        }
        trace("process enabled %lu: success %d set %d priority %ld start %ld\n",
              Index, Success, SetSucceeded, Priority, StartPriority);
    }

    for (Index = 0; Index < BOOST_ITERATIONS; Index++)
    {
        Success = RunProcessBoostCase(TRUE, &StartPriority, &Priority, &SetSucceeded);
        if (Success)
        {
            DisabledRuns++;
            if (Priority > StartPriority)
                DisabledBoosts++;
        }
        trace("process disabled %lu: success %d set %d priority %ld start %ld\n",
              Index, Success, SetSucceeded, Priority, StartPriority);
    }

    for (Index = 0; Index < BOOST_ITERATIONS; Index++)
    {
        Success = RunProcessBoostCase(FALSE, &StartPriority, &Priority, &SetSucceeded);
        if (Success)
        {
            ReenabledRuns++;
            if (Priority > StartPriority)
                ReenabledBoosts++;
        }
        trace("process reenabled %lu: success %d set %d priority %ld start %ld\n",
              Index, Success, SetSucceeded, Priority, StartPriority);
    }

    ok(EnabledRuns == BOOST_ITERATIONS && EnabledBoosts == BOOST_ITERATIONS,
       "process-enabled wait boost: %lu boosted of %lu runs\n", EnabledBoosts, EnabledRuns);
    ok(DisabledRuns == BOOST_ITERATIONS && DisabledBoosts == 0,
       "process-disabled wait boost: %lu boosted of %lu runs\n", DisabledBoosts, DisabledRuns);
    ok(ReenabledRuns == BOOST_ITERATIONS && ReenabledBoosts == BOOST_ITERATIONS,
       "process-reenabled wait boost: %lu boosted of %lu runs\n", ReenabledBoosts, ReenabledRuns);
}

static
void
TestThreadScheduler(void)
{
    LONG EnabledStartPriority = 0;
    LONG EnabledPriority = 0;
    LONG DisabledStartPriority = 0;
    LONG DisabledPriority = 0;
    BOOL SetSucceeded;
    BOOL Success;
    ULONG Runs = 0;
    ULONG EnabledBoosts = 0;
    ULONG DisabledBoosts = 0;
    ULONG Index;

    ok(SetProcessPriorityBoost(GetCurrentProcess(), FALSE),
       "SetProcessPriorityBoost(FALSE) before the thread pair failed with %lu\n", GetLastError());

    for (Index = 0; Index < BOOST_ITERATIONS; Index++)
    {
        Success = RunThreadBoostPair(&EnabledStartPriority,
                                     &EnabledPriority,
                                     &DisabledStartPriority,
                                     &DisabledPriority,
                                     &SetSucceeded);
        if (Success)
        {
            Runs++;
            if (EnabledPriority > EnabledStartPriority)
                EnabledBoosts++;
            if (DisabledPriority > DisabledStartPriority)
                DisabledBoosts++;
        }
        trace("thread pair %lu: success %d set %d enabled %ld/%ld disabled %ld/%ld\n",
              Index, Success, SetSucceeded,
              EnabledPriority, EnabledStartPriority,
              DisabledPriority, DisabledStartPriority);
    }

    ok(Runs == BOOST_ITERATIONS && EnabledBoosts == BOOST_ITERATIONS,
       "thread-enabled control wait boost: %lu boosted of %lu runs\n", EnabledBoosts, Runs);
    ok(Runs == BOOST_ITERATIONS && DisabledBoosts == 0,
       "thread-disabled wait boost: %lu boosted of %lu runs\n", DisabledBoosts, Runs);
}

START_TEST(PriorityBoost)
{
    BOOL OriginalDisableBoost = FALSE;

    TestProcessRoundTrips(&OriginalDisableBoost);
    TestThreadRoundTrips();
    TestNativeNonzero();
    TestProcessScheduler();
    TestThreadScheduler();
    SetProcessPriorityBoost(GetCurrentProcess(), OriginalDisableBoost);
}
