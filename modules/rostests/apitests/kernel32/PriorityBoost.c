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
    if (WaitForSingleObject(BoostCase->Event, 3 * BOOST_WAIT_STATE_MS) != WAIT_OBJECT_0)
        return 1;

    BoostCase->Priority = QueryCurrentPriority(&Status);
    BoostCase->Status = Status;
    InterlockedIncrement(&BoostCase->Done);
    return 0;
}

static
BOOL
WaitForBoostWaiter(
    _In_ DWORD ThreadId)
{
    if (WaitForThreadWaitState(ThreadId, NULL, UserRequest, BOOST_WAIT_STATE_MS))
        return TRUE;

    trace("waiter %lu did not block (state %lu, reason %lu)\n",
          ThreadId, LastThreadState, LastWaitReason);
    return FALSE;
}

static
BOOL
JoinBoostWaiter(
    _In_ HANDLE Thread,
    _In_ const BOOST_CASE *BoostCase)
{
    DWORD WaitResult;

    if (!Thread)
        return FALSE;

    WaitResult = WaitForSingleObject(Thread, BOOST_THREAD_WAIT_MS);
    if (WaitResult != WAIT_OBJECT_0)
    {
        if (WaitForSingleObject(Thread, INFINITE) != WAIT_OBJECT_0)
        {
            ok(FALSE, "Cannot join waiter, error %lu\n", GetLastError());
            ExitProcess(1);
        }
    }
    CloseHandle(Thread);
    return WaitResult == WAIT_OBJECT_0 && BoostCase->Done == 1 &&
           NT_SUCCESS(BoostCase->StartStatus) && NT_SUCCESS(BoostCase->Status);
}

static
BOOL
RunProcessBoostCase(
    _In_ BOOL DisableBoost,
    _Out_ PLONG StartPriority,
    _Out_ PLONG Priority,
    _Out_ PBOOL SetSucceeded)
{
    BOOST_CASE BoostCase = {0};
    HANDLE Thread;
    BOOL Signaled;
    BOOL Completed;

    *StartPriority = 0;
    *Priority = 0;
    *SetSucceeded = FALSE;
    BoostCase.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!BoostCase.Event)
        return FALSE;

    Thread = CreateThread(NULL, 0, BoostWaiter, &BoostCase, 0, &BoostCase.ThreadId);
    if (Thread && WaitForBoostWaiter(BoostCase.ThreadId))
        *SetSucceeded = SetProcessPriorityBoost(GetCurrentProcess(), DisableBoost);

    Signaled = SetEvent(BoostCase.Event);
    Completed = JoinBoostWaiter(Thread, &BoostCase);
    CloseHandle(BoostCase.Event);
    *StartPriority = BoostCase.StartPriority;
    *Priority = BoostCase.Priority;
    return Signaled && Completed && *SetSucceeded;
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
    BOOST_CASE Enabled = {0};
    BOOST_CASE Disabled = {0};
    HANDLE EnabledThread;
    HANDLE DisabledThread;
    BOOL Signaled;
    BOOL EnabledCompleted;
    BOOL DisabledCompleted;

    *EnabledStartPriority = 0;
    *EnabledPriority = 0;
    *DisabledStartPriority = 0;
    *DisabledPriority = 0;
    *SetSucceeded = FALSE;

    Enabled.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Enabled.Event)
        return FALSE;
    Disabled.Event = Enabled.Event;
    EnabledThread = CreateThread(NULL, 0, BoostWaiter, &Enabled, 0, &Enabled.ThreadId);
    DisabledThread = CreateThread(NULL, 0, BoostWaiter, &Disabled, 0, &Disabled.ThreadId);
    if (EnabledThread && DisabledThread &&
        WaitForBoostWaiter(Enabled.ThreadId) && WaitForBoostWaiter(Disabled.ThreadId))
    {
        *SetSucceeded = SetThreadPriorityBoost(EnabledThread, FALSE) &&
                        SetThreadPriorityBoost(DisabledThread, TRUE);
    }

    Signaled = SetEvent(Enabled.Event);
    EnabledCompleted = JoinBoostWaiter(EnabledThread, &Enabled);
    DisabledCompleted = JoinBoostWaiter(DisabledThread, &Disabled);
    CloseHandle(Enabled.Event);
    *EnabledStartPriority = Enabled.StartPriority;
    *EnabledPriority = Enabled.Priority;
    *DisabledStartPriority = Disabled.StartPriority;
    *DisabledPriority = Disabled.Priority;
    return Signaled && EnabledCompleted && DisabledCompleted && *SetSucceeded;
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

    if (ResumeThread(Thread) == (DWORD)-1)
    {
        ok(FALSE, "ResumeThread failed with %lu\n", GetLastError());
        TerminateThread(Thread, 1);
    }
    ok(WaitForSingleObject(Thread, BOOST_THREAD_WAIT_MS) == WAIT_OBJECT_0,
       "Roundtrip thread did not exit\n");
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
