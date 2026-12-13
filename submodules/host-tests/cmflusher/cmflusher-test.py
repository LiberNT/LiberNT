# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Lazy flusher regression: failed-hive retry starvation, cross-pass scan
#              fairness and the hold release racing a newly published hold
# COPYRIGHT:   Copyright 2026 LiberNT contributors
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile
sys.dont_write_bytecode = True

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

source = (pathlib.Path(args.root) / 'ntos/config/cmflusher.c').read_text()

def definition(name):
    index = source.index('\n' + name + '(')
    start = index
    while True:
        line_start = source.rfind('\n', 0, start) + 1
        line = source[line_start:start].strip()
        if line == '' or line.endswith('*/') or line.endswith(';') or line.endswith('}') or line.startswith('#') or line.startswith('//'):
            break
        start = line_start - 1
    start = start + 1 if source[start] == '\n' else start
    opening = source.index('{', index)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'

PRELUDE = r'''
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
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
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
typedef unsigned long ULONG, *PULONG;
typedef long LONG, *PLONG;
typedef int32_t NTSTATUS;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONG64;
typedef void *PVOID;
typedef void *PKDPC;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Dummy; } KTIMER, *PKTIMER;
typedef struct { int Dummy; } KDPC;
typedef struct { void (*WorkerRoutine)(PVOID); PVOID Parameter; int Queued; } WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;
typedef struct { ULONG HiveFlags; ULONG DirtyCount; } HHIVE_LIGHT;
typedef struct _CMHIVE_LIGHT {
    LIST_ENTRY HiveList;
    HHIVE_LIGHT Hive;
    ULONG DiskFileBad;
    ULONG ReferenceCount;
    BOOLEAN FinalFlushSucceeded;
    int Id;
} CMHIVE, *PCMHIVE;
typedef void (*PKDEFERRED_ROUTINE)(void *, PVOID, PVOID, PVOID);
static const char *Scenario = "setup";
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static BOOLEAN IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
#define CmpLockRegistry() ((void)0)
#define CmpUnlockRegistry() ((void)0)
#define CmpLockRegistryExclusive() ((void)0)
#define ExAcquirePushLockShared(l) ((void)0)
#define ExReleasePushLockShared(l) ((void)0)
#define CmpBeginStarveWriters() ((void)0)
#define CmpEndStarveWriters() ((void)0)
#define CmpFlushSelfHealQueue() ((void)0)
#define CmpRunDownDelayDerefKCBEngine() ((void)0)
#define ExInitializeWorkItem(i, r, p) do { (i)->WorkerRoutine = (r); (i)->Parameter = (p); (i)->Queued = 0; } while (0)
#define InterlockedExchange(p, v) __atomic_exchange_n((volatile LONG *)(p), (LONG)(v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap((volatile LONG *)(p), (LONG)(c), (LONG)(v))
#define InterlockedExchangePointer(p, v) __atomic_exchange_n((volatile PVOID *)(p), (PVOID)(v), __ATOMIC_SEQ_CST)

/*
 * Deterministic race orchestration: the test arms a one-shot injection and the
 * next interesting primitive of the release path runs it. On the unfixed code
 * the release commits with a plain CmpHoldLazyFlush store, so the hook sits in
 * the lvalue of that store; a fixed implementation commits through
 * InterlockedCompareExchange64, so the hook sits there as well. Either way the
 * publication lands in the middle of the release commit, which is the overlap
 * the reviewer asked to cover.
 */
static int InjectArmed, InjectFired;
static void InjectPublish(void);
static int64_t FixtureIce64(volatile int64_t *p, int64_t v, int64_t c) {
    int64_t r = __sync_val_compare_and_swap(p, c, v);
    if (InjectArmed) { InjectArmed = 0; InjectFired = 1; InjectPublish(); }
    return r;
}
#define InterlockedCompareExchange64(p, v, c) FixtureIce64((volatile int64_t *)(p), (int64_t)(v), (int64_t)(c))

/* the hold flag of the unfixed code becomes a hooked cell: arming fires before the store completes */
static BOOLEAN CmpHoldLazyFlushReal;
static BOOLEAN *CmpHoldLazyFlushCell(void) {
    if (InjectArmed) { InjectArmed = 0; InjectFired = 1; InjectPublish(); }
    return &CmpHoldLazyFlushReal;
}
#define CmpHoldLazyFlush (*CmpHoldLazyFlushCell())

/* ----- test hive world: scripted hives with scripted write outcomes ----- */
#define MAXHIVES 16
static CMHIVE Hives[MAXHIVES];
static int HiveCount;
static LIST_ENTRY CmpHiveListHead;
static int CmpHiveListHeadLock;
static BOOLEAN CmpNoWrite;
static BOOLEAN HvShutdownComplete;
/* WriteOutcome[i]: 0 write succeeds, 1 write fails */
static int WriteOutcome[MAXHIVES];
static int FlushAttempts[MAXHIVES];
static int LazyAttempts[MAXHIVES];
static void CmpReferenceHive(PCMHIVE Hive) { Hive->ReferenceCount++; }
static void CmpDereferenceHive(PCMHIVE Hive) { Hive->ReferenceCount--; }
/* The write layer stands in for cmhivemgr.c: a successful write clears the dirt and the bad mark */
static NTSTATUS CmpFlushHiveToDisk(PCMHIVE Hive, BOOLEAN Force) {
    (void)Force;
    FlushAttempts[Hive->Id]++;
    if (WriteOutcome[Hive->Id]) { Hive->DiskFileBad = 1; return STATUS_REGISTRY_IO_FAILED; }
    Hive->DiskFileBad = 0;
    Hive->Hive.DirtyCount = 0;
    Hive->FinalFlushSucceeded = TRUE;
    return STATUS_SUCCESS;
}
static NTSTATUS CmpLazyFlushHive(PCMHIVE Hive) {
    LazyAttempts[Hive->Id]++;
    if (WriteOutcome[Hive->Id]) { Hive->DiskFileBad = 1; return STATUS_REGISTRY_IO_FAILED; }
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
static void KeInitializeTimer(PKTIMER t) { (void)t; }
static void KeInitializeDpc(void *d, void *routine, PVOID ctx) { (void)d; (void)routine; (void)ctx; }
static BOOLEAN KeSetTimer_impl(int *state, LONGLONG *due, int *queued, LARGE_INTEGER Due) {
    *state = TIMER_ARMED;
    *due = Now100ns + (-Due.QuadPart);
    return FALSE;
}
static void AdvanceTime(LONGLONG delta100ns) {
    Now100ns += delta100ns;
    if (LazyTimerState == TIMER_ARMED && Now100ns >= LazyTimerDue) { LazyTimerState = TIMER_EXPIRED; LazyDpcQueued = 1; }
    if (EnableTimerState == TIMER_ARMED && Now100ns >= EnableTimerDue) { EnableTimerState = TIMER_EXPIRED; EnableDpcQueued = 1; }
}
static BOOLEAN KeCancelTimer_lazy(void) { BOOLEAN was = LazyTimerState == TIMER_ARMED; LazyTimerState = TIMER_NONE; return was; }
static BOOLEAN KeCancelTimer_enable(void) { BOOLEAN was = EnableTimerState == TIMER_ARMED; EnableTimerState = TIMER_NONE; return was; }
#define KeQueryInterruptTime() ((ULONGLONG)Now100ns)
static void KeQuerySystemTime(PLARGE_INTEGER Time) { Time->QuadPart = Now100ns; }

/* the work item the lazy DPC posts: run it synchronously when the test asks */
static int WorkItemQueued;
static void ExQueueWorkItem(PWORK_QUEUE_ITEM Item, int Queue) {
    (void)Queue;
    Item->Queued = 1;
    WorkItemQueued = 1;
}

/* DPC routine pointers, filled once the extracted routines are compiled */
static PKDEFERRED_ROUTINE LazyDpcRoutine, EnableDpcRoutine;
'''

# globals the extracted functions expect (file-scope ones included)
GLOBALS = r'''
LONG CmpLazyFlushPending = 0;
ULONG CmpLazyFlushCount = 1;
ULONG CmpLazyFlushHiveCount = CMP_LAZY_FLUSH_HIVES;
ULONG CmpLazyFlushIntervalInSeconds = CMP_LAZY_FLUSH_SECONDS;
KTIMER CmpLazyFlushTimer;
void *CmpLazyFlushDpc;
WORK_QUEUE_ITEM CmpLazyWorkItem;
KTIMER CmpEnableLazyFlushTimer;
void *CmpEnableLazyFlushDpc;
static BOOLEAN CmpFlusherStarted = FALSE;
static LONG CmpLazyWorkItemActive = 0;
BOOLEAN CmpWasSetupBoot = FALSE;
static volatile LONGLONG CmpLazyFlushHoldDeadline;
static volatile LONG64 CmpLazyFlushHoldState;
static PLIST_ENTRY CmpLazyFlushScanHint;
static PLIST_ENTRY CmpLazyFlushRetryHint;
static ULONG CmpLazyFlushRetryQuota;
'''

BODY = r'''
/* timer glue now that the real routines exist */
static BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, void *Dpc) {
    if (Timer == &CmpLazyFlushTimer) { LazyDpcRoutine = (PKDEFERRED_ROUTINE)CmpLazyFlushDpcRoutine; return KeSetTimer_impl(&LazyTimerState, &LazyTimerDue, &LazyDpcQueued, Due); }
    EnableDpcRoutine = (PKDEFERRED_ROUTINE)CmpEnableLazyFlushDpcRoutine;
    return KeSetTimer_impl(&EnableTimerState, &EnableTimerDue, &EnableDpcQueued, Due);
}
static BOOLEAN KeCancelTimer(PKTIMER Timer) {
    if (Timer == &CmpLazyFlushTimer) return KeCancelTimer_lazy();
    return KeCancelTimer_enable();
}
static void RunLazyDpc(void) {
    if (!LazyDpcQueued) return;
    LazyDpcQueued = 0;
    CmpLazyFlushDpcRoutine(NULL, NULL, NULL, NULL);
}
static void RunEnableDpc(void) {
    if (!EnableDpcQueued) return;
    EnableDpcQueued = 0;
    CmpEnableLazyFlushDpcRoutine(NULL, NULL, NULL, NULL);
}
static void RunWorkerIfQueued(void) {
    if (!WorkItemQueued) return;
    WorkItemQueued = 0;
    CmpLazyWorkItem.Queued = 0;
    CmpLazyWorkItem.WorkerRoutine(CmpLazyWorkItem.Parameter);
}

/* the injection republishes the hold, as setup would while a release is committing */
static void InjectPublish(void) {
    CmSetLazyFlushState(FALSE);
}

static void ResetWorld(void) {
    int i;
    InitializeListHead(&CmpHiveListHead);
    for (i = 0; i < MAXHIVES; i++) {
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
    CmpHoldLazyFlushReal = FALSE;
    CmpLazyFlushHoldDeadline = 0;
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
    Now100ns = 1000000000LL;
}
static void AddHive(int i, ULONG dirty, ULONG bad) {
    Hives[i].Hive.DirtyCount = dirty;
    Hives[i].DiskFileBad = bad;
    InsertTailList(&CmpHiveListHead, &Hives[i].HiveList);
}

/*
 * Black-box probe shared by every implementation shape: whether a dirty-cell
 * notification right now would arm the lazy flush timer. The probe restores
 * the machine so the scenario can go on afterwards.
 */
static int FlushWouldArm(void) {
    int Armed;
    LONG SavedPending = CmpLazyFlushPending;
    CmpLazyFlushPending = 0;
    CmpLazyFlush();
    Armed = LazyTimerState == TIMER_ARMED;
    if (Armed) {
        LazyTimerState = TIMER_NONE;
        CmpLazyFlushPending = SavedPending;
    }
    return Armed;
}

int main(void) {
    int i, Pass;

    /*
     * Two hives whose files failed: the first keeps failing, the second would
     * write fine now. A healthy dirty hive sits behind them. A lazy pass must
     * flush the healthy one and retry BOTH failed ones: the second proves its
     * recovery and clears its bad mark.
     */
    Scenario = "a write error of one hive does not block the recovered second";
    ResetWorld();
    AddHive(0, 5, 1);   /* bad, writes still fail */
    AddHive(1, 5, 1);   /* bad, but the disk is back: writes succeed */
    AddHive(2, 5, 0);   /* healthy and dirty */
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
    for (i = 0; i < 8; i++) {
        AddHive(i, 5, 1);   /* bad, writes keep failing */
        WriteOutcome[i] = 1;
    }
    AddHive(8, 5, 1);       /* bad, but the disk is back: writes succeed */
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
    for (i = 0; i < 7; i++) {
        AddHive(i, 5, 0);   /* healthy, re-dirtied before every pass */
        WriteOutcome[i] = 0;
    }
    AddHive(7, 5, 1);       /* bad, but the disk is back: writes succeed */
    WriteOutcome[7] = 0;
    Hives[7].DiskFileBad = 1;
    for (Pass = 0; Pass < 8; Pass++) {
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
    for (i = 0; i < 7; i++) {
        AddHive(i, 5, 0);       /* first healthy batch, re-dirtied every pass */
        WriteOutcome[i] = 0;
    }
    AddHive(7, 5, 1);           /* bad, but the disk is back: writes succeed */
    WriteOutcome[7] = 0;
    for (i = 8; i < 15; i++) {
        AddHive(i, 5, 0);       /* second healthy batch, re-dirtied every pass */
        WriteOutcome[i] = 0;
    }
    for (Pass = 0; Pass < 16; Pass++) {
        for (i = 0; i < 15; i++) {
            if (i == 7) continue;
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
'''

# forward declarations the glue needs, then the extracted implementation
ORDER = ['CmpReadLazyFlushHoldState', 'CmpWriteLazyFlushHoldState', 'CmpLazyFlushIsHeld',
         'CmpDoFlushNextHive', 'CmpLazyFlushWorker', 'CmpLazyFlushDpcRoutine',
         'CmpEnableLazyFlushDpcRoutine', 'CmpLazyFlush', 'CmSetLazyFlushState',
         'CmpDoFlushAll', 'CmpCmdInit', 'CmpShutdownWorkers', 'CmShutdownSystem']
fwd = 'VOID NTAPI CmpLazyFlushWorker(PVOID Parameter);\nVOID NTAPI CmpLazyFlush(VOID);\n'
fwd += 'VOID NTAPI CmSetLazyFlushState(BOOLEAN Enable);\n'
fwd += 'void CmpLazyFlushDpcRoutine(void *, PVOID, PVOID, PVOID);\n'
fwd += 'void CmpEnableLazyFlushDpcRoutine(void *, PVOID, PVOID, PVOID);\n'
fwd += 'static BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, void *Dpc);\n'
fwd += 'static BOOLEAN KeCancelTimer(PKTIMER Timer);\n'
fwd += 'static void InjectPublish(void);\n'
# KDEFERRED_ROUTINE typedef form used by the source: supply compatible prototypes
extracted = ''
for name in ORDER:
    try:
        extracted += definition(name) + '\n'
    except ValueError:
        pass

# packing constants of the hold state word, when the implementation defines them
constants = ''.join(line + '\n' for line in source.splitlines()
                    if re.match(r'#define CMP_LAZY_FLUSH_(HELD|TIME_MASK|HELD_FOREVER)\b', line))

fixture = PRELUDE + GLOBALS + constants + fwd + extracted + BODY

with tempfile.TemporaryDirectory(prefix='cmflusher-') as tmp:
    path = pathlib.Path(tmp)
    (path / 'test.c').write_text(fixture)
    compile_result = subprocess.run(
        [args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Wno-unused-parameter',
         '-Wno-unused-function', '-Wno-unused-variable', '-Wno-sign-compare',
         str(path / 'test.c'), '-o', str(path / 'test')],
        capture_output=True, text=True)
    if compile_result.returncode != 0:
        print(compile_result.stderr[-4000:])
        sys.exit(2)
    run_result = subprocess.run([str(path / 'test')], capture_output=True, text=True, timeout=10)
    sys.stdout.write(run_result.stdout)
    sys.stderr.write(run_result.stderr)
    sys.exit(run_result.returncode)
