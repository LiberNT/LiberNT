/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ERESOURCE mutual exclusion and self-ownership answers under contention
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define STRESS_THREADS 4
#define STRESS_ITERATIONS 20000

typedef struct _RES_STRESS
{
    ERESOURCE Resource;
    KEVENT StartEvent;
    volatile LONG Exclusive;
    volatile LONG Readers;
    volatile LONG Violations;
    volatile LONG OwnershipErrors;
} RES_STRESS, *PRES_STRESS;

typedef struct _RES_STRESS_THREAD
{
    PRES_STRESS Stress;
    ULONG Index;
    ULONG Seed;
    NTSTATUS WaitStatus;
    ULONG ExclusiveGrants;
    ULONG SharedGrants;
    ULONG FailedTries;
    KAFFINITY ProcessorMask;
} RES_STRESS_THREAD, *PRES_STRESS_THREAD;

static
VOID
StressSpin(
    _In_ ULONG Seed)
{
    ULONG Count = 8 + (Seed & 31);

    while (Count-- != 0)
        YieldProcessor();
}

static
VOID
StressCheckNotOwner(
    _Inout_ PRES_STRESS Stress)
{
    if (ExIsResourceAcquiredExclusiveLite(&Stress->Resource))
        InterlockedIncrement(&Stress->OwnershipErrors);
    if (ExIsResourceAcquiredSharedLite(&Stress->Resource) != 0)
        InterlockedIncrement(&Stress->OwnershipErrors);
}

static
VOID
StressExclusiveSection(
    _Inout_ PRES_STRESS Stress,
    _In_ ULONG Seed)
{
    if (InterlockedIncrement(&Stress->Exclusive) != 1)
        InterlockedIncrement(&Stress->Violations);
    if (ReadAcquire(&Stress->Readers) != 0)
        InterlockedIncrement(&Stress->Violations);
    if (!ExIsResourceAcquiredExclusiveLite(&Stress->Resource))
        InterlockedIncrement(&Stress->OwnershipErrors);
    if (ExIsResourceAcquiredSharedLite(&Stress->Resource) != 1)
        InterlockedIncrement(&Stress->OwnershipErrors);

    if (!ExAcquireResourceExclusiveLite(&Stress->Resource, FALSE))
        InterlockedIncrement(&Stress->OwnershipErrors);
    else
    {
        if (ExIsResourceAcquiredSharedLite(&Stress->Resource) != 2)
            InterlockedIncrement(&Stress->OwnershipErrors);
        ExReleaseResourceLite(&Stress->Resource);
    }

    StressSpin(Seed);
    if (ReadAcquire(&Stress->Readers) != 0)
        InterlockedIncrement(&Stress->Violations);
    if (InterlockedDecrement(&Stress->Exclusive) != 0)
        InterlockedIncrement(&Stress->Violations);
}

static
VOID
StressSharedSection(
    _Inout_ PRES_STRESS Stress,
    _In_ ULONG Seed)
{
    InterlockedIncrement(&Stress->Readers);
    if (ReadAcquire(&Stress->Exclusive) != 0)
        InterlockedIncrement(&Stress->Violations);
    if (ExIsResourceAcquiredExclusiveLite(&Stress->Resource))
        InterlockedIncrement(&Stress->OwnershipErrors);
    if (ExIsResourceAcquiredSharedLite(&Stress->Resource) != 1)
        InterlockedIncrement(&Stress->OwnershipErrors);
    StressSpin(Seed);
    if (ReadAcquire(&Stress->Exclusive) != 0)
        InterlockedIncrement(&Stress->Violations);
    if (InterlockedDecrement(&Stress->Readers) < 0)
        InterlockedIncrement(&Stress->Violations);
}

static
VOID
NTAPI
StressThread(
    _In_ PVOID Context)
{
    PRES_STRESS_THREAD Thread = Context;
    PRES_STRESS Stress = Thread->Stress;
    KAFFINITY Previous = 0;
    BOOLEAN Pinned = FALSE;
    ULONG Seed = Thread->Seed;
    ULONG Iteration;

    Thread->WaitStatus = KeWaitForSingleObject(&Stress->StartEvent, Executive, KernelMode, FALSE, NULL);
    if (Thread->Index < KeQueryActiveProcessorCount(NULL))
    {
        Previous = KeSetSystemAffinityThreadEx((KAFFINITY)1 << Thread->Index);
        Pinned = TRUE;
    }
    Thread->ProcessorMask = (KAFFINITY)1 << KeGetCurrentProcessorNumber();

    KeEnterCriticalRegion();
    for (Iteration = 0; Iteration < STRESS_ITERATIONS; Iteration++)
    {
        Seed = Seed * 1103515245 + 12345;
        StressCheckNotOwner(Stress);

        switch ((Seed >> 16) % 6)
        {
            case 0:
                ExAcquireResourceExclusiveLite(&Stress->Resource, TRUE);
                StressExclusiveSection(Stress, Seed);
                ExReleaseResourceLite(&Stress->Resource);
                Thread->ExclusiveGrants++;
                break;

            case 1:
                if (!ExAcquireResourceExclusiveLite(&Stress->Resource, FALSE))
                {
                    Thread->FailedTries++;
                    break;
                }
                StressExclusiveSection(Stress, Seed);
                ExReleaseResourceLite(&Stress->Resource);
                Thread->ExclusiveGrants++;
                break;

            case 2:
                ExAcquireResourceSharedLite(&Stress->Resource, TRUE);
                StressSharedSection(Stress, Seed);
                ExReleaseResourceLite(&Stress->Resource);
                Thread->SharedGrants++;
                break;

            case 3:
                ExAcquireSharedStarveExclusive(&Stress->Resource, TRUE);
                StressSharedSection(Stress, Seed);
                ExReleaseResourceLite(&Stress->Resource);
                Thread->SharedGrants++;
                break;

            case 4:
                ExAcquireResourceExclusiveLite(&Stress->Resource, TRUE);
                StressExclusiveSection(Stress, Seed);
                InterlockedIncrement(&Stress->Exclusive);
                InterlockedIncrement(&Stress->Readers);
                if (InterlockedDecrement(&Stress->Exclusive) != 0)
                    InterlockedIncrement(&Stress->Violations);
                ExConvertExclusiveToSharedLite(&Stress->Resource);
                if (ExIsResourceAcquiredExclusiveLite(&Stress->Resource))
                    InterlockedIncrement(&Stress->OwnershipErrors);
                if (ExIsResourceAcquiredSharedLite(&Stress->Resource) != 1)
                    InterlockedIncrement(&Stress->OwnershipErrors);
                StressSpin(Seed);
                if (ReadAcquire(&Stress->Exclusive) != 0)
                    InterlockedIncrement(&Stress->Violations);
                if (InterlockedDecrement(&Stress->Readers) < 0)
                    InterlockedIncrement(&Stress->Violations);
                ExReleaseResourceLite(&Stress->Resource);
                Thread->ExclusiveGrants++;
                break;

            default:
                ExAcquireSharedWaitForExclusive(&Stress->Resource, TRUE);
                StressSharedSection(Stress, Seed);
                ExReleaseResourceLite(&Stress->Resource);
                Thread->SharedGrants++;
                break;
        }
    }
    StressCheckNotOwner(Stress);
    KeLeaveCriticalRegion();

    if (Pinned)
        KeRevertToUserAffinityThreadEx(Previous);
}

START_TEST(ExResourceStress)
{
    static RES_STRESS Stress;
    RES_STRESS_THREAD Threads[STRESS_THREADS];
    PKTHREAD Handles[STRESS_THREADS];
    KAFFINITY ProcessorMask = 0;
    ULONG ExclusiveGrants = 0;
    ULONG SharedGrants = 0;
    ULONG FailedTries = 0;
    NTSTATUS Status;
    ULONG i;

    RtlZeroMemory(&Stress, sizeof(Stress));
    RtlZeroMemory(Threads, sizeof(Threads));
    Status = ExInitializeResourceLite(&Stress.Resource);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    KeInitializeEvent(&Stress.StartEvent, NotificationEvent, FALSE);

    for (i = 0; i < STRESS_THREADS; i++)
    {
        Threads[i].Stress = &Stress;
        Threads[i].Index = i;
        Threads[i].Seed = 0x9e3779b9u * (i + 1);
        Handles[i] = KmtStartThread(StressThread, &Threads[i]);
        ok(Handles[i] != NULL, "thread %lu creation failed\n", i);
    }

    KeSetEvent(&Stress.StartEvent, IO_NO_INCREMENT, FALSE);
    for (i = 0; i < STRESS_THREADS; i++)
    {
        if (Handles[i])
            KmtFinishThread(Handles[i], NULL);
        ok_eq_hex(Threads[i].WaitStatus, STATUS_SUCCESS);
        ExclusiveGrants += Threads[i].ExclusiveGrants;
        SharedGrants += Threads[i].SharedGrants;
        FailedTries += Threads[i].FailedTries;
        ProcessorMask |= Threads[i].ProcessorMask;
    }

    ok_eq_long(Stress.Violations, 0L);
    ok_eq_long(Stress.OwnershipErrors, 0L);
    ok_eq_long(Stress.Exclusive, 0L);
    ok_eq_long(Stress.Readers, 0L);
    ok_eq_ulong(ExclusiveGrants + SharedGrants + FailedTries, (ULONG)(STRESS_THREADS * STRESS_ITERATIONS));
    ok_eq_int(Stress.Resource.ActiveCount, 0);
    ok_eq_ulong(Stress.Resource.ActiveEntries, 0UL);
    ok_eq_ulong(ExGetExclusiveWaiterCount(&Stress.Resource), 0UL);
    ok_eq_ulong(ExGetSharedWaiterCount(&Stress.Resource), 0UL);
    trace("resource stress: processors=%lu mask=%Ix exclusive=%lu shared=%lu failed tries=%lu contention=%lu\n",
          KeQueryActiveProcessorCount(NULL), ProcessorMask, ExclusiveGrants, SharedGrants, FailedTries,
          Stress.Resource.ContentionCount);

    Status = ExDeleteResourceLite(&Stress.Resource);
    ok_eq_hex(Status, STATUS_SUCCESS);
}
