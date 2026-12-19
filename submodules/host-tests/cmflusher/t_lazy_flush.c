/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify lazy registry writeback with a virtual clock and scripted hive failures
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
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
static BOOLEAN IsListEmpty(PLIST_ENTRY h)
{
    return h->Flink == h;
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
#define InterlockedExchangePointer(p, v)                                                                     \
    (void)__atomic_exchange_n((volatile PVOID *)(p), (PVOID)(v), __ATOMIC_SEQ_CST)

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

/* ----- test hive world: scripted hives with scripted write outcomes ----- */
#define MAXHIVES 16
static CMHIVE Hives[MAXHIVES];
static LIST_ENTRY CmpHiveListHead;
static BOOLEAN CmpNoWrite;
static BOOLEAN HvShutdownComplete;
/* WriteOutcome[i]: 0 write succeeds, 1 write fails */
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
/* The write layer stands in for cmhivemgr.c: a successful write clears the dirt and the bad mark */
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

/* ----- virtual clock and timer machine ----- */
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

/* the work item the lazy DPC posts: run it synchronously when the test asks */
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

/* the worker's first act after its stop check; the test can end the registry there */
static int SelfHealRuns;
static int ShutdownInsideWorker;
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

/* timer glue now that the real routines exist */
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

/* the injection republishes the hold, as setup would while a release is committing */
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
    CmpLazyFlushRetryHint = NULL;
    SlowWrites = 0;
    CmpLazyFlushHoldState = 0;
    CmpLazyFlushScanHint = NULL;
    CmpLazyFlushPending = 0;
    CmpLazyWorkItemActive = 0;
    CmpFlusherStarted = TRUE;
    CmpNoWrite = FALSE;
    LazyTimerState = EnableTimerState = TIMER_NONE;
    LazyDpcQueued = EnableDpcQueued = 0;
    WorkItemQueued = 0;
    InjectArmed = InjectFired = 0;
    SelfHealRuns = 0;
    ShutdownInsideWorker = 0;
    HvShutdownComplete = FALSE;
    Now100ns = 1000000000LL;
}
static void AddHive(int i, ULONG dirty, ULONG bad)
{
    Hives[i].Hive.DirtyCount = dirty;
    Hives[i].DiskFileBad = bad;
    InsertTailList(&CmpHiveListHead, &Hives[i].HiveList);
}

/*
 * Black-box probe shared by every implementation shape: whether a dirty-cell
 * notification right now would arm the lazy flush timer. The probe restores
 * the machine so the scenario can go on afterwards.
 */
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

int main(void)
{
    int i, Pass;

    Scenario = "timer expires during the second slow failed write";
    ResetWorld();
    CmpCmdInit(FALSE);
    CmSetLazyFlushState(TRUE);
    AddHive(0, 1, 0);
    AddHive(1, 1, 0);
    WriteOutcome[0] = WriteOutcome[1] = 1;
    SlowWrites = 2;
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    RunWorkerIfQueued();
    CHECK(SlowWrites == 0);
    CHECK(!CmpLazyWorkItemActive);
    CHECK(CmpLazyFlushPending);
    CHECK(LazyTimerState == TIMER_ARMED);
    WriteOutcome[0] = WriteOutcome[1] = 0;
    AdvanceTime(50000000LL);
    RunLazyDpc();
    CHECK(WorkItemQueued);
    RunWorkerIfQueued();
    CHECK(!Hives[0].Hive.DirtyCount && !Hives[1].Hive.DirtyCount);
    CHECK(LazyAttempts[0] == 2 && LazyAttempts[1] == 2);
    AdvanceTime(50000000LL);
    RunLazyDpc();
    RunWorkerIfQueued();
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);
    CHECK(LazyTimerState != TIMER_ARMED);

    Scenario = "shutdown overlaps publication of the busy worker retry";
    ResetWorld();
    CmpLazyWorkItemActive = 1;
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    ShutdownCompleted = 0;
    ShutdownAtPublication = 1;
    RunLazyDpc();
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(LazyTimerState != TIMER_ARMED);
    CHECK(!CmpLazyFlushPending && !WorkItemQueued);
    CHECK(!HeldLock && !ShutdownWaiter);

    Scenario = "shutdown overlaps publication of a delayed enable";
    ResetWorld();
    ShutdownCompleted = 0;
    ShutdownAtPublication = 1;
    CmSetLazyFlushState(FALSE);
    CHECK(ShutdownCompleted == 1 && !CmpFlusherStarted);
    CHECK(EnableTimerState != TIMER_ARMED);
    CHECK(!HeldLock && !ShutdownWaiter);

    Scenario = "shutdown before queued expiry while worker is idle";
    ResetWorld();
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    CmpShutdownWorkers();
    RunLazyDpc();
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);

    Scenario = "shutdown prevents a late busy DPC from rearming";
    ResetWorld();
    CmpLazyWorkItemActive = 1;
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    CmpShutdownWorkers();
    RunLazyDpc();
    CHECK(!CmpLazyFlushPending && !WorkItemQueued);
    CHECK(LazyTimerState != TIMER_ARMED);

    /* the disk fails the last flush; the worker the lazy DPC queued earlier runs after it */
    Scenario = "a worker queued before shutdown writes nothing after the last flush";
    ResetWorld();
    AddHive(0, 1, 0);
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    CHECK(WorkItemQueued);
    CmpShutdownWorkers();
    WriteOutcome[0] = 1;
    CHECK(!CmpDoFlushAll(TRUE));
    HvShutdownComplete = TRUE;
    WriteOutcome[0] = 0;
    RunWorkerIfQueued();
    CHECK(LazyAttempts[0] == 0 && SelfHealRuns == 0);
    CHECK(FlushAttempts[0] == 1 && Hives[0].Hive.DirtyCount == 1);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);

    /* the worker passed its stop check, then the registry ended before its first write */
    Scenario = "a worker begun before shutdown writes nothing after the last flush";
    ResetWorld();
    AddHive(0, 1, 0);
    CmpLazyFlush();
    AdvanceTime(50000000LL);
    RunLazyDpc();
    ShutdownInsideWorker = 1;
    RunWorkerIfQueued();
    CHECK(LazyAttempts[0] == 0 && SelfHealRuns == 1);
    CHECK(Hives[0].Hive.DirtyCount == 1);
    CHECK(!CmpLazyFlushPending && !CmpLazyWorkItemActive && !WorkItemQueued);
    CHECK(LazyTimerState != TIMER_ARMED);

    /*
     * Two hives whose files failed: the first keeps failing, the second would
     * write fine now. A healthy dirty hive sits behind them. A lazy pass must
     * flush the healthy one and retry BOTH failed ones: the second proves its
     * recovery and clears its bad mark.
     */
    Scenario = "a write error of one hive does not block the recovered second";
    ResetWorld();
    AddHive(0, 5, 1); /* bad, writes still fail */
    AddHive(1, 5, 1); /* bad, but the disk is back: writes succeed */
    AddHive(2, 5, 0); /* healthy and dirty */
    WriteOutcome[0] = 1;
    WriteOutcome[1] = 0;
    CmpLazyFlushWorker(NULL);
    CHECK(FlushAttempts[2] + LazyAttempts[2] > 0);
    CHECK(Hives[2].Hive.DirtyCount == 0);
    CHECK(FlushAttempts[1] + LazyAttempts[1] > 0);
    CHECK(Hives[1].DiskFileBad == 0);

    /*
     * More persistently failing hives than the per-pass limit, and the hive
     * behind them has its disk back. Passes that always start at the list head
     * spend the whole budget on the leading failures, so the recovered hive is
     * never retried; progress carried across passes reaches it.
     */
    Scenario = "a recovered hive behind more failing hives than the pass limit is retried";
    ResetWorld();
    for (i = 0; i < 8; i++)
    {
        AddHive(i, 5, 1); /* bad, writes keep failing */
        WriteOutcome[i] = 1;
    }
    AddHive(8, 5, 1); /* bad, but the disk is back: writes succeed */
    WriteOutcome[8] = 0;
    for (Pass = 0; Pass < 4; Pass++)
        CmpLazyFlushWorker(NULL);
    CHECK(FlushAttempts[8] + LazyAttempts[8] > 0);
    CHECK(Hives[8].DiskFileBad == 0);

    /*
     * Steady writes: seven healthy hives are dirty again at the start of every
     * pass, exactly filling the per-pass budget, while one previously failed
     * hive behind them has its disk back. Preferring healthy hives alone leaves
     * the retry waiting forever; the retry class must still progress within a
     * bounded number of passes.
     */
    Scenario = "a recovered hive progresses under steady healthy writes";
    ResetWorld();
    for (i = 0; i < 7; i++)
    {
        AddHive(i, 5, 0); /* healthy, re-dirtied before every pass */
        WriteOutcome[i] = 0;
    }
    AddHive(7, 5, 1); /* bad, but the disk is back: writes succeed */
    WriteOutcome[7] = 0;
    Hives[7].DiskFileBad = 1;
    for (Pass = 0; Pass < 8; Pass++)
    {
        for (i = 0; i < 7; i++)
            Hives[i].Hive.DirtyCount = 5;
        CmpLazyFlushWorker(NULL);
    }
    CHECK(FlushAttempts[7] + LazyAttempts[7] > 0);
    CHECK(Hives[7].DiskFileBad == 0);

    /*
     * Fourteen healthy hives re-dirtied at the start of every pass with one
     * recovered hive sitting BETWEEN the two seven-hive batches. A retry pass
     * can spend its whole budget before reaching the middle hive, so the
     * retry class must hold a bounded share of the pass regardless of where
     * the failed hive sits.
     */
    Scenario = "a recovered hive between two healthy batches progresses";
    ResetWorld();
    for (i = 0; i < 7; i++)
    {
        AddHive(i, 5, 0); /* first healthy batch, re-dirtied every pass */
        WriteOutcome[i] = 0;
    }
    AddHive(7, 5, 1); /* bad, but the disk is back: writes succeed */
    WriteOutcome[7] = 0;
    for (i = 8; i < 15; i++)
    {
        AddHive(i, 5, 0); /* second healthy batch, re-dirtied every pass */
        WriteOutcome[i] = 0;
    }
    for (Pass = 0; Pass < 16; Pass++)
    {
        for (i = 0; i < 15; i++)
        {
            if (i == 7)
                continue;
            Hives[i].Hive.DirtyCount = 5;
        }
        CmpLazyFlushWorker(NULL);
    }
    CHECK(FlushAttempts[7] + LazyAttempts[7] > 0);
    CHECK(Hives[7].DiskFileBad == 0);

    /*
     * A hold is published and its timer expires, but before the queued callback
     * runs a NEW hold is published. The stale callback must not lift the new hold,
     * and the hold must release once its own deadline passes.
     */
    Scenario = "a stale enable-timer callback does not clear the newer hold";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    /* a newer hold is published before the stale callback runs */
    CmSetLazyFlushState(FALSE);
    /* the stale callback runs now: the new hold must survive */
    RunEnableDpc();
    CHECK(FlushWouldArm() == 0);
    /* and when the new hold's own time comes, the flush is released */
    CHECK(EnableTimerState == TIMER_ARMED);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    RunEnableDpc();
    CHECK(FlushWouldArm() == 1);

    /*
     * The overlap the deadline alone cannot close: the release of the expired
     * hold is already committing when a newer hold is published. The injection
     * republishes the hold in the middle of the release commit; the new hold
     * must survive either ordering.
     */
    Scenario = "a hold published while a release commit is in flight survives";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    InjectArmed = 1;
    RunEnableDpc();
    CHECK(InjectFired == 1);
    CHECK(FlushWouldArm() == 0);
    /* the republished hold still releases at its own deadline */
    CHECK(EnableTimerState == TIMER_ARMED);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    RunEnableDpc();
    CHECK(FlushWouldArm() == 1);

    Scenario = "a persistent retry cannot restart the healthy scan each pass";
    ResetWorld();
    AddHive(0, 1, 1);
    WriteOutcome[0] = 1;
    for (i = 1; i <= CMP_LAZY_FLUSH_HIVES; i++)
        AddHive(i, 1, 0);
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (i = 1; i < CMP_LAZY_FLUSH_HIVES; i++)
            Hives[i].Hive.DirtyCount = 1;
        CmpLazyFlushWorker(NULL);
    }
    CHECK(LazyAttempts[0] == 2);
    CHECK(Hives[CMP_LAZY_FLUSH_HIVES].Hive.DirtyCount == 0);

    /* plain path: one hold, expiry, release */
    Scenario = "a single hold is released when its timer expires";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    AdvanceTime(11LL * 10000000LL);
    CHECK(EnableDpcQueued == 1);
    RunEnableDpc();
    CHECK(FlushWouldArm() == 1);

    /* an explicit enable releases the hold without waiting for the deadline */
    Scenario = "an explicit enable releases the hold at once";
    ResetWorld();
    CmSetLazyFlushState(FALSE);
    CHECK(FlushWouldArm() == 0);
    CmSetLazyFlushState(TRUE);
    CHECK(FlushWouldArm() == 1);

    printf("cmflusher-test: all scenarios pass\n");
    return 0;
}
