/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Resource locks with shared and exclusive owners
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

static RTL_RESOURCE_DEBUG RtlpResourceDebugInfo;

static
BOOLEAN
RtlpOwnsResource(
    _In_ PRTL_RESOURCE Resource)
{
    return Resource->NumberActive < 0 && Resource->OwningThread == NtCurrentTeb()->ClientId.UniqueThread;
}

static
VOID
RtlpTakeResource(
    _Inout_ PRTL_RESOURCE Resource)
{
    ASSERT(Resource->NumberActive == 0);
    ASSERT(Resource->OwningThread == NULL);
    Resource->NumberActive = -1;
    Resource->OwningThread = NtCurrentTeb()->ClientId.UniqueThread;
}

static
VOID
RtlpWakeResourceWaiters(
    _In_ HANDLE Semaphore,
    _In_ ULONG Count)
{
    NTSTATUS Status;

    ASSERT(Count != 0);
    Status = NtReleaseSemaphore(Semaphore, Count, NULL);
    if (!NT_SUCCESS(Status))
        RtlRaiseStatus(Status);
}

static
VOID
RtlpWaitForResource(
    _In_ HANDLE Semaphore)
{
    NTSTATUS Status;

    Status = NtWaitForSingleObject(Semaphore, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        RtlRaiseStatus(Status);
}

/* The waker counts a waiter as an owner, so nobody can overtake it */
static
VOID
RtlpGrantFreeResource(
    _Inout_ PRTL_RESOURCE Resource)
{
    ULONG Waiters = Resource->SharedWaiters;

    ASSERT(Resource->NumberActive == 0);
    ASSERT(Resource->OwningThread == NULL);

    if (Waiters != 0)
    {
        Resource->SharedWaiters = 0;
        Resource->NumberActive = Waiters;
        RtlpWakeResourceWaiters(Resource->SharedSemaphore, Waiters);
    }
    else if (Resource->ExclusiveWaiters != 0)
    {
        --Resource->ExclusiveWaiters;
        Resource->NumberActive = -1;
        RtlpWakeResourceWaiters(Resource->ExclusiveSemaphore, 1);
    }
}

/* Called with the lock held, returns without it */
static
VOID
RtlpWaitForExclusiveResource(
    _Inout_ PRTL_RESOURCE Resource)
{
    ++Resource->ExclusiveWaiters;
    ASSERT(Resource->ExclusiveWaiters != 0);
    RtlLeaveCriticalSection(&Resource->Lock);

    RtlpWaitForResource(Resource->ExclusiveSemaphore);

    RtlEnterCriticalSection(&Resource->Lock);
    ASSERT(Resource->NumberActive == -1);
    ASSERT(Resource->OwningThread == NULL);
    Resource->OwningThread = NtCurrentTeb()->ClientId.UniqueThread;
    RtlLeaveCriticalSection(&Resource->Lock);
}

/*
 * @implemented
 */
VOID
NTAPI
RtlInitializeResource(
    _Out_ PRTL_RESOURCE Resource)
{
    NTSTATUS Status;

    Status = RtlInitializeCriticalSectionEx(&Resource->Lock,
                                            0,
                                            RTL_CRITICAL_SECTION_FLAG_RESOURCE_TYPE |
                                            RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
    if (!NT_SUCCESS(Status))
        RtlRaiseStatus(Status);

    Resource->SharedWaiters = 0;
    Resource->ExclusiveWaiters = 0;
    Resource->NumberActive = 0;
    Resource->OwningThread = NULL;
    Resource->TimeoutBoost = 0;
    Resource->DebugInfo = &RtlpResourceDebugInfo;

    Status = NtCreateSemaphore(&Resource->SharedSemaphore, SEMAPHORE_ALL_ACCESS, NULL, 0, MAXLONG);
    if (!NT_SUCCESS(Status))
    {
        RtlDeleteCriticalSection(&Resource->Lock);
        RtlRaiseStatus(Status);
    }

    Status = NtCreateSemaphore(&Resource->ExclusiveSemaphore, SEMAPHORE_ALL_ACCESS, NULL, 0, MAXLONG);
    if (!NT_SUCCESS(Status))
    {
        NtClose(Resource->SharedSemaphore);
        RtlDeleteCriticalSection(&Resource->Lock);
        RtlRaiseStatus(Status);
    }
}

/*
 * @implemented
 */
VOID
NTAPI
RtlDeleteResource(
    _Inout_ PRTL_RESOURCE Resource)
{
    RtlDeleteCriticalSection(&Resource->Lock);
    NtClose(Resource->SharedSemaphore);
    NtClose(Resource->ExclusiveSemaphore);

    Resource->SharedSemaphore = NULL;
    Resource->SharedWaiters = 0;
    Resource->ExclusiveSemaphore = NULL;
    Resource->ExclusiveWaiters = 0;
    Resource->NumberActive = 0;
    Resource->OwningThread = NULL;
    Resource->TimeoutBoost = 0;
    Resource->DebugInfo = NULL;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlAcquireResourceExclusive(
    _Inout_ PRTL_RESOURCE Resource,
    _In_ BOOLEAN Wait)
{
    BOOLEAN Acquired = TRUE;

    RtlEnterCriticalSection(&Resource->Lock);
    if (Resource->NumberActive == 0)
    {
        RtlpTakeResource(Resource);
    }
    else if (RtlpOwnsResource(Resource))
    {
        ASSERT(Resource->NumberActive > MINLONG);
        --Resource->NumberActive;
    }
    else if (Wait)
    {
        RtlpWaitForExclusiveResource(Resource);
        return TRUE;
    }
    else
    {
        Acquired = FALSE;
    }
    RtlLeaveCriticalSection(&Resource->Lock);
    return Acquired;
}

/*
 * @implemented
 */
BOOLEAN
NTAPI
RtlAcquireResourceShared(
    _Inout_ PRTL_RESOURCE Resource,
    _In_ BOOLEAN Wait)
{
    BOOLEAN Acquired = TRUE;

    RtlEnterCriticalSection(&Resource->Lock);
    if (Resource->NumberActive >= 0)
    {
        ASSERT(Resource->NumberActive < MAXLONG);
        ++Resource->NumberActive;
    }
    else if (RtlpOwnsResource(Resource))
    {
        ASSERT(Resource->NumberActive > MINLONG);
        --Resource->NumberActive;
    }
    else if (Wait)
    {
        ++Resource->SharedWaiters;
        ASSERT(Resource->SharedWaiters != 0);
        RtlLeaveCriticalSection(&Resource->Lock);
        RtlpWaitForResource(Resource->SharedSemaphore);
        return TRUE;
    }
    else
    {
        Acquired = FALSE;
    }
    RtlLeaveCriticalSection(&Resource->Lock);
    return Acquired;
}

/*
 * @implemented
 */
VOID
NTAPI
RtlReleaseResource(
    _Inout_ PRTL_RESOURCE Resource)
{
    RtlEnterCriticalSection(&Resource->Lock);
    if (Resource->NumberActive == 0)
    {
        DPRINT1("Resource %p is released without an owner\n", Resource);
    }
    else
    {
        if (Resource->NumberActive > 0)
            --Resource->NumberActive;
        else
            ++Resource->NumberActive;

        if (Resource->NumberActive == 0)
        {
            Resource->OwningThread = NULL;
            RtlpGrantFreeResource(Resource);
        }
    }
    RtlLeaveCriticalSection(&Resource->Lock);
}

/*
 * @implemented
 */
VOID
NTAPI
RtlConvertExclusiveToShared(
    _Inout_ PRTL_RESOURCE Resource)
{
    ULONG Waiters;

    RtlEnterCriticalSection(&Resource->Lock);
    Waiters = Resource->SharedWaiters;
    Resource->SharedWaiters = 0;
    Resource->OwningThread = NULL;
    Resource->NumberActive = Waiters + 1;
    ASSERT(Resource->NumberActive > 0);
    if (Waiters != 0)
        RtlpWakeResourceWaiters(Resource->SharedSemaphore, Waiters);
    RtlLeaveCriticalSection(&Resource->Lock);
}

/*
 * @implemented
 */
VOID
NTAPI
RtlConvertSharedToExclusive(
    _Inout_ PRTL_RESOURCE Resource)
{
    RtlEnterCriticalSection(&Resource->Lock);
    if (Resource->NumberActive > 1)
    {
        --Resource->NumberActive;
        RtlpWaitForExclusiveResource(Resource);
        return;
    }

    if (Resource->NumberActive >= 0)
    {
        Resource->NumberActive = 0;
        RtlpTakeResource(Resource);
    }
    RtlLeaveCriticalSection(&Resource->Lock);
}

/*
 * @implemented
 */
VOID
NTAPI
RtlDumpResource(
    _In_ PRTL_RESOURCE Resource)
{
    DbgPrint("Resource %p: active %ld, owner %p, shared waiters %lu, exclusive waiters %lu\n",
             Resource,
             Resource->NumberActive,
             Resource->OwningThread,
             Resource->SharedWaiters,
             Resource->ExclusiveWaiters);
}
