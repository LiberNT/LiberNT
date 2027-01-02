/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Critical section exclusion, recursion and wake-ups under concurrent load
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "sdk/lib/rtl/rtl_native.h"
#include <hosttsan.h>

static __thread TEB ThreadTeb;
static PEB Peb;
static PTEB HostCurrentTeb(VOID);
#undef NtCurrentTeb
#define NtCurrentTeb() HostCurrentTeb()

#include "sdk/lib/rtl/srw.c"
#include "sdk/lib/rtl/criticalsection.c"
#include <hostcheck.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

#define CS_MAX_THREADS 16
#define CS_KEYS 8
#define CS_MAX_THREAD_IDS 64

BOOLEAN LdrpShutdownInProgress;
HANDLE LdrpShutdownThreadId;

static volatile LONG NextThreadId;

typedef struct _KEYED_SLOT
{
    PVOID Key;
    unsigned long Waiting;
    unsigned long Granted;
    unsigned long Offered;
    unsigned long Taken;
} KEYED_SLOT;

static pthread_mutex_t KeyedMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t KeyedCond = PTHREAD_COND_INITIALIZER;
static KEYED_SLOT KeyedSlots[CS_KEYS];
static unsigned long KeyedWaits, KeyedReleases;

static PTEB HostCurrentTeb(VOID)
{
    if (ThreadTeb.ClientId.UniqueThread == NULL)
    {
        LONG Id = __atomic_add_fetch(&NextThreadId, 1, __ATOMIC_SEQ_CST);

        ThreadTeb.ClientId.UniqueProcess = (HANDLE)(ULONG_PTR)4;
        ThreadTeb.ClientId.UniqueThread = (HANDLE)(ULONG_PTR)(Id * 4);
        ThreadTeb.RealClientId = ThreadTeb.ClientId;
        ThreadTeb.ProcessEnvironmentBlock = &Peb;
    }
    return &ThreadTeb;
}

/* The lock around the debug information waits for alerts */
static struct { pthread_mutex_t Mutex; pthread_cond_t Cond; int Alerted; } Alerts[CS_MAX_THREAD_IDS];

static ULONG AlertIndex(HANDLE ThreadId)
{
    ULONG_PTR Index = (ULONG_PTR)ThreadId / 4;

    if (Index >= CS_MAX_THREAD_IDS)
        abort();
    return (ULONG)Index;
}

NTSTATUS NTAPI NtWaitForAlertByThreadId(PVOID Address, PLARGE_INTEGER Timeout)
{
    ULONG Index = AlertIndex(NtCurrentTeb()->ClientId.UniqueThread);

    HOST_CHECK(Timeout == NULL);
    pthread_mutex_lock(&Alerts[Index].Mutex);
    while (!Alerts[Index].Alerted)
        pthread_cond_wait(&Alerts[Index].Cond, &Alerts[Index].Mutex);
    Alerts[Index].Alerted = 0;
    pthread_mutex_unlock(&Alerts[Index].Mutex);
    return STATUS_ALERTED;
}

NTSTATUS NTAPI NtAlertThreadByThreadId(HANDLE ThreadId)
{
    ULONG Index = AlertIndex(ThreadId);

    pthread_mutex_lock(&Alerts[Index].Mutex);
    Alerts[Index].Alerted = 1;
    pthread_cond_signal(&Alerts[Index].Cond);
    pthread_mutex_unlock(&Alerts[Index].Mutex);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDelayExecution(BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    sched_yield();
    return STATUS_SUCCESS;
}

BOOLEAN RtlpWaitCouldDeadlock(VOID) { return FALSE; }

static KEYED_SLOT *KeyedSlot(PVOID Key)
{
    int i;

    for (i = 0; i < CS_KEYS; i++)
    {
        if (KeyedSlots[i].Key == Key)
            return &KeyedSlots[i];
    }
    for (i = 0; i < CS_KEYS; i++)
    {
        if (KeyedSlots[i].Key == NULL)
        {
            KeyedSlots[i].Key = Key;
            return &KeyedSlots[i];
        }
    }
    abort();
}

NTSTATUS NTAPI NtWaitForKeyedEvent(HANDLE Handle, PVOID Key, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    KEYED_SLOT *Slot;

    (void)Handle;
    (void)Alertable;
    HOST_CHECK(Timeout == NULL);
    pthread_mutex_lock(&KeyedMutex);
    KeyedWaits++;
    Slot = KeyedSlot(Key);
    if (Slot->Offered != Slot->Taken)
    {
        Slot->Taken++;
        pthread_cond_broadcast(&KeyedCond);
    }
    else
    {
        Slot->Waiting++;
        while (Slot->Granted == 0)
            pthread_cond_wait(&KeyedCond, &KeyedMutex);
        Slot->Granted--;
        Slot->Waiting--;
    }
    pthread_mutex_unlock(&KeyedMutex);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtReleaseKeyedEvent(HANDLE Handle, PVOID Key, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    KEYED_SLOT *Slot;
    unsigned long Ticket;

    (void)Handle;
    (void)Alertable;
    (void)Timeout;
    pthread_mutex_lock(&KeyedMutex);
    KeyedReleases++;
    Slot = KeyedSlot(Key);
    if (Slot->Waiting > Slot->Granted)
    {
        Slot->Granted++;
        pthread_cond_broadcast(&KeyedCond);
    }
    else
    {
        Ticket = ++Slot->Offered;
        while (Slot->Taken < Ticket)
            pthread_cond_wait(&KeyedCond, &KeyedMutex);
    }
    pthread_mutex_unlock(&KeyedMutex);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Handle;
    (void)Alertable;
    (void)Timeout;
    abort();
}

NTSTATUS NTAPI NtSetEvent(HANDLE Event, PLONG PreviousState)
{
    (void)Event;
    (void)PreviousState;
    abort();
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    (void)Handle;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtTerminateProcess(HANDLE Process, NTSTATUS ExitStatus)
{
    (void)Process;
    fprintf(stderr, "NtTerminateProcess 0x%x\n", (unsigned)ExitStatus);
    abort();
}

VOID NTAPI RtlRaiseException(PEXCEPTION_RECORD ExceptionRecord)
{
    fprintf(stderr, "RtlRaiseException 0x%x\n", (unsigned)ExceptionRecord->ExceptionCode);
    abort();
}

VOID NTAPI RtlRaiseStatus(NTSTATUS Status)
{
    fprintf(stderr, "RtlRaiseStatus 0x%x\n", (unsigned)Status);
    abort();
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    (void)Heap;
    (void)Flags;
    return malloc(Size);
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Pointer)
{
    (void)Heap;
    (void)Flags;
    free(Pointer);
    return TRUE;
}

enum
{
    RoleEnter,
    RoleRecursive,
    RoleTry,
    RoleBench,
};

typedef struct _CS_SHARED
{
    __attribute__((aligned(128))) RTL_CRITICAL_SECTION Lock;
    __attribute__((aligned(128))) volatile LONG Inside;
    volatile uint64_t A;
    volatile uint64_t B;
    volatile int Stop;
    volatile int Go;
} CS_SHARED;

typedef struct __attribute__((aligned(128))) _CS_WORKER
{
    CS_SHARED *Shared;
    int Role;
    uint64_t Ops;
    ULONG OwnedAtExit;
} CS_WORKER;

static void Section(CS_SHARED *Shared)
{
    HOST_CHECK(__atomic_fetch_add(&Shared->Inside, 1, __ATOMIC_SEQ_CST) == 0);
    HOST_CHECK(Shared->Lock.OwningThread == NtCurrentTeb()->ClientId.UniqueThread);
    Shared->A = Shared->A + 1;
    Shared->B = Shared->B + 1;
    HOST_CHECK(Shared->A == Shared->B);
    __atomic_fetch_sub(&Shared->Inside, 1, __ATOMIC_SEQ_CST);
}

static void *Worker(void *Argument)
{
    CS_WORKER *Worker = Argument;
    CS_SHARED *Shared = Worker->Shared;

    NtCurrentTeb();
    while (!__atomic_load_n(&Shared->Go, __ATOMIC_ACQUIRE))
        sched_yield();

    while (!__atomic_load_n(&Shared->Stop, __ATOMIC_ACQUIRE))
    {
        switch (Worker->Role)
        {
            case RoleEnter:
                RtlEnterCriticalSection(&Shared->Lock);
                HOST_CHECK(RtlGetCriticalSectionRecursionCount(&Shared->Lock) == 1);
                Section(Shared);
                RtlLeaveCriticalSection(&Shared->Lock);
                break;
            case RoleRecursive:
                RtlEnterCriticalSection(&Shared->Lock);
                Section(Shared);
                RtlEnterCriticalSection(&Shared->Lock);
                HOST_CHECK(RtlGetCriticalSectionRecursionCount(&Shared->Lock) == 2);
                HOST_CHECK(RtlTryEnterCriticalSection(&Shared->Lock));
                HOST_CHECK(RtlGetCriticalSectionRecursionCount(&Shared->Lock) == 3);
                RtlLeaveCriticalSection(&Shared->Lock);
                Section(Shared);
                RtlLeaveCriticalSection(&Shared->Lock);
                Section(Shared);
                RtlLeaveCriticalSection(&Shared->Lock);
                break;
            case RoleTry:
                if (RtlTryEnterCriticalSection(&Shared->Lock))
                {
                    Section(Shared);
                    RtlLeaveCriticalSection(&Shared->Lock);
                }
                break;
            case RoleBench:
                RtlEnterCriticalSection(&Shared->Lock);
                Shared->A = Shared->A + 1;
                Shared->B = Shared->B + 1;
                RtlLeaveCriticalSection(&Shared->Lock);
                break;
        }
        Worker->Ops++;
    }
    Worker->OwnedAtExit = NtCurrentTeb()->CountOfOwnedCriticalSections;
    return NULL;
}

static void RunMix(const char *Name, const int *Roles, int Count, LONG SpinCount, double Seconds)
{
    static CS_SHARED Shared;
    CS_WORKER Workers[CS_MAX_THREADS];
    pthread_t Threads[CS_MAX_THREADS];
    unsigned long Waits = KeyedWaits;
    uint64_t Total = 0;
    int i;

    memset(&Shared, 0, sizeof(Shared));
    HOST_CHECK(RtlInitializeCriticalSection(&Shared.Lock) == STATUS_SUCCESS);
    if (SpinCount >= 0)
        RtlSetCriticalSectionSpinCount(&Shared.Lock, (ULONG)SpinCount);
    for (i = 0; i < Count; i++)
    {
        Workers[i] = (CS_WORKER){ &Shared, Roles[i], 0, 0 };
        if (pthread_create(&Threads[i], NULL, Worker, &Workers[i]) != 0)
            abort();
    }
    __atomic_store_n(&Shared.Go, 1, __ATOMIC_RELEASE);
    usleep((useconds_t)(Seconds * 1e6));
    __atomic_store_n(&Shared.Stop, 1, __ATOMIC_RELEASE);
    for (i = 0; i < Count; i++)
    {
        pthread_join(Threads[i], NULL);
        Total += Workers[i].Ops;
        HOST_CHECK(Workers[i].Ops != 0 || Roles[i] == RoleTry);
        HOST_CHECK(Workers[i].OwnedAtExit == 0);
    }

    HOST_CHECK(Shared.Inside == 0);
    HOST_CHECK(Shared.A == Shared.B);
    HOST_CHECK(Shared.Lock.LockCount == -1);
    HOST_CHECK(Shared.Lock.RecursionCount == 0);
    HOST_CHECK(Shared.Lock.OwningThread == NULL);
    HOST_CHECK(RtlTryEnterCriticalSection(&Shared.Lock));
    RtlLeaveCriticalSection(&Shared.Lock);
    HOST_CHECK(Shared.Lock.LockCount == -1);
    HOST_CHECK(RtlDeleteCriticalSection(&Shared.Lock) == STATUS_SUCCESS);
    pthread_mutex_lock(&KeyedMutex);
    for (i = 0; i < CS_KEYS; i++)
    {
        if (KeyedSlots[i].Key == &Shared.Lock)
        {
            HOST_CHECK(KeyedSlots[i].Waiting == 0 && KeyedSlots[i].Granted == 0);
            HOST_CHECK(KeyedSlots[i].Offered == KeyedSlots[i].Taken);
            memset(&KeyedSlots[i], 0, sizeof(KeyedSlots[i]));
        }
    }
    Waits = KeyedWaits - Waits;
    pthread_mutex_unlock(&KeyedMutex);
    printf("  %-30s %10.1f Mops/s total (%lu waits)\n", Name, Total / Seconds / 1e6, Waits);
}

static void TestSrwBackoff(void)
{
    ULONG Processors = Peb.NumberOfProcessors;
    ULONG Window = 0;

    Peb.NumberOfProcessors = 1;
    RtlpSrwCasBackoff(&Window);
    HOST_CHECK(Window == 0);
    Peb.NumberOfProcessors = 2;
    RtlpSrwCasBackoff(&Window);
    HOST_CHECK(Window == RTLP_SRWLOCK_CAS_WINDOW_FIRST);
    Peb.NumberOfProcessors = Processors;
}

static void TestSingleThread(void)
{
    RTL_CRITICAL_SECTION Lock;

    HOST_CHECK(RtlInitializeCriticalSectionEx(&Lock, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO) == STATUS_SUCCESS);
    HOST_CHECK(Lock.DebugInfo != NULL && Lock.DebugInfo != LongToPtr(-1));
    HOST_CHECK(Lock.LockCount == -1);
    HOST_CHECK(RtlEnterCriticalSection(&Lock) == STATUS_SUCCESS);
    HOST_CHECK(Lock.LockCount == -2 && Lock.RecursionCount == 1);
    HOST_CHECK(Lock.OwningThread == NtCurrentTeb()->ClientId.UniqueThread);
    HOST_CHECK(NtCurrentTeb()->CountOfOwnedCriticalSections == 0);
    HOST_CHECK(RtlEnterCriticalSection(&Lock) == STATUS_SUCCESS);
    HOST_CHECK(Lock.LockCount == -2 && Lock.RecursionCount == 2);
    HOST_CHECK(RtlLeaveCriticalSection(&Lock) == STATUS_SUCCESS);
    HOST_CHECK(Lock.LockCount == -2 && Lock.RecursionCount == 1);
    HOST_CHECK(RtlLeaveCriticalSection(&Lock) == STATUS_SUCCESS);
    HOST_CHECK(Lock.LockCount == -1 && Lock.RecursionCount == 0 && Lock.OwningThread == NULL);
    HOST_CHECK(NtCurrentTeb()->CountOfOwnedCriticalSections == 0);
    HOST_CHECK(RtlTryEnterCriticalSection(&Lock));
    HOST_CHECK(Lock.LockCount == -2);
    HOST_CHECK(RtlLeaveCriticalSection(&Lock) == STATUS_SUCCESS);
    HOST_CHECK(Lock.LockCount == -1);
    HOST_CHECK(RtlDeleteCriticalSection(&Lock) == STATUS_SUCCESS);
}

int main(int argc, char **argv)
{
    static const int Enter4[] = { RoleEnter, RoleEnter, RoleEnter, RoleEnter };
    static const int Bench1[] = { RoleBench };
    static const int Bench4[] = { RoleBench, RoleBench, RoleBench, RoleBench };
    static const int Mixed[] = { RoleEnter, RoleRecursive, RoleTry, RoleEnter, RoleRecursive };
    static const int Enter8[] = { RoleEnter, RoleEnter, RoleEnter, RoleEnter,
                                  RoleRecursive, RoleRecursive, RoleTry, RoleTry };
    double Seconds = argc > 1 ? atof(argv[1]) : 0.3;

    Peb.NumberOfProcessors = (ULONG)sysconf(_SC_NPROCESSORS_ONLN);
    Peb.OSMajorVersion = 10;
    RtlpTimeoutDisable = TRUE;
    SharedUserData->CyclesPerYield = 64;
    for (ULONG Index = 0; Index < CS_MAX_THREAD_IDS; Index++)
    {
        pthread_mutex_init(&Alerts[Index].Mutex, NULL);
        pthread_cond_init(&Alerts[Index].Cond, NULL);
    }
    NtCurrentTeb();

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("critical section host test (%u CPUs, %.2f s per mix)\n", Peb.NumberOfProcessors, Seconds);
    TestSrwBackoff();
    TestSingleThread();
    RunMix("4 enter, default spin", Enter4, 4, -1, Seconds);
    RunMix("4 enter, no spin", Enter4, 4, 0, Seconds);
    RunMix("mixed recursive + try", Mixed, 5, -1, Seconds);
    RunMix("mixed recursive + try, no spin", Mixed, 5, 0, Seconds);
    RunMix("8 mixed, spin 64", Enter8, 8, 64, Seconds);
    RunMix("bench 1", Bench1, 1, -1, Seconds);
    RunMix("bench 4", Bench4, 4, -1, Seconds);

    return HOST_CHECK_DONE();
}
