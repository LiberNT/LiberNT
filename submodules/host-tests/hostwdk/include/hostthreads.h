/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     System threads and waits that block, for tests that run the code under test on several threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Include it once, after the code under test and hostrt.h. A wait ends only when its object is signalled: no wait ends on
   time, and the test fails when every thread waits. */

#include <pthread.h>
#include <sched.h>

/* The object types of a dispatcher header that wdm.h leaves out */
enum { HostMutantObject = 2, HostSemaphoreObject = 5, HostThreadObject = 6 };

typedef struct _HOST_THREAD
{
    DISPATCHER_HEADER Header;
    PKSTART_ROUTINE Routine;
    PVOID Context;
} HOST_THREAD, *PHOST_THREAD;

static pthread_mutex_t HostDispatcherLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t HostDispatcherChanged = PTHREAD_COND_INITIALIZER;
static ULONG HostDispatcherRound, HostLiveThreads = 1, HostRunningThreads = 1;
static _Thread_local PHOST_THREAD HostThread;

/* Set by a thread for itself, each called once: just before it first blocks, and before it takes its next spin lock */
static _Thread_local VOID (*HostThreadBlocks)(PVOID Object);
static _Thread_local VOID (*HostThreadTakesSpinLock)(PKSPIN_LOCK SpinLock);

static VOID HostDispatcherSignal(VOID)
{
    HostDispatcherRound++;
    HostRunningThreads = HostLiveThreads;
    pthread_cond_broadcast(&HostDispatcherChanged);
}

static BOOLEAN HostTakeObject(PDISPATCHER_HEADER Header)
{
    if (Header->SignalState <= 0 && !(Header->Type == HostMutantObject && ((PRKMUTEX)Header)->OwnerThread == KeGetCurrentThread()))
        return FALSE;
    if (Header->Type == HostMutantObject)
        ((PRKMUTEX)Header)->OwnerThread = KeGetCurrentThread();
    if (Header->Type == SynchronizationEvent || Header->Type == HostMutantObject || Header->Type == HostSemaphoreObject)
        Header->SignalState--;
    return TRUE;
}

NTSTATUS NTAPI KeWaitForMultipleObjects(ULONG Count, PVOID Object[], WAIT_TYPE WaitType, KWAIT_REASON WaitReason,
                                        KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout,
                                        PKWAIT_BLOCK WaitBlockArray)
{
    VOID (*Blocks)(PVOID) = HostThreadBlocks;
    ULONG Round, i;

    if (WaitType != WaitAny && Count != 1)
        HostFail("a wait for all of %u objects", Count);
    pthread_mutex_lock(&HostDispatcherLock);
    for (;;)
    {
        for (i = 0; i < Count; i++)
        {
            if (HostTakeObject(Object[i]))
            {
                pthread_mutex_unlock(&HostDispatcherLock);
                return (NTSTATUS)(STATUS_WAIT_0 + i);
            }
        }
        if (Timeout != NULL && Timeout->QuadPart == 0)
        {
            pthread_mutex_unlock(&HostDispatcherLock);
            return STATUS_TIMEOUT;
        }
        if (Blocks != NULL)
        {
            HostThreadBlocks = NULL;
            pthread_mutex_unlock(&HostDispatcherLock);
            Blocks(Object[0]);
            Blocks = NULL;
            pthread_mutex_lock(&HostDispatcherLock);
            continue;
        }
        if (--HostRunningThreads == 0)
            HostFail("every thread waits, this one for %p", Object[0]);
        Round = HostDispatcherRound;
        while (Round == HostDispatcherRound)
            pthread_cond_wait(&HostDispatcherChanged, &HostDispatcherLock);
    }
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    return KeWaitForMultipleObjects(1, &Object, WaitAny, WaitReason, WaitMode, Alertable, Timeout, NULL);
}

static LONG HostSetSignalState(PDISPATCHER_HEADER Header, LONG State)
{
    LONG Old;

    pthread_mutex_lock(&HostDispatcherLock);
    Old = Header->SignalState;
    Header->SignalState = State;
    if (State > 0)
        HostDispatcherSignal();
    pthread_mutex_unlock(&HostDispatcherLock);
    return Old;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { return HostSetSignalState(&Event->Header, 1); }
LONG NTAPI KeResetEvent(PRKEVENT Event) { return HostSetSignalState(&Event->Header, 0); }
VOID NTAPI KeClearEvent(PRKEVENT Event) { HostSetSignalState(&Event->Header, 0); }

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    LONG Old;

    pthread_mutex_lock(&HostDispatcherLock);
    Old = Mutex->Header.SignalState;
    if (Mutex->OwnerThread != KeGetCurrentThread())
        HostFail("mutex %p released by a thread that does not own it", (void *)Mutex);
    if (Old == 0)
        Mutex->OwnerThread = NULL;
    Mutex->Header.SignalState = Old + 1;
    HostDispatcherSignal();
    pthread_mutex_unlock(&HostDispatcherLock);
    return Old;
}

VOID FASTCALL KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    VOID (*Takes)(PKSPIN_LOCK) = HostThreadTakesSpinLock;

    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        HostFail("spin lock %p acquired below DISPATCH_LEVEL", (void *)SpinLock);
    if (Takes != NULL)
    {
        HostThreadTakesSpinLock = NULL;
        Takes(SpinLock);
    }
    while (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        sched_yield();
}

static VOID HostEndThread(VOID)
{
    pthread_mutex_lock(&HostDispatcherLock);
    HostThread->Header.SignalState = 1;
    HostDispatcherSignal();
    HostLiveThreads--;
    HostRunningThreads--;
    pthread_mutex_unlock(&HostDispatcherLock);
}

static PVOID HostRunThread(PVOID Context)
{
    HostThread = Context;
    HostThread->Routine(HostThread->Context);
    HostEndThread();
    return NULL;
}

/* The thread object stays: the test can wait for it at any time */
static PHOST_THREAD HostStartThread(PKSTART_ROUTINE Routine, PVOID Context)
{
    PHOST_THREAD Thread = calloc(1, sizeof(*Thread));
    pthread_t Handle;

    Thread->Header.Type = HostThreadObject;
    Thread->Routine = Routine;
    Thread->Context = Context;
    pthread_mutex_lock(&HostDispatcherLock);
    HostLiveThreads++;
    HostRunningThreads++;
    pthread_mutex_unlock(&HostDispatcherLock);
    if (pthread_create(&Handle, NULL, HostRunThread, Thread) != 0)
        HostFail("no host thread");
    pthread_detach(Handle);
    return Thread;
}

static BOOLEAN HostThreadEnded(PVOID Thread)
{
    LARGE_INTEGER Now = { .QuadPart = 0 };

    return KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Now) == STATUS_SUCCESS;
}

static VOID HostJoinThread(PHOST_THREAD Thread)
{
    KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
}

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE ThreadHandle, ULONG DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                                    HANDLE ProcessHandle, PCLIENT_ID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext)
{
    *ThreadHandle = HostStartThread(StartRoutine, StartContext);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS ExitStatus)
{
    HostEndThread();
    pthread_exit(NULL);
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }
