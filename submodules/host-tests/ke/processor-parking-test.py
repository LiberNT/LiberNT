# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A thread that keeps one efficiency processor busy gets the performance processors unparked
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import ke_procset_fixture

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'ntos/ke/cpuctrl.c').read_text()


def function(name):
    start = source.index('\n' + name + '(')
    end = source.index('\n}\n', start) + 3
    return 'static VOID' + source[start:end]


constants = '\n'.join(re.findall(r'^#define KI_PARKING_.*$', source, re.M))
mode = re.search(r'typedef enum _KI_PARKING_TIMER_MODE.*?KI_PARKING_TIMER_MODE;', source, re.S).group(0)
sample = re.search(r'typedef struct _KI_PARKING_SAMPLE.*?PKI_PARKING_SAMPLE;', source, re.S).group(0)
functions = '\n'.join(function(name) for name in (
    'KiCheckProcessorUnpark', 'KiParkingReadSample', 'KiParkingResetSamples', 'KiParkingSampleLoad', 'KiArmParkingTimer',
    'KiParkingDpcRoutine'))

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define NTAPI
#define FASTCALL
#define TRUE 1
#define FALSE 0
#define DISPATCH_LEVEL 2
#define _In_
#define _In_opt_
#define _Out_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); Failures++; } } while (0)
#define ASSERT(x) do { if (!(x)) { printf("%s:%d: assertion %s failed\n", Scenario, __LINE__, #x); exit(2); } } while (0)
#define DPRINT1(...) ((void)0)
#define InterlockedCompareExchange(p, v, c) __sync_val_compare_and_swap((p), (c), (v))
#define InterlockedCompareExchange64(p, v, c) __sync_val_compare_and_swap((p), (c), (v))
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedExchange64(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
typedef unsigned char BOOLEAN;
typedef int LONG;
typedef unsigned ULONG, *PULONG;
typedef long long LONG64, LONGLONG;
typedef unsigned long long ULONG64, KAFFINITY;
typedef void *PVOID;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { ULONG64 CycleTime; BOOLEAN Efficiency; } KTHREAD, *PKTHREAD;
typedef struct { ULONG Number; ULONG64 CycleTime, StartCycles; PKTHREAD IdleThread, CurrentThread; } KPRCB, *PKPRCB;
typedef struct { BOOLEAN Queued; } KDPC, *PKDPC;
typedef struct { BOOLEAN Set; LONG Period; } KTIMER;
''' + ke_procset_fixture.SHIM + r'''
#define PROCESSORS 22
#define PERFORMANCE_SET 0x000FFFULL
#define EFFICIENT_SET 0x3FF000ULL
#define FIRST_EFFICIENT 12
static const char *Scenario;
static int Failures;
static KPRCB Prcbs[PROCESSORS];
static KTHREAD IdleThreads[PROCESSORS];
static PKPRCB KiProcessorBlock[KE_MAXIMUM_PROCESSORS];
static KAFFINITY KiIdleSummary[KE_MAXIMUM_GROUPS], Affinity[KE_MAXIMUM_GROUPS];
static KAFFINITY KiHeteroEfficientSet[KE_MAXIMUM_GROUPS], KiHeteroPerformanceSet[KE_MAXIMUM_GROUPS];
static KAFFINITY KiHeteroParkedSet[KE_MAXIMUM_GROUPS], Published;
static PKPRCB KiParkingLockOwner;
static KTIMER KiParkingTimer;
static KDPC KiParkingTimerDpc, KiParkingUnparkDpc;
static volatile LONG KiParkingUnparkCheckPending, KiParkingContained;
static volatile LONG64 KiParkingHintHoldoff;
static ULONG64 KiParkingSampleTime, Time, Counter;
static KTHREAD Runner;
static ULONG KiParkingQuietIntervals;
@CONSTANTS@
@MODE@
@SAMPLE@
static KI_PARKING_TIMER_MODE KiParkingTimerMode;
static KI_PARKING_SAMPLE KiParkingSamples[KE_MAXIMUM_PROCESSORS];
static ULONG KeGetCurrentIrql(void) { return DISPATCH_LEVEL; }
static PKPRCB KeGetCurrentPrcb(void) { return &Prcbs[FIRST_EFFICIENT]; }
static ULONG64 KeQueryInterruptTime(void) { return Time; }
static ULONG64 KiReadCycleCounter(void) { return Counter; }
static void KeMemoryBarrier(void) { }
static KAFFINITY *KiThreadAffinity(PKTHREAD Thread) { (void)Thread; return Affinity; }
static BOOLEAN KiThreadPrefersEfficiency(PKTHREAD Thread) { return Thread->Efficiency; }
static BOOLEAN KiAndProcessorSets(KAFFINITY *To, const KAFFINITY *A, const KAFFINITY *B) { return (To[0] = A[0] & B[0]) != 0; }
static BOOLEAN KiDoProcessorSetsIntersect(const KAFFINITY *A, const KAFFINITY *B) { return (A[0] & B[0]) != 0; }
static BOOLEAN KiIsProcessorSetEmpty(const KAFFINITY *Set) { return Set[0] == 0; }
static ULONG KiCountProcessorSet(const KAFFINITY *Set) { return (ULONG)__builtin_popcountll(Set[0]); }
static void KiGetNonParkedProcessorSet(KAFFINITY *Set) { Set[0] = KeActiveProcessors.Bitmap[0] & ~Published; }
static BOOLEAN KiFindProcessorInSet(const KAFFINITY *Set, ULONG From, PULONG Processor) {
    KAFFINITY Rest = Set[0] & (~0ULL << From);
    if (!Rest) return FALSE;
    *Processor = (ULONG)__builtin_ctzll(Rest);
    return TRUE;
}
static void KiAcquireParkingLock(void) { ASSERT(!KiParkingLockOwner); KiParkingLockOwner = KeGetCurrentPrcb(); }
static void KiReleaseParkingLock(void) { ASSERT(KiParkingLockOwner); KiParkingLockOwner = NULL; }
static BOOLEAN KeInsertQueueDpc(PKDPC Dpc, PVOID A, PVOID B) { (void)A; (void)B; ASSERT(!Dpc->Queued); return Dpc->Queued = TRUE; }
static BOOLEAN KeSetTimerEx(KTIMER *Timer, LARGE_INTEGER DueTime, LONG Period, PKDPC Dpc) {
    BOOLEAN Old = Timer->Set;
    ASSERT(DueTime.QuadPart == -(LONGLONG)KI_PARKING_PERIOD_MS * 10000 && Dpc == &KiParkingTimerDpc);
    Timer->Set = TRUE; Timer->Period = Period; return Old;
}
static void KeCancelTimer(KTIMER *Timer) { Timer->Set = FALSE; }
static void KiPublishParkedProcessors(void) { ASSERT(KiParkingLockOwner); Published = KiHeteroParkedSet[0]; }
@FUNCTIONS@

static void Start(const char *Name, BOOLEAN Parked) {
    ULONG i;
    Scenario = Name;
    memset(Prcbs, 0, sizeof(Prcbs)); memset(IdleThreads, 0, sizeof(IdleThreads));
    memset(&KiParkingTimer, 0, sizeof(KiParkingTimer)); KiParkingUnparkDpc.Queued = FALSE;
    for (i = 0; i < PROCESSORS; i++) {
        Prcbs[i].Number = i; Prcbs[i].IdleThread = Prcbs[i].CurrentThread = &IdleThreads[i]; KiProcessorBlock[i] = &Prcbs[i];
        Prcbs[i].StartCycles = Counter;
    }
    KeActiveProcessors.Bitmap[0] = Affinity[0] = PERFORMANCE_SET | EFFICIENT_SET;
    KiHeteroPerformanceSet[0] = PERFORMANCE_SET; KiHeteroEfficientSet[0] = EFFICIENT_SET;
    KiHeteroParkedSet[0] = Published = Parked ? PERFORMANCE_SET : 0;
    KiParkingContained = Parked; KiParkingUnparkCheckPending = 0; KiParkingHintHoldoff = 0;
    KiParkingTimerMode = KiParkingTimerIdle; KiParkingQuietIntervals = 0;
    Time = 1000000000;
    if (!Parked) { KiAcquireParkingLock(); KiArmParkingTimer(KiParkingTimerSampling, Time); KiReleaseParkingLock(); }
}

static void TimerTick(void) {
    Time += KI_PARKING_PERIOD_MS * 10000;
    if (KiParkingTimer.Set) {
        if (!KiParkingTimer.Period) KiParkingTimer.Set = FALSE;
        KiParkingDpcRoutine(&KiParkingTimerDpc, NULL, NULL, NULL);
    }
}

/* One sampling period goes by: Count processors from First on are busy for Percent of it, the others idle */
static void Period(ULONG First, ULONG Count, ULONG Percent) {
    ULONG i;
    Counter += 100000;
    for (i = 0; i < PROCESSORS; i++) {
        BOOLEAN Busy = (i >= First) && (i < First + Count);
        Prcbs[i].CycleTime += 100000;
        Prcbs[i].StartCycles = Counter;
        IdleThreads[i].CycleTime += Busy ? 1000 * (100 - Percent) : 100000;
    }
    TimerTick();
}

/* A period in which one processor starts a thread or goes idle after Cycles of it, and every other one stays as it is */
static void PeriodWithSwitch(ULONG Processor, PKTHREAD Next, ULONG Cycles) {
    PKPRCB Prcb = &Prcbs[Processor];
    ULONG64 Charge = Counter + Cycles - Prcb->StartCycles;
    Prcb->CurrentThread->CycleTime += Charge;
    Prcb->CycleTime += Charge;
    Prcb->StartCycles = Counter + Cycles;
    Prcb->CurrentThread = Next;
    Counter += 100000;
    TimerTick();
}
/* The quantum of a thread that never waits ends on an efficiency processor while the others are idle */
static void QuantumEnd(BOOLEAN Efficiency) {
    KTHREAD Thread = {0, Efficiency};
    KiIdleSummary[0] = (EFFICIENT_SET & ~(1ULL << FIRST_EFFICIENT)) | PERFORMANCE_SET;
    KiCheckProcessorUnpark(&Thread);
    if (KiParkingUnparkDpc.Queued) {
        KiParkingUnparkDpc.Queued = FALSE;
        KiParkingDpcRoutine(&KiParkingUnparkDpc, NULL, NULL, NULL);
    }
}

int main(void) {
    ULONG i;

    Start("one busy thread", TRUE);
    QuantumEnd(FALSE);
    Period(FIRST_EFFICIENT, 1, 100);
    CHECK(Published == 0);
    CHECK(KiParkingUnparkCheckPending == 0);
    /* The thread moves to a performance processor, which then has to stay available to it */
    for (i = 0; i < 4 * KI_PARKING_CONTAIN_INTERVALS; i++) Period(0, 1, 100);
    CHECK(Published == 0);
    for (i = 0; i < KI_PARKING_CONTAIN_INTERVALS; i++) Period(0, 0, 0);
    CHECK(Published == PERFORMANCE_SET);

    Start("increase threshold reached", TRUE);
    QuantumEnd(FALSE);
    Period(FIRST_EFFICIENT, 1, 60);
    CHECK(Published == 0);

    Start("below the increase threshold", TRUE);
    QuantumEnd(FALSE);
    Period(FIRST_EFFICIENT, 1, 59);
    CHECK(Published == PERFORMANCE_SET);
    CHECK(KiParkingUnparkCheckPending == 0);

    Start("busy EcoQoS thread", TRUE);
    QuantumEnd(TRUE);
    Period(FIRST_EFFICIENT, 1, 100);
    CHECK(Published == PERFORMANCE_SET);

    Start("busy efficiency processor while sampling", FALSE);
    for (i = 0; i < 4 * KI_PARKING_CONTAIN_INTERVALS; i++) Period(FIRST_EFFICIENT, 1, 25);
    CHECK(Published == 0);

    Start("light load on every efficiency processor", FALSE);
    for (i = 0; i < KI_PARKING_CONTAIN_INTERVALS; i++) Period(FIRST_EFFICIENT, 10, 24);
    CHECK(Published == PERFORMANCE_SET);

    /* A processor is charged when it switches threads: neither the idle time since then nor a turn in progress is */
    Start("a thread that stops right after its quantum", TRUE);
    Prcbs[FIRST_EFFICIENT].CurrentThread = &Runner;
    QuantumEnd(FALSE);
    PeriodWithSwitch(FIRST_EFFICIENT, &IdleThreads[FIRST_EFFICIENT], 2000);
    CHECK(Published == PERFORMANCE_SET);

    Start("a thread that never stops", FALSE);
    PeriodWithSwitch(0, &Runner, 0);
    for (i = 0; i < 4 * KI_PARKING_CONTAIN_INTERVALS; i++) { Counter += 100000; TimerTick(); }
    CHECK(Published == 0);
    PeriodWithSwitch(0, &IdleThreads[0], 0);
    for (i = 0; i < KI_PARKING_CONTAIN_INTERVALS; i++) { Counter += 100000; TimerTick(); }
    CHECK(Published == PERFORMANCE_SET);

    Start("idle machine", FALSE);
    for (i = 0; i < KI_PARKING_CONTAIN_INTERVALS - 1; i++) Period(0, 0, 0);
    CHECK(Published == 0);
    Period(0, 0, 0);
    CHECK(Published == PERFORMANCE_SET);
    return Failures != 0;
}
'''
for key, text in (('CONSTANTS', constants), ('MODE', mode), ('SAMPLE', sample), ('FUNCTIONS', functions)):
    fixture = fixture.replace('@' + key + '@', text)
with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-function', '-fsanitize=undefined',
                    '-fno-sanitize-recover=all', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
