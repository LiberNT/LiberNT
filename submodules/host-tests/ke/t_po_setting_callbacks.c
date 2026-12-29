/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A power setting callback ends before it is unregistered, runs once at a time and is told the newest value last
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <ntoskrnl.h>
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>

static pthread_mutex_t HostLock = PTHREAD_MUTEX_INITIALIZER;

static VOID AcquireLock(PKGUARDED_MUTEX Mutex);
static VOID ReleaseLock(PKGUARDED_MUTEX Mutex);

#undef KeAcquireGuardedMutex
#undef KeReleaseGuardedMutex
#define KeAcquireGuardedMutex AcquireLock
#define KeReleaseGuardedMutex ReleaseLock
#include "ntos/po/posystem.c"

typedef enum { Nothing, Hold, Unregister, SetNewer } DEED;

typedef struct _WATCH
{
    DEED Deed;
    PVOID Handle;
    ULONG Calls;
    ULONG Running;
    ULONG Last;
    NTSTATUS Status;
} WATCH;

static const GUID Setting = { 0x7b1e3a52, 0x0c4d, 0x4f1e, { 0x9a, 0x10, 0x5d, 0x2f, 0x6c, 0x33, 0x81, 0x07 } };
static WATCH First, Second;
static sem_t InCallback, Leave;
static ULONG Waits;
static BOOLEAN LeaveOnWait;
static __thread BOOLEAN Changing, Suspendable;

static VOID AcquireLock(PKGUARDED_MUTEX Mutex)
{
    pthread_mutex_lock(&HostLock);
    Mutex->Owner = KeGetCurrentThread();
}

/* A pending suspension takes effect where the kernel lets go of its guarded mutex */
static VOID ReleaseLock(PKGUARDED_MUTEX Mutex)
{
    Suspendable = KeGetCurrentThread()->KernelApcDisable == 0;
    HOST_CHECK_MSG(!Changing || !Suspendable, "suspended between a value and telling it");
    Mutex->Owner = NULL;
    pthread_mutex_unlock(&HostLock);
}

VOID NTAPI PopNoteDisplayCallback(PVOID Routine) { }
BOOLEAN NTAPI MmIsSessionAddress(PVOID Address) { return FALSE; }

/* The waiter lets the held callback go on, so a wait is what ends it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;

    HOST_CHECK(Timeout == NULL && !Alertable);
    Waits++;
    if (LeaveOnWait)
    {
        LeaveOnWait = FALSE;
        sem_post(&Leave);
    }
    while (__atomic_load_n(&Event->Header.SignalState, __ATOMIC_ACQUIRE) == 0)
        sched_yield();
    return STATUS_SUCCESS;
}

static NTSTATUS SetFor(LPCGUID Guid, SYSTEM_POWER_CONDITION Condition, ULONG Value)
{
    BOOLEAN Before = Changing;
    SHORT ApcDisable = KeGetCurrentThread()->KernelApcDisable;
    NTSTATUS Status;

    Changing = TRUE;
    Status = PopSetPowerSettingValue(Guid, Condition, &Value, sizeof(Value));
    Changing = Before;
    HOST_CHECK_MSG(KeGetCurrentThread()->KernelApcDisable == ApcDisable, "a critical region was left open");
    return Status;
}

static NTSTATUS Set(ULONG Value)
{
    return SetFor(&Setting, PoAc, Value);
}

static NTSTATUS NTAPI Callback(LPCGUID Guid, PVOID Value, ULONG Length, PVOID Context)
{
    WATCH *Watch = Context;
    DEED Deed = Watch->Deed;

    HOST_CHECK(IsEqualGUID(Guid, &Setting) && Length == sizeof(ULONG));
    HOST_CHECK_MSG(KeGetCurrentThread()->KernelApcDisable < 0, "a callback that can be suspended");
    HOST_CHECK_MSG(!Suspendable, "suspended on the way into a callback");
    Watch->Calls++;
    HOST_CHECK_MSG(Watch->Running++ == 0, "two calls of one callback at the same time");
    Watch->Last = *(PULONG)Value;
    Watch->Deed = Nothing;
    if (Deed == Hold)
    {
        sem_post(&InCallback);
        sem_wait(&Leave);
    }
    else if (Deed == Unregister)
    {
        Watch->Status = PoUnregisterPowerSettingCallback(Watch->Handle);
    }
    else if (Deed == SetNewer)
    {
        HOST_CHECK(Set(*(PULONG)Value + 1) == STATUS_SUCCESS);
    }
    Watch->Running--;
    return STATUS_SUCCESS;
}

static void *SetSeven(void *Unused)
{
    HOST_CHECK(Set(7) == STATUS_SUCCESS);
    return NULL;
}

static void *RegisterFirst(void *Unused)
{
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, &First, &First.Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(KeGetCurrentThread()->KernelApcDisable == 0, "a critical region was left open");
    return NULL;
}

static VOID Begin(BOOLEAN Both)
{
    HOST_CHECK(IsListEmpty(&PopSettingWatchers) && PopSettingWalks == 0);
    HOST_CHECK(Set(1) == STATUS_SUCCESS);
    RtlZeroMemory(&First, sizeof(First));
    RtlZeroMemory(&Second, sizeof(Second));
    Waits = 0;
    HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, &First, &First.Handle) == STATUS_SUCCESS);
    HOST_CHECK(First.Calls == 1 && First.Last == 1);
    if (Both)
        HOST_CHECK(PoRegisterPowerSettingCallback(NULL, &Setting, Callback, &Second, &Second.Handle) == STATUS_SUCCESS);
}

static VOID End(WATCH *Watch)
{
    HOST_CHECK(PoUnregisterPowerSettingCallback(Watch->Handle) == STATUS_SUCCESS);
    HOST_CHECK(PoUnregisterPowerSettingCallback(Watch->Handle) == STATUS_INVALID_PARAMETER);
}

/* Unregisters a callback another thread is in */
static VOID UnregisterRunning(void *(*Run)(void *), PCSTR What)
{
    pthread_t Thread;
    ULONG Calls;

    Waits = 0;
    First.Deed = Hold;
    pthread_create(&Thread, NULL, Run, NULL);
    sem_wait(&InCallback);
    Calls = First.Calls;
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    LeaveOnWait = TRUE;
    HOST_CHECK(PoUnregisterPowerSettingCallback(First.Handle) == STATUS_SUCCESS);
    HOST_CHECK_MSG(First.Running == 0, "%s: the callback still runs after it was unregistered", What);
    HOST_CHECK(Waits != 0);
    if (LeaveOnWait)
    {
        LeaveOnWait = FALSE;
        sem_post(&Leave);
    }
    pthread_join(Thread, NULL);
    HOST_CHECK(Set(9) == STATUS_SUCCESS);
    HOST_CHECK_MSG(First.Calls == Calls, "%s: called after it was unregistered", What);
    HOST_CHECK(PoUnregisterPowerSettingCallback(First.Handle) == STATUS_INVALID_PARAMETER);
}

int main(void)
{
    pthread_t Thread;

    sem_init(&InCallback, 0, 0);
    sem_init(&Leave, 0, 0);
    InitializeListHead(&PopSettingWatchers);
    KeInitializeGuardedMutex(&PopSettingLock);

    Begin(FALSE);
    UnregisterRunning(SetSeven, "a changed value");

    /* The first call can still run when another thread already has the handle */
    HOST_CHECK(Set(1) == STATUS_SUCCESS);
    RtlZeroMemory(&First, sizeof(First));
    UnregisterRunning(RegisterFirst, "the first call");

    /* A callback takes itself away without waiting for itself */
    Begin(FALSE);
    First.Deed = Unregister;
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    HOST_CHECK(First.Status == STATUS_SUCCESS && First.Calls == 2 && Waits == 0);

    /* Nobody is told twice without a reason */
    Begin(TRUE);
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    HOST_CHECK(First.Calls == 2 && Second.Calls == 2 && Second.Last == 2);
    HOST_CHECK(Set(2) == STATUS_SUCCESS);
    HOST_CHECK(First.Calls == 3 && Second.Calls == 3);
    End(&First);
    End(&Second);
    HOST_CHECK(Waits == 0);

    /* An older value waits in the first callback while a newer one is told to both */
    Begin(TRUE);
    First.Deed = Hold;
    pthread_create(&Thread, NULL, SetSeven, NULL);
    sem_wait(&InCallback);
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    HOST_CHECK(Second.Last == 8);
    sem_post(&Leave);
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(First.Last == 8, "the first callback was told %u last", (unsigned)First.Last);
    HOST_CHECK_MSG(Second.Last == 8, "the second callback was told %u last", (unsigned)Second.Last);
    HOST_CHECK(First.Calls == 3);
    End(&First);
    End(&Second);

    /* The first call at registration can be the older value as well */
    HOST_CHECK(Set(1) == STATUS_SUCCESS);
    RtlZeroMemory(&First, sizeof(First));
    First.Deed = Hold;
    pthread_create(&Thread, NULL, RegisterFirst, NULL);
    sem_wait(&InCallback);
    HOST_CHECK(Set(8) == STATUS_SUCCESS);
    sem_post(&Leave);
    pthread_join(Thread, NULL);
    HOST_CHECK(First.Last == 8 && First.Running == 0);
    End(&First);

    /* The power source changes while a callback runs */
    Begin(TRUE);
    HOST_CHECK(SetFor(&Setting, PoDc, 20) == STATUS_SUCCESS);
    HOST_CHECK(First.Calls == 1 && Second.Calls == 1);
    First.Deed = Hold;
    pthread_create(&Thread, NULL, SetSeven, NULL);
    sem_wait(&InCallback);
    HOST_CHECK(SetFor(&GUID_ACDC_POWER_SOURCE, PoAc, PoDc) == STATUS_SUCCESS);
    sem_post(&Leave);
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(First.Last == 20 && Second.Last == 20, "told %u and %u last on battery, not 20", (unsigned)First.Last, (unsigned)Second.Last);
    HOST_CHECK(SetFor(&GUID_ACDC_POWER_SOURCE, PoAc, PoAc) == STATUS_SUCCESS);
    HOST_CHECK(First.Last == 7 && Second.Last == 7);
    End(&First);
    End(&Second);

    /* A callback that changes its own setting */
    Begin(TRUE);
    First.Deed = SetNewer;
    HOST_CHECK(Set(4) == STATUS_SUCCESS);
    HOST_CHECK_MSG(First.Last == 5 && Second.Last == 5, "told %u and %u last, not 5", (unsigned)First.Last, (unsigned)Second.Last);
    End(&First);
    End(&Second);
    HOST_CHECK(IsListEmpty(&PopSettingWatchers) && PopSettingWalks == 0);
    return HOST_CHECK_DONE();
}
