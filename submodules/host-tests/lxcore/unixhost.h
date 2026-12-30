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
static pthread_mutex_t Mutexes;
static ULONG Blocked;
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
    PKEVENT Event = Object;

    pthread_mutex_lock(&State);
    Blocked++;
    pthread_cond_broadcast(&Changed);
    while (Event->Header.SignalState == 0)
        pthread_cond_wait(&Changed, &State);
    Blocked--;
    if (Event->Header.Type == SynchronizationEvent)
        Event->Header.SignalState = 0;
    pthread_mutex_unlock(&State);
    return STATUS_SUCCESS;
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
    pthread_mutex_lock(&Mutexes);
}

VOID
ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    pthread_mutex_unlock(&Mutexes);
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
    pthread_mutexattr_t Recursive;

    pthread_mutexattr_init(&Recursive);
    pthread_mutexattr_settype(&Recursive, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&Mutexes, &Recursive);
    Instance.RefCount = 1;
    NetNs.RefCount = 1;
    Process.Instance = &Instance;
    Process.Ns[LxNsNet] = &NetNs;
    Process.Limits[LX_RLIMIT_NOFILE].Cur = 16;
}
