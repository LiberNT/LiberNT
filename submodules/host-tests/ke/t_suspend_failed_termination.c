/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise suspension during allocation and queueing of an exit APC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include "../hostwdk/include/hostcheck.h"

#define NTAPI
#define FORCEINLINE static inline
#define _In_
#define _Inout_
#define _Out_opt_
#define CT_TERMINATED_BIT 1u
#define PAGED_CODE() ((void)0)
#define ASSERT(e) do { if (!(e)) abort(); } while (0)
#define APC_LEVEL 1
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES (-2)
#define STATUS_THREAD_IS_TERMINATING (-3)
#define NT_SUCCESS(s) ((s) >= 0)
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(e) else
#define _SEH2_GetExceptionCode() (-99)
#define _SEH2_END (void)0
#define KernelMode 0
#define NonPagedPool 0
#define TAG_PS_APC 0
#define TRUE 1
#define FALSE 0

typedef unsigned char UCHAR;
typedef unsigned ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID;
typedef int NTSTATUS, BOOLEAN, LONG, *PLONG;
typedef struct { int Unused; } KAPC, *PKAPC;
enum { Terminated = 99 };
typedef struct { UCHAR SuspendCount, FreezeCount; int State; } KTHREAD, *PKTHREAD;
typedef struct
{
    KTHREAD Tcb;
    union { _Atomic LONG CrossThreadFlags; _Atomic LONG Terminated; };
    int RundownProtect;
    pthread_mutex_t ThreadLock;
} ETHREAD, *PETHREAD;
typedef struct { int OldIrql; } KLOCK_QUEUE_HANDLE;

unsigned int HostChecks, HostCheckFailures;

enum Step { Initial, Suspending, TerminationPaused, FinishTermination };
static ETHREAD Thread, Self;
static pthread_mutex_t Gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t HostApcMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Progress = PTHREAD_COND_INITIALIZER;
static enum Step Current;
static BOOLEAN FailAllocation;
static atomic_int ApcQueued;
static BOOLEAN ReleasedBeforeQueue;

static void Advance(enum Step Next)
{
    pthread_mutex_lock(&Gate);
    if (Current < Next)
        Current = Next;
    pthread_cond_broadcast(&Progress);
    pthread_mutex_unlock(&Gate);
}

static void Reach(enum Step Expected)
{
    pthread_mutex_lock(&Gate);
    while (Current < Expected)
        pthread_cond_wait(&Progress, &Gate);
    pthread_mutex_unlock(&Gate);
}

#define ReadAcquire(p) atomic_load_explicit((_Atomic LONG *)(p), memory_order_acquire)
#define KeGetCurrentIrql() 0
#define KeEnterCriticalRegion() ((void)0)
#define KeLeaveCriticalRegion() ((void)0)
#define ExAcquirePushLockExclusive(p) pthread_mutex_lock(p)
#define ExReleasePushLockExclusive(p) pthread_mutex_unlock(p)
#define ExReleasePushLockShared(p) pthread_mutex_unlock(p)
static inline void ExAcquirePushLockShared(pthread_mutex_t *Lock)
{
    /* The concurrent suspend has reached the lock held by the queuing thread. */
    Advance(FinishTermination);
    pthread_mutex_lock(Lock);
}

static PETHREAD PsGetCurrentThread(void) { return &Self; }
static int ExAcquireRundownProtection(int *p) { ++*p; return TRUE; }
static void ExReleaseRundownProtection(int *p) { --*p; }
static void PspExitThread(NTSTATUS Status) { (void)Status; abort(); }
#define PspSetCrossThreadFlag(t, mask) atomic_fetch_or(&(t)->CrossThreadFlags, mask)
#define PspClearCrossThreadFlag(t, mask) atomic_fetch_and(&(t)->CrossThreadFlags, ~(mask))

static PVOID ExAllocatePoolWithTag(int Policy, unsigned Size, int Tag)
{
    static KAPC Apc;

    (void)Policy;
    (void)Size;
    (void)Tag;
    if (!FailAllocation)
        return &Apc;
    Advance(TerminationPaused);
    Reach(FinishTermination);
    return NULL;
}
#define KeInitializeApc(...) ((void)0)
#define KeAlertThread(...) ((void)0)
#define IoCancelThreadOpens(...) ((void)0)
#define ExFreePoolWithTag(...) ((void)0)
static BOOLEAN KeInsertQueueApc(PKAPC Apc, PVOID Arg1, PVOID Arg2, int Increment)
{
    (void)Apc;
    (void)Arg1;
    (void)Arg2;
    (void)Increment;
    Advance(TerminationPaused);
    Reach(FinishTermination);
    atomic_store(&ApcQueued, TRUE);
    return TRUE;
}

#define KiAcquireApcLockRaiseToSynch(t, l) do { (l)->OldIrql = 0; pthread_mutex_lock(&HostApcMutex); } while (0)
#define KiReleaseApcLockFromSynchLevel(l) pthread_mutex_unlock(&HostApcMutex)
#define KiExitDispatcher(i) ((void)(i))
static void KiReleaseThreadSuspension(PKTHREAD Tcb)
{
    ASSERT(Tcb == &Thread.Tcb);
    if (!atomic_load(&ApcQueued))
        ReleasedBeforeQueue = TRUE;
}

static ULONG KeSuspendThread(PKTHREAD Tcb)
{
    ULONG Previous;

    Advance(Suspending);
    Reach(TerminationPaused);
    pthread_mutex_lock(&HostApcMutex);
    Previous = Tcb->SuspendCount++;
    pthread_mutex_unlock(&HostApcMutex);
    return Previous;
}

#include "exit_force_resume.h"
#include "exit_committed.h"
#include "exit_suspend.h"
#include "exit_terminate.h"

static void *TerminateWorker(void *Context)
{
    NTSTATUS *Result = Context;

    Reach(Suspending);
    *Result = PspTerminateThreadByPointer(&Thread, STATUS_SUCCESS, FALSE);
    return NULL;
}

static void TestSuspend(BOOLEAN Fail)
{
    pthread_t Worker;
    NTSTATUS SuspendStatus, TerminateStatus;
    ULONG Previous = 77;

    Current = Initial;
    FailAllocation = Fail;
    ReleasedBeforeQueue = FALSE;
    atomic_store(&Thread.CrossThreadFlags, 0);
    atomic_store(&ApcQueued, FALSE);
    Thread.Tcb.SuspendCount = 2;
    Thread.Tcb.FreezeCount = 1;

    if (pthread_create(&Worker, NULL, TerminateWorker, &TerminateStatus) != 0)
    {
        HOST_CHECK_MSG(FALSE, "failed to start termination worker");
        return;
    }
    SuspendStatus = PsSuspendThread(&Thread, &Previous);
    Advance(FinishTermination);
    if (pthread_join(Worker, NULL) != 0)
        abort();

    HOST_CHECK(!ReleasedBeforeQueue && Thread.RundownProtect == 0);
    if (Fail)
    {
        HOST_CHECK(TerminateStatus == STATUS_INSUFFICIENT_RESOURCES && !Thread.Terminated);
        HOST_CHECK(SuspendStatus == STATUS_SUCCESS && Previous == 2);
        HOST_CHECK(Thread.Tcb.SuspendCount == 3 && Thread.Tcb.FreezeCount == 1);
    }
    else
    {
        HOST_CHECK(TerminateStatus == STATUS_SUCCESS && Thread.Terminated && atomic_load(&ApcQueued));
        HOST_CHECK(SuspendStatus == STATUS_THREAD_IS_TERMINATING && Previous == 77);
        HOST_CHECK(Thread.Tcb.SuspendCount == 0 && Thread.Tcb.FreezeCount == 0);
    }
}

int main(void)
{
    if (pthread_mutex_init(&Thread.ThreadLock, NULL) != 0)
        return 2;
    TestSuspend(TRUE);
    TestSuspend(FALSE);
    pthread_mutex_destroy(&Thread.ThreadLock);
    return HOST_CHECK_DONE();
}
