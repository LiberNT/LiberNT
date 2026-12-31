/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Slim reader/writer lock exclusion and progress under concurrent load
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
#include <hostcheck.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

#define SRW_MAX_THREADS 96

typedef struct _HOST_ALERT
{
    pthread_mutex_t Mutex;
    pthread_cond_t Cond;
    int Alerted;
} HOST_ALERT;

static HOST_ALERT Alerts[SRW_MAX_THREADS + 1];
static volatile LONG NextThreadId;
static BOOLEAN ShutdownInProgress;
static HANDLE ShutdownThreadId;

static PTEB HostCurrentTeb(VOID)
{
    if (ThreadTeb.ClientId.UniqueThread == NULL)
    {
        LONG Id = __atomic_add_fetch(&NextThreadId, 1, __ATOMIC_SEQ_CST);

        if (Id > SRW_MAX_THREADS)
            abort();
        ThreadTeb.ClientId.UniqueThread = (HANDLE)(ULONG_PTR)(Id * 4);
        ThreadTeb.ProcessEnvironmentBlock = &Peb;
    }
    return &ThreadTeb;
}

NTSTATUS NTAPI NtDelayExecution(BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    int64_t Hundreds = Interval->QuadPart < 0 ? -Interval->QuadPart : 0;
    struct timespec Sleep = { (time_t)(Hundreds / 10000000), (long)((Hundreds % 10000000) * 100) };

    (void)Alertable;
    if (RtlpWaitCouldDeadlock())
    {
        HOST_CHECK(!"the shutdown waits for a bucket whose owner has ended");
        pthread_exit((void *)(intptr_t)STATUS_RESOURCE_NOT_OWNED);
    }
    nanosleep(&Sleep, NULL);
    return 0;
}

static HOST_ALERT *AlertFor(HANDLE ThreadId)
{
    ULONG_PTR Id = (ULONG_PTR)ThreadId / 4;

    if (Id == 0 || Id > SRW_MAX_THREADS)
        abort();
    return &Alerts[Id];
}

NTSTATUS NTAPI NtWaitForAlertByThreadId(PVOID Address, PLARGE_INTEGER Timeout)
{
    HOST_ALERT *Alert = AlertFor(NtCurrentTeb()->ClientId.UniqueThread);

    (void)Address;
    (void)Timeout;
    pthread_mutex_lock(&Alert->Mutex);
    while (!Alert->Alerted)
        pthread_cond_wait(&Alert->Cond, &Alert->Mutex);
    Alert->Alerted = 0;
    pthread_mutex_unlock(&Alert->Mutex);
    return 0;
}

NTSTATUS NTAPI NtAlertThreadByThreadId(HANDLE ThreadId)
{
    HOST_ALERT *Alert = AlertFor(ThreadId);

    pthread_mutex_lock(&Alert->Mutex);
    Alert->Alerted = 1;
    pthread_cond_signal(&Alert->Cond);
    pthread_mutex_unlock(&Alert->Mutex);
    return 0;
}

VOID NTAPI RtlRaiseStatus(NTSTATUS Status)
{
    fprintf(stderr, "RtlRaiseStatus 0x%x\n", (unsigned)Status);
    abort();
}

BOOLEAN RtlpWaitCouldDeadlock(VOID)
{
    return ShutdownInProgress && ShutdownThreadId == NtCurrentTeb()->ClientId.UniqueThread;
}

NTSTATUS NTAPI NtTerminateProcess(HANDLE Process, NTSTATUS ExitStatus)
{
    if (Process != NtCurrentProcess())
        abort();
    pthread_exit((void *)(intptr_t)ExitStatus);
    return 0;
}

typedef struct _SHUTDOWN_ACQUIRE
{
    RTL_SRWLOCK *Lock;
    int Shared;
    int ShutdownThread;
    volatile LONG Acquired;
} SHUTDOWN_ACQUIRE;

static void *ShutdownAcquire(void *Argument)
{
    SHUTDOWN_ACQUIRE *Acquire = Argument;

    if (Acquire->ShutdownThread)
        ShutdownThreadId = NtCurrentTeb()->ClientId.UniqueThread;
    if (Acquire->Shared)
        RtlAcquireSRWLockShared(Acquire->Lock);
    else
        RtlAcquireSRWLockExclusive(Acquire->Lock);
    __atomic_store_n(&Acquire->Acquired, 1, __ATOMIC_SEQ_CST);
    return (void *)(intptr_t)0;
}

static void ShutdownCase(int HeldShared, int Shared, int Held, int BucketHeld)
{
    RTL_SRWLOCK Lock = { NULL };
    SHUTDOWN_ACQUIRE Acquire = { &Lock, Shared, 1, 0 };
    pthread_t Thread;
    void *Status;

    if (Held && HeldShared)
        RtlAcquireSRWLockShared(&Lock);
    else if (Held)
        RtlAcquireSRWLockExclusive(&Lock);
    if (BucketHeld)
        RtlpSrwLockBucket(RtlpSrwBucket(&Lock));
    ShutdownInProgress = TRUE;
    HOST_CHECK(pthread_create(&Thread, NULL, ShutdownAcquire, &Acquire) == 0);
    HOST_CHECK(pthread_join(Thread, &Status) == 0);
    ShutdownInProgress = FALSE;
    ShutdownThreadId = NULL;
    if (BucketHeld)
        RtlpSrwUnlockBucket(RtlpSrwBucket(&Lock));
    if (Held && !(HeldShared && Shared))
    {
        HOST_CHECK((intptr_t)Status == STATUS_THREAD_IS_TERMINATING);
        HOST_CHECK(Acquire.Acquired == 0);
    }
    else
    {
        HOST_CHECK((intptr_t)Status == 0);
        HOST_CHECK(Acquire.Acquired == 1);
        if (Shared)
            RtlReleaseSRWLockShared(&Lock);
        else
            RtlReleaseSRWLockExclusive(&Lock);
    }
    if (Held && HeldShared)
        RtlReleaseSRWLockShared(&Lock);
    else if (Held)
        RtlReleaseSRWLockExclusive(&Lock);
    HOST_CHECK(Lock.Ptr == NULL);
    HOST_CHECK(RtlTryAcquireSRWLockExclusive(&Lock));
    RtlReleaseSRWLockExclusive(&Lock);
    HOST_CHECK(Lock.Ptr == NULL);
}

static void *ShutdownRelease(void *Argument)
{
    SHUTDOWN_ACQUIRE *Release = Argument;

    ShutdownThreadId = NtCurrentTeb()->ClientId.UniqueThread;
    if (Release->Shared)
        RtlReleaseSRWLockShared(Release->Lock);
    else
        RtlReleaseSRWLockExclusive(Release->Lock);
    return (void *)(intptr_t)0;
}

static void ShutdownReleaseCase(int Shared, int BucketHeld)
{
    RTL_SRWLOCK Lock = { NULL };
    SHUTDOWN_ACQUIRE Release = { &Lock, Shared, 1, 0 };
    PRTLP_SRWLOCK_BUCKET Bucket = RtlpSrwBucket(&Lock);
    RTLP_SRWLOCK_WAITER Ended = { .Lock = &Lock, .ThreadId = NtCurrentTeb()->ClientId.UniqueThread, .Exclusive = TRUE };
    pthread_t Thread;
    void *Status;

    if (Shared)
        RtlAcquireSRWLockShared(&Lock);
    else
        RtlAcquireSRWLockExclusive(&Lock);
    RtlpSrwLockBucket(Bucket);
    RtlpSrwOr(&Lock, RTL_SRWLOCK_CONTENDED);
    InsertTailList(&Bucket->Waiters, &Ended.Link);
    if (!BucketHeld)
        RtlpSrwUnlockBucket(Bucket);
    ShutdownInProgress = TRUE;
    HOST_CHECK(pthread_create(&Thread, NULL, ShutdownRelease, &Release) == 0);
    HOST_CHECK(pthread_join(Thread, &Status) == 0);
    ShutdownInProgress = FALSE;
    ShutdownThreadId = NULL;
    HOST_CHECK((intptr_t)Status == 0);
    HOST_CHECK(Lock.Ptr == NULL);
    HOST_CHECK(Ended.Woken == 0);
    HOST_CHECK(Bucket->Waiters.Flink == &Ended.Link);
    InitializeListHead(&Bucket->Waiters);
    if (BucketHeld)
        RtlpSrwUnlockBucket(Bucket);
}

static void TestShutdownWait(void)
{
    int BucketHeld;

    for (BucketHeld = 0; BucketHeld <= 1; BucketHeld++)
    {
        ShutdownCase(0, 0, 1, BucketHeld);
        ShutdownCase(0, 1, 1, BucketHeld);
        ShutdownCase(1, 0, 1, BucketHeld);
        ShutdownCase(1, 1, 1, BucketHeld);
        ShutdownCase(0, 0, 0, BucketHeld);
        ShutdownCase(0, 1, 0, BucketHeld);
        ShutdownReleaseCase(0, BucketHeld);
        ShutdownReleaseCase(1, BucketHeld);
    }
    printf("  shutdown waits checked\n");
}

enum
{
    RoleReader,
    RoleWriter,
    RoleTryReader,
    RoleTryWriter,
    RoleRecursiveReader,
    RoleBenchReader,
    RoleBenchWriter,
};

typedef struct _SRW_SHARED
{
    __attribute__((aligned(128))) RTL_SRWLOCK Lock;
    __attribute__((aligned(128))) volatile LONG ReadersInside;
    volatile LONG WritersInside;
    volatile uint64_t A;
    volatile uint64_t B;
    volatile int Stop;
    volatile int Go;
} SRW_SHARED;

typedef struct __attribute__((aligned(128))) _SRW_WORKER
{
    SRW_SHARED *Shared;
    int Role;
    uint64_t Ops;
    uint64_t Sink;
} SRW_WORKER;

static void ReaderSection(SRW_SHARED *Shared)
{
    uint64_t A, B;

    __atomic_fetch_add(&Shared->ReadersInside, 1, __ATOMIC_SEQ_CST);
    HOST_CHECK(__atomic_load_n(&Shared->WritersInside, __ATOMIC_SEQ_CST) == 0);
    A = Shared->A;
    B = Shared->B;
    HOST_CHECK(A == B);
    __atomic_fetch_sub(&Shared->ReadersInside, 1, __ATOMIC_SEQ_CST);
}

static void WriterSection(SRW_SHARED *Shared)
{
    HOST_CHECK(__atomic_fetch_add(&Shared->WritersInside, 1, __ATOMIC_SEQ_CST) == 0);
    HOST_CHECK(__atomic_load_n(&Shared->ReadersInside, __ATOMIC_SEQ_CST) == 0);
    Shared->A = Shared->A + 1;
    Shared->B = Shared->B + 1;
    __atomic_fetch_sub(&Shared->WritersInside, 1, __ATOMIC_SEQ_CST);
}

static void *Worker(void *Argument)
{
    SRW_WORKER *Worker = Argument;
    SRW_SHARED *Shared = Worker->Shared;

    NtCurrentTeb();
    while (!__atomic_load_n(&Shared->Go, __ATOMIC_ACQUIRE))
        sched_yield();

    while (!__atomic_load_n(&Shared->Stop, __ATOMIC_ACQUIRE))
    {
        switch (Worker->Role)
        {
            case RoleReader:
                RtlAcquireSRWLockShared(&Shared->Lock);
                ReaderSection(Shared);
                RtlReleaseSRWLockShared(&Shared->Lock);
                break;
            case RoleWriter:
                RtlAcquireSRWLockExclusive(&Shared->Lock);
                WriterSection(Shared);
                RtlReleaseSRWLockExclusive(&Shared->Lock);
                break;
            case RoleTryReader:
                if (RtlTryAcquireSRWLockShared(&Shared->Lock))
                {
                    ReaderSection(Shared);
                    RtlReleaseSRWLockShared(&Shared->Lock);
                }
                break;
            case RoleTryWriter:
                if (RtlTryAcquireSRWLockExclusive(&Shared->Lock))
                {
                    WriterSection(Shared);
                    RtlReleaseSRWLockExclusive(&Shared->Lock);
                }
                break;
            case RoleBenchReader:
                RtlAcquireSRWLockShared(&Shared->Lock);
                Worker->Sink += Shared->A;
                RtlReleaseSRWLockShared(&Shared->Lock);
                break;
            case RoleBenchWriter:
                RtlAcquireSRWLockExclusive(&Shared->Lock);
                Shared->A = Shared->A + 1;
                Shared->B = Shared->B + 1;
                RtlReleaseSRWLockExclusive(&Shared->Lock);
                break;
            case RoleRecursiveReader:
                RtlAcquireSRWLockShared(&Shared->Lock);
                ReaderSection(Shared);
                RtlAcquireSRWLockShared(&Shared->Lock);
                ReaderSection(Shared);
                RtlReleaseSRWLockShared(&Shared->Lock);
                ReaderSection(Shared);
                RtlReleaseSRWLockShared(&Shared->Lock);
                break;
        }
        Worker->Ops++;
    }
    return NULL;
}

static uint64_t RunMix(const char *Name, const int *Roles, int Count, double Seconds)
{
    static SRW_SHARED Shared;
    SRW_WORKER Workers[SRW_MAX_THREADS];
    pthread_t Threads[SRW_MAX_THREADS];
    uint64_t Total = 0;
    int i;

    memset(&Shared, 0, sizeof(Shared));
    RtlInitializeSRWLock(&Shared.Lock);
    for (i = 0; i < Count; i++)
    {
        Workers[i] = (SRW_WORKER){ &Shared, Roles[i], 0, 0 };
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
        HOST_CHECK(Workers[i].Ops != 0 || Roles[i] == RoleTryWriter || Roles[i] == RoleTryReader);
    }

    HOST_CHECK(Shared.ReadersInside == 0 && Shared.WritersInside == 0);
    HOST_CHECK(Shared.A == Shared.B);
    HOST_CHECK(RtlTryAcquireSRWLockExclusive(&Shared.Lock));
    RtlReleaseSRWLockExclusive(&Shared.Lock);
    HOST_CHECK(Shared.Lock.Ptr == NULL);
    printf("  %-28s %10.1f Mops/s total (writes %llu)\n", Name, Total / Seconds / 1e6, (unsigned long long)Shared.A);
    return Total;
}

int main(int argc, char **argv)
{
    static const int Readers4[] = { RoleReader, RoleReader, RoleReader, RoleReader };
    static const int Bench1[] = { RoleBenchReader };
    static const int BenchWriter1[] = { RoleBenchWriter };
    static const int BenchReaders4[] = { RoleBenchReader, RoleBenchReader, RoleBenchReader, RoleBenchReader };
    static const int BenchWriters4[] = { RoleBenchWriter, RoleBenchWriter, RoleBenchWriter, RoleBenchWriter };
    static const int BenchMixed[] = { RoleBenchReader, RoleBenchReader, RoleBenchReader, RoleBenchWriter };
    static const int Writers4[] = { RoleWriter, RoleWriter, RoleWriter, RoleWriter };
    static const int Mixed[] = { RoleReader, RoleReader, RoleReader, RoleWriter };
    static const int MixedHeavy[] = { RoleReader, RoleWriter, RoleReader, RoleWriter, RoleReader, RoleReader };
    static const int Tries[] = { RoleReader, RoleTryWriter, RoleTryReader, RoleWriter, RoleReader };
    static const int Recursive[] = { RoleRecursiveReader, RoleRecursiveReader, RoleReader, RoleTryWriter };
    static const int Readers8[] = { RoleReader, RoleReader, RoleReader, RoleReader,
                                    RoleReader, RoleReader, RoleReader, RoleWriter };
    double Seconds = argc > 1 ? atof(argv[1]) : 0.3;
    int i;

    Peb.NumberOfProcessors = (ULONG)sysconf(_SC_NPROCESSORS_ONLN);
    for (i = 0; i <= SRW_MAX_THREADS; i++)
    {
        pthread_mutex_init(&Alerts[i].Mutex, NULL);
        pthread_cond_init(&Alerts[i].Cond, NULL);
    }
    NtCurrentTeb();
    SharedUserData->CyclesPerYield = 64;

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("srw host test (%u CPUs, %.2f s per mix)\n", Peb.NumberOfProcessors, Seconds);
    TestShutdownWait();
    RunMix("4 readers", Readers4, 4, Seconds);
    RunMix("4 writers", Writers4, 4, Seconds);
    RunMix("3 readers + writer", Mixed, 4, Seconds);
    RunMix("4 readers + 2 writers", MixedHeavy, 6, Seconds);
    RunMix("try variants", Tries, 5, Seconds);
    RunMix("recursive readers + try", Recursive, 4, Seconds);
    RunMix("7 readers + writer", Readers8, 8, Seconds);
    RunMix("4 readers again", Readers4, 4, Seconds);
    RunMix("bench 1 reader", Bench1, 1, Seconds);
    RunMix("bench 1 writer", BenchWriter1, 1, Seconds);
    RunMix("bench 4 readers", BenchReaders4, 4, Seconds);
    RunMix("bench 4 writers", BenchWriters4, 4, Seconds);
    RunMix("bench 3 readers + writer", BenchMixed, 4, Seconds);

    return HOST_CHECK_DONE();
}
