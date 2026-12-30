/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A process with local sockets of the Linux subsystem, used by two threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "subsystems/linux/lxcore/socket.c"
#include <hostrt.h>
#include <pthread.h>

static pthread_mutex_t State = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static ULONG Blocked;
static BOOLEAN HoldWoken; /* A thread that has waited for data goes on once this is cleared */
static LX_INSTANCE Instance;
static LX_NS NetNs;
static LX_PROCESS Process;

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

NTSTATUS WINAPI
BCryptGenRandom(BCRYPT_ALG_HANDLE Algorithm, PUCHAR Buffer, ULONG Length, ULONG Flags)
{
    memset(Buffer, 0x5A, Length);
    return STATUS_SUCCESS;
}

BOOLEAN
LxInetIsFile(PLX_FILE File)
{
    return FALSE;
}

BOOLEAN
LxNetlinkIsFile(PLX_FILE File)
{
    return FALSE;
}

VOID
LxInstanceReference(PLX_INSTANCE Target)
{
    InterlockedIncrement(&Target->RefCount);
}

VOID
LxInstanceDereference(PLX_INSTANCE Target)
{
    InterlockedDecrement(&Target->RefCount);
}

PSTR
LxStrPrintf(PCSTR Format, ...)
{
    return LxStrDup("socket");
}

PLX_CLIENT
LxCurrentClient(VOID)
{
    return NULL;
}

static void
PrepareProcess(void)
{
    Instance.RefCount = 1;
    NetNs.RefCount = 1;
    Process.Instance = &Instance;
    Process.Ns[LxNsNet] = &NetNs;
    Process.Limits[LX_RLIMIT_NOFILE].Cur = 16;
}
