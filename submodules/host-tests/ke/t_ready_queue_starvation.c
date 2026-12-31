/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The periodic scan finds a starved thread wherever it stands in its ready queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/schedule.c"
#include "ntos/ke/dispint.c"
#include "ntos/ke/balance.c"
#include <hostrt.h>

#define CPUS 2
#define CROWD 40

PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
KAFFINITY KiHeteroPerformanceSet[KE_MAXIMUM_GROUPS];
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = CPUS;
ULONG KiCyclesPerClockQuantum;
volatile KSYSTEM_TIME KeTickCount;
BOOLEAN SmpDbgEnabled;
KEVENT KiSwapEvent;
BOOLEAN KiEnableTimerWatchdog;

VOID FASTCALL KiGetNonParkedProcessorSet(KAFFINITY *NonParkedSet) { KiCopyProcessorSet(NonParkedSet, KeActiveProcessors.Bitmap); }
VOID FASTCALL KiHeteroPreferredProcessorSet(PKTHREAD Thread, KAFFINITY *ProcessorSet) { (void)Thread; (void)ProcessorSet; }
VOID FASTCALL KiCheckProcessorUnpark(PKTHREAD Thread) { (void)Thread; }
BOOLEAN FASTCALL KiIsDpcThreadBusy(PKPRCB Prcb, PKTHREAD Thread) { (void)Prcb; (void)Thread; return FALSE; }
BOOLEAN FASTCALL KiShouldVacateProcessor(PKTHREAD Thread, PKPRCB Prcb) { (void)Thread; (void)Prcb; return FALSE; }
VOID FASTCALL KiIpiSend(KAFFINITY TargetSet, ULONG IpiRequest) { (void)TargetSet; (void)IpiRequest; }
VOID FASTCALL (KiIpiSendProcessor)(ULONG Processor, ULONG IpiRequest) { (void)Processor; (void)IpiRequest; }
BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD CurrentThread) { (void)WaitIrql; (void)CurrentThread; return FALSE; }

static KIPCR Pcr[CPUS];
static PLONG ReleaseWatch;
static VOID (*AfterRelease)(VOID);
static KTHREAD Idle[CPUS], Busy[CPUS], Crowd[CROWD];
static KI_THREAD_AFFINITY Affinities[CPUS + CROWD];

/* The scan just dropped the watched lock: what the other processor does before the scan goes on */
LONG _InterlockedAnd(LONG volatile *Target, LONG Value)
{
    LONG Old = __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
    VOID (*Action)(VOID) = AfterRelease;

    if ((Target == ReleaseWatch) && (Action != NULL))
    {
        ReleaseWatch = NULL;
        AfterRelease = NULL;
        Action();
    }
    return Old;
}

static VOID Allow(PKTHREAD Thread, PKI_THREAD_AFFINITY Affinity)
{
    ULONG Cpu;

    KiAttachThreadAffinity(Thread, Affinity);
    KiClearProcessorSet(KiThreadAffinity(Thread));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
        KiAddProcessorToSet(KiThreadAffinity(Thread), Cpu);
}

/* Both processors run threads of priority 12: nothing of priority 8 gets a turn */
static VOID Reset(VOID)
{
    ULONG Cpu, Level;

    RtlZeroMemory(Pcr, sizeof(Pcr));
    RtlZeroMemory(Idle, sizeof(Idle));
    RtlZeroMemory(Busy, sizeof(Busy));
    RtlZeroMemory(Crowd, sizeof(Crowd));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
    {
        PKPRCB Prcb = &Pcr[Cpu].Prcb;

        Pcr[Cpu].Self = (PVOID)&Pcr[Cpu];
        Pcr[Cpu].CurrentPrcb = Prcb;
        Prcb->Number = Cpu;
        for (Level = 0; Level < MAXIMUM_PRIORITY; Level++)
            InitializeListHead(&Prcb->DispatcherReadyListHead[Level]);
        Prcb->IdleThread = &Idle[Cpu];
        Busy[Cpu].Priority = Busy[Cpu].BasePriority = 12;
        Busy[Cpu].State = Running;
        Busy[Cpu].NextProcessor = Cpu;
        Busy[Cpu].QuantumReset = 6;
        Allow(&Busy[Cpu], &Affinities[Cpu]);
        Prcb->CurrentThread = &Busy[Cpu];
        KiProcessorBlock[Cpu] = Prcb;
        KiAddProcessorToSet(KeActiveProcessors.Bitmap, Cpu);
    }
    KeNumberProcessors = CPUS;
    KeTickCount.LowPart = 5000;
    RtlZeroMemory(KiReadyMarks, sizeof(KiReadyMarks));
    KiReadyScanLast = 0;
    ReleaseWatch = NULL;
    AfterRelease = NULL;
    HostUseProcessorBlock(&Pcr[1]);
    HostIrql = PASSIVE_LEVEL;
}

static PKTHREAD QueueAt(ULONG Index, ULONG Cpu, KPRIORITY Priority, ULONG Age, BOOLEAN AtHead)
{
    PKPRCB Prcb = &Pcr[Cpu].Prcb;
    PKTHREAD Thread = &Crowd[Index];

    Thread->Priority = Thread->BasePriority = (SCHAR)Priority;
    Thread->QuantumReset = 6;
    Allow(Thread, &Affinities[CPUS + Index]);
    Thread->State = Ready;
    Thread->NextProcessor = Cpu;
    Thread->WaitTime = KeTickCount.LowPart - Age;
    if (AtHead)
        InsertHeadList(&Prcb->DispatcherReadyListHead[Priority], &Thread->WaitListEntry);
    else
        InsertTailList(&Prcb->DispatcherReadyListHead[Priority], &Thread->WaitListEntry);
    Prcb->ReadySummary |= PRIORITY_MASK(Priority);
    return Thread;
}

static PKTHREAD Queue(ULONG Index, ULONG Cpu, ULONG Age, BOOLEAN AtHead)
{
    return QueueAt(Index, Cpu, 8, Age, AtHead);
}

static ULONG Lifted(ULONG Count)
{
    ULONG Index, Found = 0;

    for (Index = 0; Index < Count; Index++)
        if (Crowd[Index].Priority == LOW_REALTIME_PRIORITY - 1)
            Found++;
    return Found;
}

static ULONG StillQueued(ULONG Cpu)
{
    PLIST_ENTRY Head = &Pcr[Cpu].Prcb.DispatcherReadyListHead[8], Entry;
    ULONG Found = 0;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
        Found++;
    HOST_CHECK(!!(Pcr[Cpu].Prcb.ReadySummary & PRIORITY_MASK(8)) == !!Found);
    return Found;
}

/* The clock ticks and processor 1 makes a thread ready while the scan is on processor 0 */
static VOID TickAndQueue(VOID)
{
    KeTickCount.LowPart++;
    Queue(1, 1, 0, FALSE);
}

/* The thread the scan stopped at leaves its queue and the one before it too, both taken by their processor */
static VOID TakeFirstTwo(VOID)
{
    ULONG Index;

    KiAcquirePrcbLock(&Pcr[0].Prcb);
    for (Index = 0; Index < 2; Index++)
    {
        KiReadyQueueRemove(&Pcr[0].Prcb, &Crowd[Index], 8);
        Crowd[Index].State = Standby;
    }
    KiReleasePrcbLock(&Pcr[0].Prcb);
}

int main(void)
{
    PKTHREAD Starved, Fresh;
    ULONG Preempted, Index, Cpu, Scans;

    /* Alone and long enough in its queue: lifted for a turn. One tick less: left alone */
    for (Cpu = 0; Cpu < CPUS; Cpu++)
    {
        Reset();
        Starved = Queue(0, Cpu, 300, FALSE);
        KiScanReadyQueues();
        HOST_CHECK(Starved->Priority == 15 && Starved->BasePriority == 8);
        HOST_CHECK(StillQueued(Cpu) == 0);
        HOST_CHECK(HostIrql == PASSIVE_LEVEL);
        Reset();
        Fresh = Queue(0, Cpu, 299, FALSE);
        KiScanReadyQueues();
        HOST_CHECK(Fresh->Priority == 8 && Fresh->State == Ready);
        HOST_CHECK(StillQueued(Cpu) == 1);
    }

    /* A preempted thread goes back to the head of its queue and has just begun to wait: the ones behind it are still found */
    for (Cpu = 0; Cpu < CPUS; Cpu++)
        for (Preempted = 1; Preempted <= 4; Preempted++)
        {
            Reset();
            Starved = Queue(0, Cpu, 4000, FALSE);
            for (Index = 1; Index <= Preempted; Index++)
                Queue(Index, Cpu, Index, TRUE);
            KiScanReadyQueues();
            HOST_CHECK_MSG(Starved->Priority == 15, "starved behind %u preempted threads on processor %u", Preempted, Cpu);
            HOST_CHECK(Lifted(Preempted + 1) == 1);
            HOST_CHECK(StillQueued(Cpu) == Preempted);
            for (Index = 1; Index <= Preempted; Index++)
                HOST_CHECK(Crowd[Index].Priority == 8 && Crowd[Index].State == Ready);
            HOST_CHECK(HostIrql == PASSIVE_LEVEL);
        }

    /* Ready for no time at all, although its tick is later than the one the scan began at */
    Reset();
    Queue(0, 0, 10, FALSE);
    ReleaseWatch = (PLONG)&Pcr[0].Prcb.PrcbLock;
    AfterRelease = TickAndQueue;
    KiScanReadyQueues();
    HOST_CHECK(AfterRelease == NULL && StillQueued(0) == 1);
    HOST_CHECK_MSG(Crowd[1].Priority == 8 && StillQueued(1) == 1, "lifted a thread that had just become ready");

    /* The entries around the place of the scan leave while it lifts a thread: it goes on with the ones left */
    Reset();
    Queue(0, 0, 10, FALSE);
    Queue(1, 0, 10, FALSE);
    Queue(2, 0, 400, FALSE);
    Queue(3, 0, 10, FALSE);
    Queue(4, 0, 500, FALSE);
    ReleaseWatch = (PLONG)&Pcr[0].Prcb.PrcbLock;
    AfterRelease = TakeFirstTwo;
    KiScanReadyQueues();
    HOST_CHECK(Crowd[2].Priority == 15 && Crowd[4].Priority == 15 && Lifted(5) == 2);
    HOST_CHECK(StillQueued(0) == 1 && Crowd[3].State == Ready);

    /* Behind more preempted threads than one pass looks at: a later pass goes on where the last one stopped */
    Reset();
    Starved = Queue(0, 0, 4000, FALSE);
    for (Index = 1; Index < CROWD; Index++)
        Queue(Index, 0, 1, TRUE);
    for (Scans = 0; Scans < 4 && Starved->Priority == 8; Scans++)
        KiScanReadyQueues();
    HOST_CHECK_MSG(Starved->Priority == 15, "not found behind %u threads in %u scans", CROWD - 1, Scans);
    HOST_CHECK(Scans > 1);
    HOST_CHECK(Lifted(CROWD) == 1 && StillQueued(0) == CROWD - 1);

    /* The entire prefix already visited leaves the queue. New preemptions
     * fill the head again before the next scan. The tail has never run. */
    Reset();
    Starved = Queue(0, 0, 4000, FALSE);
    for (Index = 1; Index < CROWD; ++Index)
        Queue(Index, 0, 1, TRUE);
    KiScanReadyQueues();
    HOST_CHECK(Starved->Priority == 8);
    HostIrql = SYNCH_LEVEL;
    KiAcquirePrcbLock(&Pcr[0].Prcb);
    for (Index = 1; Index < CROWD; ++Index)
    {
        KiReadyQueueRemove(&Pcr[0].Prcb, &Crowd[Index], 8);
        Crowd[Index].State = Standby;
    }
    for (Index = 1; Index < CROWD; ++Index)
    {
        Crowd[Index].State = Ready;
        KiReadyQueueInsert(&Pcr[0].Prcb, &Crowd[Index], 8, TRUE);
    }
    KiReleasePrcbLock(&Pcr[0].Prcb);
    HostIrql = PASSIVE_LEVEL;
    KiScanReadyQueues();
    HOST_CHECK(Starved->Priority == 15 && Starved->BasePriority == 8);
    HOST_CHECK(StillQueued(0) == CROWD - 1 && Lifted(CROWD) == 1);

    /* Threads that rejoin the tail of a lower priority must not extend
     * the scan of that list indefinitely. */
    Reset();
    Starved = Queue(0, 0, 4000, FALSE);
    for (Index = 1; Index < CROWD; ++Index)
        QueueAt(Index, 0, 1, 1, FALSE);
    for (Scans = 0; Scans < 4 && Starved->Priority == 8; ++Scans)
    {
        KiScanReadyQueues();
        HostIrql = SYNCH_LEVEL;
        KiAcquirePrcbLock(&Pcr[0].Prcb);
        for (Index = 0; Index < 32; ++Index)
        {
            PLIST_ENTRY Head = &Pcr[0].Prcb.DispatcherReadyListHead[1];
            PKTHREAD First = CONTAINING_RECORD(Head->Flink, KTHREAD, WaitListEntry);

            KiReadyQueueRemove(&Pcr[0].Prcb, First, 1);
            KiReadyQueueInsert(&Pcr[0].Prcb, First, 1, FALSE);
        }
        KiReleasePrcbLock(&Pcr[0].Prcb);
        HostIrql = PASSIVE_LEVEL;
    }
    HOST_CHECK(Starved->Priority == 15 && Starved->BasePriority == 8);
    HOST_CHECK(StillQueued(0) == 0 && Lifted(CROWD) == 1);

    /* However many threads of lower priority stand below it: the scans get to a starved one */
    for (Preempted = 1; Preempted < CROWD; Preempted++)
    {
        Reset();
        Starved = Queue(0, 1, 400, FALSE);
        for (Index = 1; Index <= Preempted; Index++)
            QueueAt(Index, 1, 1 + Index % 3, 10, FALSE);
        for (Scans = 0; Scans < 4 && Starved->Priority == 8; Scans++)
            KiScanReadyQueues();
        HOST_CHECK_MSG(Starved->Priority == 15, "not found above %u threads in %u scans", Preempted, Scans);
        HOST_CHECK(Lifted(CROWD) == 1);
    }

    /* Nobody is lifted who has not waited long enough, however many stand in the queue */
    Reset();
    for (Index = 0; Index < CROWD; Index++)
        Queue(Index, 0, 299, FALSE);
    KiScanReadyQueues();
    HOST_CHECK(Lifted(CROWD) == 0);
    HOST_CHECK(StillQueued(0) == CROWD);

    /* Everybody starves: scan after scan all of them get their turn, however many stand in the queue */
    Reset();
    for (Index = 0; Index < CROWD; Index++)
        Queue(Index, Index % CPUS, 1000, FALSE);
    for (Scans = 0; Scans < CROWD && Lifted(CROWD) < CROWD; Scans++)
        KiScanReadyQueues();
    HOST_CHECK_MSG(Lifted(CROWD) == CROWD, "%u of %u after %u scans", Lifted(CROWD), CROWD, Scans);
    HOST_CHECK(StillQueued(0) == 0 && StillQueued(1) == 0);
    return HOST_CHECK_DONE();
}
