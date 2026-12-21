/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display driver semaphores: shared acquisition without waiting and the shared-ownership query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/eng/engmem.c"
#include <hostrt.h>

#define PRCB_CURRENT_THREAD 0x188

static KTHREAD Threads[2];
static LONG CriticalRegions[2];

static ULONG CurrentIndex(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();

    HOST_CHECK_MSG(Thread == &Threads[0] || Thread == &Threads[1], "the test runs on a thread it did not set");
    return Thread == &Threads[1] ? 1 : 0;
}

static VOID RunAs(ULONG Index)
{
    __writegsqword(PRCB_CURRENT_THREAD, (ULONG64)(ULONG_PTR)&Threads[Index]);
}

VOID KeEnterCriticalRegion(VOID)
{
    CriticalRegions[CurrentIndex()]++;
}

VOID KeLeaveCriticalRegion(VOID)
{
    ULONG Index = CurrentIndex();

    HOST_CHECK_MSG(CriticalRegions[Index] > 0, "thread %lu leaves a critical region it did not enter", Index);
    CriticalRegions[Index]--;
}

static VOID TestFreeSemaphore(VOID)
{
    HSEMAPHORE Semaphore;

    RunAs(0);
    Semaphore = EngCreateSemaphore();
    HOST_CHECK(Semaphore != NULL);

    HOST_CHECK(!EngIsSemaphoreSharedByCurrentThread(Semaphore));
    HOST_CHECK(EngAcquireSemaphoreSharedNoWait(Semaphore));
    HOST_CHECK(CriticalRegions[0] == 1);
    HOST_CHECK(EngIsSemaphoreSharedByCurrentThread(Semaphore));
    HOST_CHECK(!EngIsSemaphoreOwnedByCurrentThread(Semaphore));
    HOST_CHECK(EngIsSemaphoreOwned(Semaphore));

    HOST_CHECK(EngAcquireSemaphoreSharedNoWait(Semaphore));
    HOST_CHECK(CriticalRegions[0] == 2);
    EngReleaseSemaphore(Semaphore);
    HOST_CHECK(EngIsSemaphoreSharedByCurrentThread(Semaphore));
    EngReleaseSemaphore(Semaphore);
    HOST_CHECK(CriticalRegions[0] == 0);
    HOST_CHECK(!EngIsSemaphoreSharedByCurrentThread(Semaphore));
    HOST_CHECK(!EngIsSemaphoreOwned(Semaphore));

    EngDeleteSemaphore(Semaphore);
}

static VOID TestExclusiveOwner(VOID)
{
    HSEMAPHORE Semaphore;

    RunAs(0);
    Semaphore = EngCreateSemaphore();
    HOST_CHECK(Semaphore != NULL);

    EngAcquireSemaphore(Semaphore);
    HOST_CHECK(CriticalRegions[0] == 1);
    HOST_CHECK(EngIsSemaphoreSharedByCurrentThread(Semaphore));

    HOST_CHECK(EngAcquireSemaphoreSharedNoWait(Semaphore));
    HOST_CHECK(CriticalRegions[0] == 2);
    HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(Semaphore));
    EngReleaseSemaphore(Semaphore);
    HOST_CHECK(EngIsSemaphoreOwnedByCurrentThread(Semaphore));

    RunAs(1);
    HOST_CHECK(!EngAcquireSemaphoreSharedNoWait(Semaphore));
    HOST_CHECK(CriticalRegions[1] == 0);
    HOST_CHECK(!EngIsSemaphoreOwnedByCurrentThread(Semaphore));

    RunAs(0);
    EngReleaseSemaphore(Semaphore);
    HOST_CHECK(CriticalRegions[0] == 0);
    HOST_CHECK(!EngIsSemaphoreSharedByCurrentThread(Semaphore));

    RunAs(1);
    HOST_CHECK(EngAcquireSemaphoreSharedNoWait(Semaphore));
    HOST_CHECK(CriticalRegions[1] == 1);
    HOST_CHECK(EngIsSemaphoreSharedByCurrentThread(Semaphore));
    EngReleaseSemaphore(Semaphore);
    HOST_CHECK(CriticalRegions[1] == 0);

    RunAs(0);
    EngDeleteSemaphore(Semaphore);
}

int main(void)
{
    TestFreeSemaphore();
    TestExclusiveOwner();
    return HOST_CHECK_DONE();
}
