/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the registry flusher with scripted hive writes and timer events
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define IN
#define OUT
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_updates_(n)
#define _Inout_
#define _Inout_updates_to_(a, b)
#define _In_reads_opt_(n)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define Int32x32To64(a, b) ((LONGLONG)(int32_t)(a) * (LONGLONG)(int32_t)(b))
#define CHECK(x)                                                                                             \
    do                                                                                                       \
    {                                                                                                        \
        if (!(x))                                                                                            \
        {                                                                                                    \
            printf("%s:%d: %s failed\n", Scenario, __LINE__, #x);                                            \
            exit(1);                                                                                         \
        }                                                                                                    \
    } while (0)
#define ASSERT(x) CHECK(x)
#define DPRINT1(...) ((void)0)
#define CODE_SEG(x)
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define HIVE_VOLATILE 1
#define HIVE_NOLAZYFLUSH 2
#define CMP_LAZY_FLUSH_SECONDS 5
#define CMP_LAZY_FLUSH_HIVES 7
#define DelayedWorkQueue 0
#define STATUS_SUCCESS 0
#define STATUS_REGISTRY_IO_FAILED 0xC000014C
#define NT_SUCCESS(s) ((int32_t)(s) >= 0)
_Static_assert(!NT_SUCCESS(STATUS_REGISTRY_IO_FAILED), "NT_SUCCESS must treat 0xC000014C as a failure");
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, *PLONG;
typedef int32_t NTSTATUS;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONG64;
typedef void *PVOID;
typedef void *PKDPC;
typedef union {
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY *Flink, *Blink;
} LIST_ENTRY, *PLIST_ENTRY;
typedef struct
{
    int Dummy;
} KTIMER, *PKTIMER;
typedef struct
{
    int Dummy;
} KDPC;
typedef struct
{
    void (*WorkerRoutine)(PVOID);
    PVOID Parameter;
    int Queued;
} WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;
typedef struct
{
    ULONG HiveFlags;
    ULONG DirtyCount;
} HHIVE_LIGHT;
typedef struct _CMHIVE_LIGHT
{
    LIST_ENTRY HiveList;
    HHIVE_LIGHT Hive;
    ULONG DiskFileBad;
    ULONG ReferenceCount;
    BOOLEAN FinalFlushSucceeded;
    int Id;
} CMHIVE, *PCMHIVE;
static const char *Scenario = "setup";
static void InitializeListHead(PLIST_ENTRY h)
{
    h->Flink = h->Blink = h;
}
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e)
{
    e->Flink = h;
    e->Blink = h->Blink;
    h->Blink->Flink = e;
    h->Blink = e;
}
#define CmpLockRegistry() ((void)0)
#define CmpUnlockRegistry() ((void)0)
#define CmpLockRegistryExclusive() ((void)0)
#define ExAcquirePushLockShared(l) ((void)0)
#define ExReleasePushLockShared(l) ((void)0)
#define CmpBeginStarveWriters() ((void)0)
#define CmpEndStarveWriters() ((void)0)
#define CmpRunDownDelayDerefKCBEngine() ((void)0)
#define ExInitializeWorkItem(i, r, p)                                                                        \
    do                                                                                                       \
    {                                                                                                        \
        (i)->WorkerRoutine = (r);                                                                            \
        (i)->Parameter = (p);                                                                                \
        (i)->Queued = 0;                                                                                     \
    } while (0)
#define InterlockedExchange(p, v) __atomic_exchange_n((volatile LONG *)(p), (LONG)(v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c)                                                                  \
    __sync_val_compare_and_swap((volatile LONG *)(p), (LONG)(c), (LONG)(v))
#define InterlockedExchange64(p, v) ((void)__atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST))
static int InjectArmed, InjectFired;
static void InjectPublish(void);
static int64_t FixtureIce64(volatile int64_t *p, int64_t v, int64_t c)
{
    int64_t r = __sync_val_compare_and_swap(p, c, v);
    if (InjectArmed)
    {
        InjectArmed = 0;
        InjectFired = 1;
        InjectPublish();
    }
    return r;
}
#define InterlockedCompareExchange64(p, v, c)                                                                \
    FixtureIce64((volatile int64_t *)(p), (int64_t)(v), (int64_t)(c))

#define MAXHIVES 32
static CMHIVE Hives[MAXHIVES];
static LIST_ENTRY CmpHiveListHead;
static BOOLEAN CmpNoWrite;
static BOOLEAN HvShutdownComplete;

static int WriteOutcome[MAXHIVES];
static int FlushAttempts[MAXHIVES];
static int LazyAttempts[MAXHIVES];
static void CmpReferenceHive(PCMHIVE Hive)
{
    Hive->ReferenceCount++;
}
static void CmpDereferenceHive(PCMHIVE Hive)
{
    Hive->ReferenceCount--;
}

static NTSTATUS CmpFlushHiveToDisk(PCMHIVE Hive, BOOLEAN Force)
{
    (void)Force;
    FlushAttempts[Hive->Id]++;
    if (WriteOutcome[Hive->Id])
    {
        Hive->DiskFileBad = 1;
        return STATUS_REGISTRY_IO_FAILED;
    }
    Hive->DiskFileBad = 0;
    Hive->Hive.DirtyCount = 0;
    Hive->FinalFlushSucceeded = TRUE;
    return STATUS_SUCCESS;
}
static int SlowWrites;
static void DuringWrite(void);
static NTSTATUS CmpLazyFlushHive(PCMHIVE Hive)
{
    if (SlowWrites)
        DuringWrite();
    LazyAttempts[Hive->Id]++;
    if (WriteOutcome[Hive->Id])
    {
        Hive->DiskFileBad = 1;
        return STATUS_REGISTRY_IO_FAILED;
    }
    Hive->DiskFileBad = 0;
    Hive->Hive.DirtyCount = 0;
    Hive->FinalFlushSucceeded = TRUE;
    return STATUS_SUCCESS;
}

static LONGLONG Now100ns;
#define TIMER_NONE 0
#define TIMER_ARMED 1
#define TIMER_EXPIRED 2
static int LazyTimerState, EnableTimerState;
static LONGLONG LazyTimerDue, EnableTimerDue;
static int LazyDpcQueued, EnableDpcQueued;
static void KeInitializeTimer(PKTIMER t)
{
    (void)t;
}
static void KeInitializeDpc(void *d, void *routine, PVOID ctx)
{
    (void)d;
    (void)routine;
    (void)ctx;
}
static BOOLEAN KeSetTimer_impl(int *state, LONGLONG *due, int *queued, LARGE_INTEGER Due)
{
    *state = TIMER_ARMED;
    *due = Now100ns + (-Due.QuadPart);
    return FALSE;
}
static void AdvanceTime(LONGLONG delta100ns)
{
    Now100ns += delta100ns;
    if (LazyTimerState == TIMER_ARMED && Now100ns >= LazyTimerDue)
    {
        LazyTimerState = TIMER_EXPIRED;
        LazyDpcQueued = 1;
    }
    if (EnableTimerState == TIMER_ARMED && Now100ns >= EnableTimerDue)
    {
        EnableTimerState = TIMER_EXPIRED;
        EnableDpcQueued = 1;
    }
}
static BOOLEAN KeCancelTimer_lazy(void)
{
    BOOLEAN was = LazyTimerState == TIMER_ARMED;
    LazyTimerState = TIMER_NONE;
    return was;
}
static BOOLEAN KeCancelTimer_enable(void)
{
    BOOLEAN was = EnableTimerState == TIMER_ARMED;
    EnableTimerState = TIMER_NONE;
    return was;
}
#define KeQueryInterruptTime() ((ULONGLONG)Now100ns)

static int WorkItemQueued;
static void ExQueueWorkItem(PWORK_QUEUE_ITEM Item, int Queue)
{
    (void)Queue;
    CHECK(!WorkItemQueued && !Item->Queued);
    Item->Queued = 1;
    WorkItemQueued = 1;
}

BOOLEAN CmpWasSetupBoot;
VOID NTAPI CmpLazyFlush(VOID);
static BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, void *Dpc);
static BOOLEAN KeCancelTimer(PKTIMER Timer);

typedef unsigned char KIRQL;
typedef unsigned int KSPIN_LOCK;
static KSPIN_LOCK *HeldLock;
static KSPIN_LOCK *ShutdownWaiter;
static int ShutdownAtPublication;
static int ShutdownCompleted;
VOID NTAPI CmpShutdownWorkers(VOID);

static int SelfHealRuns;
static int ShutdownInsideWorker;
#ifdef TEST_SELF_HEAL
VOID NTAPI CmpFlushSelfHealQueue(VOID);
#else
static void CmpFlushSelfHealQueue(void)
{
    SelfHealRuns++;
    if (ShutdownInsideWorker)
    {
        ShutdownInsideWorker = 0;
        CmpShutdownWorkers();
        HvShutdownComplete = TRUE;
    }
}

#endif

static void KeInitializeSpinLock(KSPIN_LOCK *Lock)
{
    *Lock = 0;
}

static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Irql)
{
    CHECK(!HeldLock);
    if (ShutdownWaiter)
    {
        CHECK(ShutdownWaiter == Lock);
        ShutdownWaiter = NULL;
    }
    *Irql = KeGetCurrentIrql();
    HeldLock = Lock;
}

static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Irql)
{
    CHECK(HeldLock == Lock && Irql == KeGetCurrentIrql());
    HeldLock = NULL;
    if (ShutdownWaiter == Lock)
    {
        CmpShutdownWorkers();
        CHECK(!ShutdownWaiter);
        ShutdownCompleted++;
    }
}

#include "cmflusher.inc"

static BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, void *Dpc)
{
    if (ShutdownAtPublication)
    {
        ShutdownAtPublication = 0;
        if (HeldLock)
        {
            ShutdownWaiter = HeldLock;
        }
        else
        {
            CmpShutdownWorkers();
            ShutdownCompleted++;
        }
    }
    if (Timer == &CmpLazyFlushTimer)
    {
        return KeSetTimer_impl(&LazyTimerState, &LazyTimerDue, &LazyDpcQueued, Due);
    }
    return KeSetTimer_impl(&EnableTimerState, &EnableTimerDue, &EnableDpcQueued, Due);
}
static BOOLEAN KeCancelTimer(PKTIMER Timer)
{
    if (Timer == &CmpLazyFlushTimer)
        return KeCancelTimer_lazy();
    return KeCancelTimer_enable();
}
static void RunLazyDpc(void)
{
    if (!LazyDpcQueued)
        return;
    LazyDpcQueued = 0;
    CmpLazyFlushDpcRoutine(NULL, NULL, NULL, NULL);
}
static void RunEnableDpc(void)
{
    if (!EnableDpcQueued)
        return;
    EnableDpcQueued = 0;
    CmpEnableLazyFlushDpcRoutine(NULL, NULL, NULL, NULL);
}
static void RunWorkerIfQueued(void)
{
    if (!WorkItemQueued)
        return;
    WorkItemQueued = 0;
    CmpLazyWorkItem.Queued = 0;
    CmpLazyWorkItem.WorkerRoutine(CmpLazyWorkItem.Parameter);
}

static void InjectPublish(void)
{
    CmSetLazyFlushState(FALSE);
}

static void ResetWorld(void)
{
    int i;
    InitializeListHead(&CmpHiveListHead);
    for (i = 0; i < MAXHIVES; i++)
    {
        Hives[i].Id = i;
        Hives[i].DiskFileBad = 0;
        Hives[i].ReferenceCount = 0;
        Hives[i].FinalFlushSucceeded = FALSE;
        Hives[i].Hive.HiveFlags = 0;
        Hives[i].Hive.DirtyCount = 0;
        WriteOutcome[i] = 0;
        FlushAttempts[i] = 0;
        LazyAttempts[i] = 0;
    }
    SlowWrites = 0;
    CmpLazyFlushPending = 0;
    CmpLazyWorkItemActive = 0;
    CmpNoWrite = FALSE;
    LazyTimerState = EnableTimerState = TIMER_NONE;
    LazyDpcQueued = EnableDpcQueued = 0;
    WorkItemQueued = 0;
    InjectArmed = InjectFired = 0;
    SelfHealRuns = 0;
    ShutdownInsideWorker = 0;
    HvShutdownComplete = FALSE;
    Now100ns = 1000000000LL;
    CmpCmdInit(FALSE);
    CmSetLazyFlushState(TRUE);
}
static void AddHive(int i, ULONG dirty, ULONG bad)
{
    Hives[i].Hive.DirtyCount = dirty;
    Hives[i].DiskFileBad = bad;
    InsertTailList(&CmpHiveListHead, &Hives[i].HiveList);
}

static int FlushWouldArm(void)
{
    int Armed;
    LONG SavedPending = CmpLazyFlushPending;
    CmpLazyFlushPending = 0;
    CmpLazyFlush();
    Armed = LazyTimerState == TIMER_ARMED;
    if (Armed)
    {
        LazyTimerState = TIMER_NONE;
        CmpLazyFlushPending = SavedPending;
    }
    return Armed;
}

static void DuringWrite(void)
{
    CHECK(CmpLazyWorkItemActive);
    if (SlowWrites == 2)
        CmpLazyFlush();
    --SlowWrites;
    AdvanceTime(30000000LL);
    RunLazyDpc();
    CHECK(!WorkItemQueued);
}
