/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor that balances takes the thread that waited longest, wherever it is queued
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/schedule.c"
#include <hostrt.h>
#include <stdlib.h>

#define CPUS 4

/* The kernel data this file reads lives in other files: give it its boot values */
PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
KAFFINITY KiHeteroPerformanceSet[KE_MAXIMUM_GROUPS];
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = CPUS;
ULONG KiCyclesPerClockQuantum;
volatile KSYSTEM_TIME KeTickCount;
BOOLEAN SmpDbgEnabled;

/* No parked processors and no processors of a second kind */
VOID FASTCALL KiGetNonParkedProcessorSet(KAFFINITY *NonParkedSet) { KiCopyProcessorSet(NonParkedSet, KeActiveProcessors.Bitmap); }
VOID FASTCALL KiHeteroPreferredProcessorSet(PKTHREAD Thread, KAFFINITY *ProcessorSet) { (void)Thread; (void)ProcessorSet; }
VOID FASTCALL KiCheckProcessorUnpark(PKTHREAD Thread) { (void)Thread; }
BOOLEAN FASTCALL KiIsDpcThreadBusy(PKPRCB Prcb, PKTHREAD Thread) { (void)Prcb; (void)Thread; return FALSE; }
BOOLEAN FASTCALL KiShouldVacateProcessor(PKTHREAD Thread, PKPRCB Prcb) { (void)Thread; (void)Prcb; return FALSE; }

/* The switch itself is the processor block's business: by now it names the thread that runs next */
BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD CurrentThread) { (void)WaitIrql; (void)CurrentThread; return FALSE; }

static KIPCR Pcr[CPUS];
static KTHREAD Idle[CPUS], Busy[CPUS];
static KTHREAD Crowd[KI_BALANCE_SCAN_LIMIT];
static PLONG ReleaseWatch;
static ULONG Preempting;

/* Every processor of the test may run the thread */
static VOID AllowAll(PKTHREAD Thread)
{
    ULONG Cpu;

#ifdef KTHREAD_AFFINITY_EX
    KiAttachThreadAffinity(Thread, calloc(1, sizeof(KI_THREAD_AFFINITY)));
#endif
    KiClearProcessorSet(KiThreadAffinity(Thread));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
        KiAddProcessorToSet(KiThreadAffinity(Thread), Cpu);
}

static VOID Reset(VOID)
{
    ULONG Cpu, Level;

    RtlZeroMemory(Pcr, sizeof(Pcr));
    RtlZeroMemory(Idle, sizeof(Idle));
    RtlZeroMemory(Busy, sizeof(Busy));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
    {
        PKPRCB Prcb = &Pcr[Cpu].Prcb;

        Pcr[Cpu].Self = (PKPCR)&Pcr[Cpu];
        Pcr[Cpu].CurrentPrcb = Prcb;
        Prcb->Number = Cpu;
        for (Level = 0; Level < MAXIMUM_PRIORITY; Level++)
            InitializeListHead(&Prcb->DispatcherReadyListHead[Level]);
        Prcb->IdleThread = &Idle[Cpu];
        Busy[Cpu].Priority = 8;
        Busy[Cpu].BasePriority = 8;
        Busy[Cpu].State = Running;
        Busy[Cpu].QuantumReset = 6;
        AllowAll(&Busy[Cpu]);
        Prcb->CurrentThread = &Busy[Cpu];
        KiProcessorBlock[Cpu] = Prcb;
        KiAddProcessorToSet(KeActiveProcessors.Bitmap, Cpu);
    }
    KeNumberProcessors = CPUS;
    KeTickCount.LowPart = 1000;
    ReleaseWatch = NULL;
    Preempting = 0;
    HostUseProcessorBlock(&Pcr[1]);
    HostIrql = DISPATCH_LEVEL;
}

/* A thread made ready on a processor some ticks ago, the way the dispatcher queues it */
static VOID Queue(PKTHREAD Thread, ULONG Cpu, KPRIORITY Priority, ULONG Age)
{
    PKPRCB Prcb = &Pcr[Cpu].Prcb;

    RtlZeroMemory(Thread, sizeof(*Thread));
    Thread->Priority = (SCHAR)Priority;
    Thread->BasePriority = (SCHAR)Priority;
    AllowAll(Thread);
    Thread->State = Ready;
    Thread->NextProcessor = Cpu;
    Thread->WaitTime = KeTickCount.LowPart - Age;
    InsertTailList(&Prcb->DispatcherReadyListHead[Priority], &Thread->WaitListEntry);
    Prcb->ReadySummary |= PRIORITY_MASK(Priority);
}

static VOID PinTo(PKTHREAD Thread, ULONG Cpu)
{
    KiClearProcessorSet(KiThreadAffinity(Thread));
    KiAddProcessorToSet(KiThreadAffinity(Thread), Cpu);
}

/* Releasing the watched lock lets processor 3 preempt threads onto the head of its queue before the balancer comes back */
LONG _InterlockedAnd(LONG volatile *Target, LONG Value)
{
    ULONG Index;

    if ((Target == ReleaseWatch) && (Preempting != 0))
    {
        ReleaseWatch = NULL;
        for (Index = 0; Index < Preempting; Index++)
        {
            Queue(&Crowd[Index], 3, 8, 0);
            RemoveEntryList(&Crowd[Index].WaitListEntry);
            InsertHeadList(&Pcr[3].Prcb.DispatcherReadyListHead[8], &Crowd[Index].WaitListEntry);
        }
    }
    return __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
}

static BOOLEAN QueuedOn(PKTHREAD Thread, ULONG Cpu)
{
    PLIST_ENTRY Head = &Pcr[Cpu].Prcb.DispatcherReadyListHead[Thread->Priority], Entry;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry) == Thread)
            return (Thread->State == Ready) && (Thread->NextProcessor == Cpu);
    }
    return FALSE;
}

int main(void)
{
    static KTHREAD Recent, Starved, Background, Pinned;
    ULONG Index;

    /* Processor 1 ran out of work; processor 0 queued a thread just now, processor 3 one twenty ticks ago */
    Reset();
    Queue(&Recent, 0, 8, 0);
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK_MSG(QueuedOn(&Starved, 1), "the thread that waited twenty ticks on processor 3 was left there");
    HOST_CHECK_MSG(QueuedOn(&Recent, 0), "the thread queued just now on processor 0 was taken instead");
    HOST_CHECK(Pcr[3].Prcb.ReadySummary == 0);
    HOST_CHECK(Pcr[1].Prcb.ReadySummary == PRIORITY_MASK(8));

    /* Processor 1 holds only background work: a waiting thread of normal priority is still worth pulling over */
    Reset();
    Queue(&Background, 1, 0, 30);
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK_MSG(QueuedOn(&Starved, 1), "queued background work kept processor 1 from taking a waiting thread");
    HOST_CHECK(QueuedOn(&Background, 1));

    /* Nothing better than what processor 1 already has queued is moved */
    Reset();
    Queue(&Background, 1, 8, 0);
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(QueuedOn(&Starved, 3));

    /* A thread that may not run on processor 1 stays; the next one in line that may is taken */
    Reset();
    Queue(&Pinned, 3, 8, 40);
    KiClearProcessorSet(KiThreadAffinity(&Pinned));
    KiAddProcessorToSet(KiThreadAffinity(&Pinned), 3);
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(QueuedOn(&Pinned, 3));
    HOST_CHECK(QueuedOn(&Starved, 1));

    /* A preempted thread goes back to the head of its queue with the current tick: the older thread behind it is owed the turn */
    Reset();
    Queue(&Starved, 3, 8, 20);
    RtlZeroMemory(&Recent, sizeof(Recent));
    Recent.Priority = 8;
    Recent.BasePriority = 8;
    AllowAll(&Recent);
    Recent.Preempted = TRUE;
    KiAcquirePrcbLock(&Pcr[3].Prcb);
    KiQueueReadyThread(&Recent, &Pcr[3].Prcb);
    HOST_CHECK(Pcr[3].Prcb.DispatcherReadyListHead[8].Flink == &Recent.WaitListEntry);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK_MSG(QueuedOn(&Starved, 1), "the thread just preempted was taken ahead of the one that waited twenty ticks");
    HOST_CHECK(QueuedOn(&Recent, 3));

    /* A thread queued on another processor after the balancing processor read the clock is the newest, not the oldest */
    Reset();
    Queue(&Recent, 0, 8, 0);
    Recent.WaitTime = KeTickCount.LowPart + 1;
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK_MSG(QueuedOn(&Starved, 1), "a thread queued after the clock was read looked as if it had waited a whole wrap");
    HOST_CHECK(QueuedOn(&Recent, 0));

    /* The tick counter wraps: the thread queued before the wrap waited longer */
    Reset();
    KeTickCount.LowPart = 5;
    Queue(&Recent, 0, 8, 2);
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(Starved.WaitTime > Recent.WaitTime);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK_MSG(QueuedOn(&Starved, 1), "the thread queued before the tick counter wrapped lost to a newer one");

    /* A deep queue on processor 3: the last entry the survey may look at under that processor's lock is still taken */
    Reset();
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT - 1; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(QueuedOn(&Starved, 1));

    /* One entry further, the survey leaves processor 3's lock without looking */
    Reset();
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK_MSG(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the survey looked past %d entries of processor 3's queue under its lock", KI_BALANCE_SCAN_LIMIT);
    HOST_CHECK(QueuedOn(&Starved, 3));
    HOST_CHECK(Pcr[1].Prcb.ReadySummary == 0);

    /* The entries of a higher priority list count against the same lock hold */
    Reset();
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Crowd[Index], 3, 9, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK_MSG(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the survey went on to a lower priority list after %d entries under one lock", KI_BALANCE_SCAN_LIMIT);
    HOST_CHECK(QueuedOn(&Starved, 3));

    /* Threads preempted on processor 3 between the survey and the take: the chosen thread is still within reach */
    Reset();
    Queue(&Starved, 3, 8, 20);
    ReleaseWatch = (PLONG)&Pcr[3].Prcb.PrcbLock;
    Preempting = KI_BALANCE_SCAN_LIMIT - 1;
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(ReleaseWatch == NULL);
    HOST_CHECK(QueuedOn(&Starved, 1));

    /* One more preempted thread puts it out of reach: the take does not walk on under processor 3's lock */
    Reset();
    Queue(&Starved, 3, 8, 20);
    ReleaseWatch = (PLONG)&Pcr[3].Prcb.PrcbLock;
    Preempting = KI_BALANCE_SCAN_LIMIT;
    HOST_CHECK_MSG(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the take walked past %d entries of processor 3's queue under its lock", KI_BALANCE_SCAN_LIMIT);
    HOST_CHECK(ReleaseWatch == NULL);
    HOST_CHECK(QueuedOn(&Starved, 3));
    HOST_CHECK(Pcr[1].Prcb.ReadySummary == 0);

    /* Processor 1 ends a turn with nothing queued: the thread waiting on processor 3 runs now, not after another turn */
    Reset();
    Queue(&Starved, 3, 8, 20);
    KiSetThreadQuantum(&Busy[1], 0);
    KiQuantumEnd();
    HOST_CHECK_MSG(Pcr[1].Prcb.CurrentThread == &Starved,
                   "processor 1 gave its own thread another turn while a thread waited on processor 3");
    HOST_CHECK(Starved.State == Running);
    HOST_CHECK(QueuedOn(&Busy[1], 1));
    HOST_CHECK(Pcr[3].Prcb.ReadySummary == 0);

    return HOST_CHECK_DONE();
}
