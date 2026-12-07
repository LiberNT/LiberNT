/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that Sleep(0) hands the processor to a lower-priority ready thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define YIELD_LIMIT 100000

static volatile LONG LowerRan;
static HANDLE StartedEvent;
static HANDLE WakeEvent;

static DWORD WINAPI
LowerThread(_In_ PVOID Parameter)
{
    if (Parameter != NULL)
        SignalObjectAndWait(StartedEvent, WakeEvent, INFINITE, FALSE);
    InterlockedExchange(&LowerRan, 1);
    return 0;
}

static ULONG
YieldUntil(_In_ HANDLE Event)
{
    ULONG Yields;

    for (Yields = 0; Yields < YIELD_LIMIT; ++Yields)
    {
        if (Event != NULL ? WaitForSingleObject(Event, 0) == WAIT_OBJECT_0 : ReadAcquire(&LowerRan) != 0)
            break;
        Sleep(0);
    }
    return Yields;
}

static VOID
TestSleepZero(_In_ DWORD_PTR Mask, _In_ BOOL Waits, _In_ PCSTR What)
{
    HANDLE Lower;
    ULONG Yields;

    InterlockedExchange(&LowerRan, 0);
    ResetEvent(StartedEvent);
    ResetEvent(WakeEvent);
    Lower = CreateThread(NULL, 0, LowerThread, Waits ? (PVOID)1 : NULL, CREATE_SUSPENDED, NULL);
    ok(Lower != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Lower)
        return;

    ok(SetThreadAffinityMask(Lower, Mask) != 0, "SetThreadAffinityMask failed with %lu\n", GetLastError());
    ok(SetThreadPriority(Lower, THREAD_PRIORITY_BELOW_NORMAL), "SetThreadPriority failed with %lu\n", GetLastError());
    ok(SetThreadPriorityBoost(Lower, TRUE), "SetThreadPriorityBoost failed with %lu\n", GetLastError());
    ResumeThread(Lower);

    if (Waits)
    {
        Yields = YieldUntil(StartedEvent);
        ok(Yields < YIELD_LIMIT, "A lower-priority thread did not start while this thread called Sleep(0) %u times\n", YIELD_LIMIT);
        ok(SetEvent(WakeEvent), "SetEvent failed with %lu\n", GetLastError());
    }

    /* Only this thread's yields give the lower-priority thread its processor */
    Yields = YieldUntil(NULL);
    trace("%s: %lu yields\n", What, Yields);
    ok(LowerRan == 1, "A lower-priority thread %s did not run while this thread called Sleep(0) %u times\n", What, YIELD_LIMIT);

    ok(WaitForSingleObject(Lower, 15000) == WAIT_OBJECT_0, "The lower-priority thread did not exit\n");
    CloseHandle(Lower);
}

START_TEST(SleepZeroPriority)
{
    DWORD_PTR ProcessMask, SystemMask, OldMask, Mask;
    int OldPriority;
    BOOL Success;

    Success = GetProcessAffinityMask(GetCurrentProcess(), &ProcessMask, &SystemMask);
    ok(Success, "GetProcessAffinityMask failed with %lu\n", GetLastError());
    if (!Success)
        return;

    Mask = ProcessMask & (0 - ProcessMask);
    OldMask = SetThreadAffinityMask(GetCurrentThread(), Mask);
    ok(OldMask != 0, "SetThreadAffinityMask failed with %lu\n", GetLastError());
    OldPriority = GetThreadPriority(GetCurrentThread());
    ok(SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL), "SetThreadPriority failed with %lu\n", GetLastError());

    StartedEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    WakeEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(StartedEvent != NULL && WakeEvent != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (StartedEvent != NULL && WakeEvent != NULL)
    {
        TestSleepZero(Mask, FALSE, "that was ready");
        TestSleepZero(Mask, TRUE, "that woke from a wait");
    }
    if (StartedEvent != NULL)
        CloseHandle(StartedEvent);
    if (WakeEvent != NULL)
        CloseHandle(WakeEvent);

    SetThreadPriority(GetCurrentThread(), OldPriority);
    if (OldMask != 0)
        SetThreadAffinityMask(GetCurrentThread(), OldMask);
}
