/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Events, fast mutexes and a clock for threads of the Linux subsystem that wait for each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostrt.h>
#include <pthread.h>
#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static ULONG Blocked;
static BOOLEAN HoldWoken; /* A thread that has waited for data goes on once this is cleared */

/* The runtime knows one thread only: it takes a lock that is held for a mistake, and counts in steps that another thread may cut */
VOID
KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    HOST_CHECK(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        sched_yield();
}

BOOLEAN
ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef)
{
    ULONG_PTR Count = __atomic_load_n(&RunRef->Count, __ATOMIC_ACQUIRE);

    while (!(Count & 1))
    {
        if (__atomic_compare_exchange_n(&RunRef->Count, &Count, Count + 2, FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return TRUE;
    }
    return FALSE;
}

VOID
ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef)
{
    HOST_CHECK(__atomic_fetch_sub(&RunRef->Count, 2, __ATOMIC_ACQ_REL) >= 2);
}

VOID
KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN Signaled)
{
    Event->Header.Type = (UCHAR)Type;
    Event->Header.SignalState = Signaled;
}

NTSTATUS
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    LONG64 Deadline = Timeout != NULL ? (LONG64)KeQueryInterruptTime() - Timeout->QuadPart : MAXLONGLONG;
    NTSTATUS Status = STATUS_SUCCESS;
    PKEVENT Event = Object;

    HOST_CHECK(Timeout == NULL || Timeout->QuadPart <= 0);
    pthread_mutex_lock(&State);
    Blocked++;
    pthread_cond_broadcast(&Changed);
    while (Event->Header.SignalState == 0 && (LONG64)KeQueryInterruptTime() < Deadline)
        pthread_cond_wait(&Changed, &State);
    Blocked--;
    pthread_cond_broadcast(&Changed);
    if (Event->Header.SignalState == 0)
        Status = STATUS_TIMEOUT;
    else if (Event->Header.Type == SynchronizationEvent)
        Event->Header.SignalState = 0;
    while (Mode == UserMode && HoldWoken)
        pthread_cond_wait(&Changed, &State);
    pthread_mutex_unlock(&State);
    return Status;
}

/* No timer object, so a wait takes its time limit along */
PEX_TIMER NTAPI
ExAllocateTimer(PEXT_CALLBACK Callback, PVOID Context, ULONG Attributes)
{
    return NULL;
}

static inline void
PassTime(ULONG Milliseconds)
{
    pthread_mutex_lock(&State);
    HostSetInterruptTime(HostGetInterruptTime() + Milliseconds * 10000ULL);
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

LONG
KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    pthread_mutex_lock(&State);
    Event->Header.SignalState = 1;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return 0;
}

VOID
ExAcquireFastMutex(PFAST_MUTEX Mutex)
{
    pthread_mutex_lock(&State);
    if (Mutex->Owner == (PVOID)pthread_self())
        HostFail("a thread takes a fast mutex that it holds");
    while (Mutex->Owner != NULL)
        pthread_cond_wait(&Changed, &State);
    Mutex->Owner = (PVOID)pthread_self();
    pthread_mutex_unlock(&State);
}

VOID
ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    pthread_mutex_lock(&State);
    HOST_CHECK(Mutex->Owner == (PVOID)pthread_self());
    Mutex->Owner = NULL;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

/* A system call that a thread of its own makes */
typedef struct _REQUEST
{
    LX_CALL Call;
    LONG64 (*Function)(PLX_CALL Call);
    LONG64 Result;
    BOOLEAN Done;
    pthread_t Thread;
} REQUEST;

static inline void *
RequestThread(void *Context)
{
    REQUEST *Request = Context;
    LONG64 Result = Request->Function(&Request->Call);

    pthread_mutex_lock(&State);
    Request->Result = Result;
    Request->Done = TRUE;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
    return NULL;
}

/* Returns when so many threads wait, or the call has ended */
static inline BOOLEAN
Waits(REQUEST *Request, ULONG Threads)
{
    BOOLEAN Done;

    pthread_mutex_lock(&State);
    while (!Request->Done && Blocked != Threads)
        pthread_cond_wait(&Changed, &State);
    Done = Request->Done;
    pthread_mutex_unlock(&State);
    return !Done;
}

static inline BOOLEAN
Start(REQUEST *Request)
{
    Request->Done = FALSE;
    HOST_CHECK(pthread_create(&Request->Thread, NULL, RequestThread, Request) == 0);
    return Waits(Request, 1);
}

static inline LONG64
Finish(REQUEST *Request)
{
    pthread_join(Request->Thread, NULL);
    return Request->Result;
}

static inline void
Hold(BOOLEAN Woken)
{
    pthread_mutex_lock(&State);
    HoldWoken = Woken;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&State);
}

/* Every case has a process of its own, and one that hangs is ended */
static inline void
Run(const char *What, void (*Case)(int), int First, int Last)
{
    int i, Status;
    pid_t Child;

    for (i = First; i <= Last; i++)
    {
        fflush(NULL);
        Child = fork();
        if (Child == 0)
        {
            HostCheckFailures = 0;
            alarm(10);
            Case(i);
            fflush(NULL);
            _exit(HostCheckFailures != 0);
        }
        HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
        HOST_CHECK_MSG(!WIFSIGNALED(Status) || WTERMSIG(Status) != SIGALRM, "%s, %d: hangs", What, i);
        HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s, %d", What, i);
    }
}
