/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the RTL_RESOURCE locks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum _ACTION
{
    ActionExit,
    ActionExclusive,
    ActionShared,
    ActionRelease,
    ActionToShared,
    ActionToExclusive
} ACTION;

typedef struct _WORKER
{
    HANDLE Thread;
    HANDLE Start;
    HANDLE Done;
    ACTION Action;
} WORKER;

static RTL_RESOURCE Resource;

static DWORD WINAPI WorkerThread(PVOID Parameter)
{
    WORKER *Worker = Parameter;

    for (;;)
    {
        WaitForSingleObject(Worker->Start, INFINITE);
        switch (Worker->Action)
        {
            case ActionExit: return 0;
            case ActionExclusive: RtlAcquireResourceExclusive(&Resource, TRUE); break;
            case ActionShared: RtlAcquireResourceShared(&Resource, TRUE); break;
            case ActionRelease: RtlReleaseResource(&Resource); break;
            case ActionToShared: RtlConvertExclusiveToShared(&Resource); break;
            case ActionToExclusive: RtlConvertSharedToExclusive(&Resource); break;
        }
        SetEvent(Worker->Done);
    }
}

static void Begin(WORKER *Worker, ACTION Action)
{
    Worker->Action = Action;
    SetEvent(Worker->Start);
}

static void Finish(WORKER *Worker)
{
    WaitForSingleObject(Worker->Done, INFINITE);
}

static void Run(WORKER *Worker, ACTION Action)
{
    Begin(Worker, Action);
    Finish(Worker);
}

/* The waiter counts change under the lock, so a waiter that is counted needs no further signal */
static void BeginWaiting(WORKER *Worker, ACTION Action)
{
    ULONG Before = *(volatile ULONG *)&Resource.SharedWaiters + *(volatile ULONG *)&Resource.ExclusiveWaiters;

    Begin(Worker, Action);
    while (*(volatile ULONG *)&Resource.SharedWaiters + *(volatile ULONG *)&Resource.ExclusiveWaiters == Before)
        YieldProcessor();
}

#define ok_state(Active, Shared, Exclusive, Owner) do { \
    RtlEnterCriticalSection(&Resource.Lock); \
    ok_long(Resource.NumberActive, Active); \
    ok_long(Resource.SharedWaiters, Shared); \
    ok_long(Resource.ExclusiveWaiters, Exclusive); \
    ok_ptr(Resource.OwningThread, Owner); \
    RtlLeaveCriticalSection(&Resource.Lock); \
} while (0)

static void Test_OneThread(void)
{
    HANDLE Me = UlongToHandle(GetCurrentThreadId());

    FillMemory(&Resource, sizeof(Resource), 0xcc);
    RtlInitializeResource(&Resource);
    ok_state(0, 0, 0, NULL);
    ok(Resource.SharedSemaphore != NULL, "No semaphore\n");
    ok(Resource.ExclusiveSemaphore != NULL, "No semaphore\n");
    ok_long(Resource.TimeoutBoost, 0);
    ok(Resource.DebugInfo != NULL && Resource.DebugInfo != (PVOID)(ULONG_PTR)0xccccccccccccccccULL,
       "DebugInfo %p\n", Resource.DebugInfo);
    ok_hex((ULONG)Resource.Lock.SpinCount & 0xff000000,
           RTL_CRITICAL_SECTION_FLAG_RESOURCE_TYPE | RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN);

    ok_int(RtlAcquireResourceShared(&Resource, FALSE), TRUE);
    ok_int(RtlAcquireResourceShared(&Resource, TRUE), TRUE);
    ok_state(2, 0, 0, NULL);
    ok_int(RtlAcquireResourceExclusive(&Resource, FALSE), FALSE);
    ok_state(2, 0, 0, NULL);
    RtlReleaseResource(&Resource);
    RtlReleaseResource(&Resource);
    ok_state(0, 0, 0, NULL);

    ok_int(RtlAcquireResourceExclusive(&Resource, FALSE), TRUE);
    ok_int(RtlAcquireResourceExclusive(&Resource, TRUE), TRUE);
    ok_int(RtlAcquireResourceShared(&Resource, FALSE), TRUE);
    ok_int(RtlAcquireResourceShared(&Resource, TRUE), TRUE);
    ok_state(-4, 0, 0, Me);
    RtlReleaseResource(&Resource);
    ok_state(-3, 0, 0, Me);
    RtlReleaseResource(&Resource);
    RtlReleaseResource(&Resource);
    ok_state(-1, 0, 0, Me);
    RtlConvertExclusiveToShared(&Resource);
    ok_state(1, 0, 0, NULL);
    RtlConvertSharedToExclusive(&Resource);
    ok_state(-1, 0, 0, Me);
    RtlReleaseResource(&Resource);
    ok_state(0, 0, 0, NULL);
    RtlConvertExclusiveToShared(&Resource);
    ok_state(1, 0, 0, NULL);
    RtlReleaseResource(&Resource);

    RtlDeleteResource(&Resource);
    ok_ptr(Resource.SharedSemaphore, NULL);
    ok_ptr(Resource.ExclusiveSemaphore, NULL);
    ok_ptr(Resource.DebugInfo, NULL);
    ok_long(Resource.NumberActive, 0);

    /* One conversion ends all nested exclusive ownership */
    RtlInitializeResource(&Resource);
    RtlAcquireResourceExclusive(&Resource, TRUE);
    RtlAcquireResourceExclusive(&Resource, TRUE);
    RtlConvertExclusiveToShared(&Resource);
    ok_state(1, 0, 0, NULL);
    RtlConvertExclusiveToShared(&Resource);
    ok_state(1, 0, 0, NULL);
    RtlDeleteResource(&Resource);
}

/* When shared and exclusive requests wait together, either can be next, so no case here depends on that order */
static BOOL Test_Waiters(WORKER *Workers)
{
    HANDLE Me = UlongToHandle(GetCurrentThreadId());
    HANDLE Ids[3];
    ULONG i;

    for (i = 0; i < 3; i++)
        Ids[i] = UlongToHandle(GetThreadId(Workers[i].Thread));

    RtlInitializeResource(&Resource);

    /* One release lets all shared waiters in */
    RtlAcquireResourceExclusive(&Resource, TRUE);
    BeginWaiting(&Workers[0], ActionShared);
    BeginWaiting(&Workers[1], ActionShared);
    ok_state(-1, 2, 0, Me);
    RtlReleaseResource(&Resource);
    Finish(&Workers[0]);
    Finish(&Workers[1]);
    ok_state(2, 0, 0, NULL);

    /* A waiting exclusive request does not stop a new shared one */
    BeginWaiting(&Workers[2], ActionExclusive);
    ok_state(2, 0, 1, NULL);
    ok_int(RtlAcquireResourceShared(&Resource, FALSE), TRUE);
    ok_int(RtlAcquireResourceShared(&Resource, TRUE), TRUE);
    ok_int(RtlAcquireResourceExclusive(&Resource, FALSE), FALSE);
    ok_state(4, 0, 1, NULL);
    for (i = 0; i < 4; i++)
        RtlReleaseResource(&Resource);
    Finish(&Workers[2]);
    ok_state(-1, 0, 0, Ids[2]);
    ok_int(RtlAcquireResourceShared(&Resource, FALSE), FALSE);
    ok_int(RtlAcquireResourceExclusive(&Resource, FALSE), FALSE);

    /* Any thread can release or convert */
    RtlReleaseResource(&Resource);
    ok_state(0, 0, 0, NULL);
    Run(&Workers[0], ActionExclusive);
    ok_state(-1, 0, 0, Ids[0]);
    Run(&Workers[1], ActionToShared);
    ok_state(1, 0, 0, NULL);
    Run(&Workers[2], ActionToExclusive);
    ok_state(-1, 0, 0, Ids[2]);
    Run(&Workers[0], ActionRelease);
    ok_state(0, 0, 0, NULL);

    /* A shared owner gives its share up while it waits to become the exclusive one */
    RtlAcquireResourceShared(&Resource, TRUE);
    Run(&Workers[0], ActionShared);
    BeginWaiting(&Workers[0], ActionToExclusive);
    ok_state(1, 0, 1, NULL);
    if (Resource.NumberActive != 1)
    {
        skip("The converting thread waits for its own share\n");
        return FALSE;
    }
    RtlReleaseResource(&Resource);
    Finish(&Workers[0]);
    ok_state(-1, 0, 0, Ids[0]);
    Run(&Workers[0], ActionRelease);

    /* A conversion to shared lets all shared waiters in */
    RtlAcquireResourceExclusive(&Resource, TRUE);
    BeginWaiting(&Workers[0], ActionShared);
    BeginWaiting(&Workers[1], ActionShared);
    RtlConvertExclusiveToShared(&Resource);
    Finish(&Workers[0]);
    Finish(&Workers[1]);
    ok_state(3, 0, 0, NULL);
    for (i = 0; i < 3; i++)
        RtlReleaseResource(&Resource);
    ok_state(0, 0, 0, NULL);

    RtlDeleteResource(&Resource);
    return TRUE;
}

START_TEST(RtlResource)
{
    WORKER Workers[3];
    ULONG i;

    Test_OneThread();

    for (i = 0; i < 3; i++)
    {
        Workers[i].Start = CreateEventW(NULL, FALSE, FALSE, NULL);
        Workers[i].Done = CreateEventW(NULL, FALSE, FALSE, NULL);
        Workers[i].Thread = CreateThread(NULL, 0, WorkerThread, &Workers[i], 0, NULL);
    }

    if (!Test_Waiters(Workers))
        return;

    for (i = 0; i < 3; i++)
    {
        Begin(&Workers[i], ActionExit);
        WaitForSingleObject(Workers[i].Thread, INFINITE);
        CloseHandle(Workers[i].Thread);
        CloseHandle(Workers[i].Start);
        CloseHandle(Workers[i].Done);
    }
}
