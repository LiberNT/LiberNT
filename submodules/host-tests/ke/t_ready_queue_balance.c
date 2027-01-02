/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A processor that balances takes the thread that waited longest, wherever it is queued
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/dpcobj.c"
#include "ntos/ke/schedule.c"
#include "ntos/ke/dispint.c"
#include <hostrt.h>
#include <stdlib.h>
#include <sys/mman.h>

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
BOOLEAN FASTCALL KiShouldVacateProcessor(PKTHREAD Thread, PKPRCB Prcb) { (void)Thread; (void)Prcb; return FALSE; }

/* The switch itself is the processor block's business: by now it names the thread that runs next */
BOOLEAN FASTCALL KiSwapContext(KIRQL WaitIrql, PKTHREAD CurrentThread) { (void)WaitIrql; (void)CurrentThread; return FALSE; }

static KIPCR Pcr[CPUS];
static KTHREAD Idle[CPUS], Busy[CPUS];
static KTHREAD Crowd[3 * KI_BALANCE_SCAN_LIMIT], Late[KI_BALANCE_SCAN_LIMIT];
static PKTHREAD Gone;
static PLONG ReleaseWatch;
static VOID (*AfterRelease)(VOID);
static ULONG Preempting;
static KI_THREAD_AFFINITY Affinities[ARRAYSIZE(Busy) + ARRAYSIZE(Crowd) + ARRAYSIZE(Late) + 4];
static ULONG UsedAffinities;

/* Every processor of the test may run the thread */
static VOID AllowAll(PKTHREAD Thread)
{
    ULONG Cpu;

    if (UsedAffinities == ARRAYSIZE(Affinities))
        abort();
    KiAttachThreadAffinity(Thread, &Affinities[UsedAffinities]);
    UsedAffinities++;
    KiClearProcessorSet(KiThreadAffinity(Thread));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
        KiAddProcessorToSet(KiThreadAffinity(Thread), Cpu);
}

static VOID Reset(VOID)
{
    ULONG Cpu, Level;

    UsedAffinities = 0;
    RtlZeroMemory(Pcr, sizeof(Pcr));
    RtlZeroMemory(Idle, sizeof(Idle));
    RtlZeroMemory(Busy, sizeof(Busy));
    for (Cpu = 0; Cpu < CPUS; Cpu++)
    {
        PKPRCB Prcb = &Pcr[Cpu].Prcb;

        Pcr[Cpu].Self = (PVOID)&Pcr[Cpu];
        Pcr[Cpu].CurrentPrcb = Prcb;
        Prcb->Number = Cpu;
        for (Level = 0; Level < MAXIMUM_PRIORITY; Level++)
            InitializeListHead(&Prcb->DispatcherReadyListHead[Level]);
        Prcb->IdleThread = &Idle[Cpu];
        Busy[Cpu].Priority = 8;
        Busy[Cpu].BasePriority = 8;
        Busy[Cpu].State = Running;
        Busy[Cpu].NextProcessor = Cpu;
        Busy[Cpu].QuantumReset = 6;
        AllowAll(&Busy[Cpu]);
        Prcb->CurrentThread = &Busy[Cpu];
        KiProcessorBlock[Cpu] = Prcb;
        KiAddProcessorToSet(KeActiveProcessors.Bitmap, Cpu);
    }
    KeNumberProcessors = CPUS;
    KeTickCount.LowPart = 1000;
    RtlZeroMemory(KiReadyMarks, sizeof(KiReadyMarks));
    ReleaseWatch = NULL;
    AfterRelease = NULL;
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

/* The balancer just dropped the watched lock: what processor 3 does before the balancer takes it again */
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

static VOID Watch(VOID (*Action)(VOID))
{
    ReleaseWatch = (PLONG)&Pcr[3].Prcb.PrcbLock;
    AfterRelease = Action;
}

/* Threads preempted on processor 3 go back to the head of its queue */
static VOID PreemptLate(VOID)
{
    ULONG Index;

    for (Index = 0; Index < Preempting; Index++)
    {
        Queue(&Late[Index], 3, 8, 0);
        RemoveEntryList(&Late[Index].WaitListEntry);
        InsertHeadList(&Pcr[3].Prcb.DispatcherReadyListHead[8], &Late[Index].WaitListEntry);
    }
}

/* Another processor's survey chose a different thread of processor 3, then processor 3 preempted threads */
static VOID OtherChoice(VOID)
{
    KiReadyMarks[3].Chosen[8] = &Crowd[0].WaitListEntry;
    PreemptLate();
}

/* The chosen thread left processor 3's queue and its memory went away */
static VOID RunAndFree(VOID)
{
    KiAcquirePrcbLock(&Pcr[3].Prcb);
    KiReadyQueueRemove(&Pcr[3].Prcb, Gone, 8);
    KiReleasePrcbLock(&Pcr[3].Prcb);
    mprotect(Gone, 4096, PROT_NONE);
}

/* The chosen thread may now run on processor 3 only; it stays in that queue */
static VOID Narrow(VOID)
{
    static KI_PROCESSOR_SET Only3 = { (KAFFINITY)1 << 3 };
    PKTHREAD Thread = CONTAINING_RECORD(Pcr[3].Prcb.DispatcherReadyListHead[8].Flink, KTHREAD, WaitListEntry);

    KiAcquireThreadLock(Thread);
    KiSetAffinityThread(Thread, Only3);
    KiReleaseThreadLock(Thread);
}

/* A thread preempted on processor 3 goes back to the head of its queue through the dispatcher */
static VOID PreemptFresh(PKTHREAD Thread)
{
    RtlZeroMemory(Thread, sizeof(*Thread));
    Thread->Priority = 8;
    Thread->BasePriority = 8;
    AllowAll(Thread);
    Thread->Preempted = TRUE;
    KiAcquirePrcbLock(&Pcr[3].Prcb);
    KiQueueReadyThread(Thread, &Pcr[3].Prcb);
}

/* The processor runs what it has queued, so its next balance pass may pull again */
static VOID RunQueued(ULONG Cpu)
{
    PKTHREAD Thread;

    KiAcquirePrcbLock(&Pcr[Cpu].Prcb);
    while ((Thread = KiSelectReadyThread(0, &Pcr[Cpu].Prcb)) != NULL)
        Thread->State = Running;
    KiReleasePrcbLock(&Pcr[Cpu].Prcb);
}

/* The first Count entries of processor 3's queue are still Crowd[0..Count-1], in order */
static BOOLEAN PrefixInPlace(ULONG Count, KPRIORITY Priority)
{
    PLIST_ENTRY Head = &Pcr[3].Prcb.DispatcherReadyListHead[Priority], Entry = Head->Flink;
    ULONG Index;

    for (Index = 0; Index < Count; Index++, Entry = Entry->Flink)
    {
        if ((Entry == Head) || (Entry != &Crowd[Index].WaitListEntry) || (Crowd[Index].State != Ready))
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN QueuedOn(PKTHREAD Thread, ULONG Cpu);

/* Force deferral so that a higher-priority thread is ready but has not been selected. */
static VOID CheckDeferredYield(VOID)
{
    static KTHREAD Higher;
    PKPRCB Prcb = &Pcr[1].Prcb;

    Reset();
    Busy[1].DeferPreemption = TRUE;
    Higher.State = DeferredReady;
    Higher.Priority = Higher.BasePriority = Busy[1].Priority + 1;
    Higher.NextProcessor = Higher.IdealProcessor = 1;
    AllowAll(&Higher);
    PinTo(&Higher, 1);
    KiDeferredReadyThread(&Higher);

    HOST_CHECK(Prcb->CurrentThread == &Busy[1]);
    HOST_CHECK(Higher.Priority > Busy[1].Priority);
    HOST_CHECK(QueuedOn(&Higher, 1));
    HOST_CHECK(Prcb->ReadySummary == PRIORITY_MASK(Higher.Priority));
    HOST_CHECK(Busy[1].QueueDeferPreemption);
    HOST_CHECK(Prcb->NextThread == NULL);
    HOST_CHECK(Prcb->DpcData[DPC_NORMAL].DpcQueueDepth == 0);
    HOST_CHECK(!Prcb->QuantumEnd);
    HOST_CHECK(!KeShouldYieldProcessor());

    /* At quantum end the processor must yield and run the queued thread. */
    Prcb->QuantumEnd = TRUE;
    HOST_CHECK(KeShouldYieldProcessor());
    KiQuantumEnd();
    HOST_CHECK(Prcb->CurrentThread == &Higher);
    HOST_CHECK(Higher.State == Running);
    HOST_CHECK(!Busy[1].QueueDeferPreemption);
    HOST_CHECK(!Busy[1].DeferPreemption);
}

/* Processors 3 and Cpu may run the thread */
static VOID SharedWith(PKTHREAD Thread, ULONG Cpu)
{
    PinTo(Thread, 3);
    KiAddProcessorToSet(KiThreadAffinity(Thread), Cpu);
}

/* Processor Cpu is the one that balances */
static BOOLEAN Balance(ULONG Cpu)
{
    BOOLEAN Moved;

    HostUseProcessorBlock(&Pcr[Cpu]);
    Moved = KiBalanceReadyQueues(&Pcr[Cpu].Prcb, KiBalanceQuantum);
    HostUseProcessorBlock(&Pcr[1]);
    return Moved;
}

/* One list on processor 3: a full window only processor 1 may take from, then entries only processor 2 may take */
static VOID SplitWindows(VOID)
{
    ULONG Index;

    Reset();
    for (Index = 0; Index < 2 * KI_BALANCE_SCAN_LIMIT - 1; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        SharedWith(&Crowd[Index], (Index < KI_BALANCE_SCAN_LIMIT) ? 1 : 2);
    }
}

/* Processors First and Second balance in turn, four times each; the pass on which each first took work, 0 if none */
static VOID Alternate(ULONG First, ULONG Second, PULONG FirstTook, PULONG SecondTook)
{
    ULONG Pass;

    *FirstTook = *SecondTook = 0;
    for (Pass = 1; Pass <= 4; Pass++)
    {
        if (Balance(First) && (*FirstTook == 0))
            *FirstTook = Pass;
        if (Balance(Second) && (*SecondTook == 0))
            *SecondTook = Pass;
    }
}

/* Each thread of the split list is still on processor 3 or was taken by the processor that may run it */
static BOOLEAN SplitKept(VOID)
{
    ULONG Index;

    for (Index = 0; Index < 2 * KI_BALANCE_SCAN_LIMIT - 1; Index++)
    {
        if (!QueuedOn(&Crowd[Index], 3) && !QueuedOn(&Crowd[Index], (Index < KI_BALANCE_SCAN_LIMIT) ? 1 : 2))
            return FALSE;
    }
    return TRUE;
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

static ULONG DispatchMask;
static PKTHREAD Moved;

VOID FASTCALL (KiIpiSendProcessor)(ULONG Number, ULONG Request)
{
    HOST_CHECK(Number < CPUS);
    HOST_CHECK(Number != KeGetCurrentPrcb()->Number);
    HOST_CHECK(Request == IPI_DPC);
    if (Moved != NULL)
    {
        HOST_CHECK(Pcr[Number].Prcb.NextThread == Moved);
        HOST_CHECK(Moved->ThreadLock == 0);
    }
    HOST_CHECK(KiProcessorBlock[Number]->PrcbLock == 0);
    DispatchMask |= 1u << Number;
}

LIST_ENTRY PspReaperListHead;
static ETHREAD Reaping;

void _mm_pause(void)
{
    HOST_CHECK(PspReaperListHead.Flink == (PLIST_ENTRY)&Reaping);
    if (ReadAcquire(&KiPriorityScans[2].Sequence) != 1)
        abort();
    WriteRelease(&KiPriorityScans[2].Sequence, 2);
    WriteRelease(&KiPriorityScans[2].Sequence, 3);
}

static VOID CheckScanLifetime(VOID)
{
    static ETHREAD Departing;

    Reset();
    Departing.Tcb.State = Terminated;
    PspReaperListHead.Flink = (PLIST_ENTRY)&Reaping;
    WriteRelease(&KiPriorityScans[2].Sequence, 1);
    KiQueueThreadForReaping(&Departing.Tcb);
    HOST_CHECK(ReadAcquire(&KiPriorityScans[2].Sequence) == 3);
    HOST_CHECK(PspReaperListHead.Flink == (PLIST_ENTRY)&Departing);
    HOST_CHECK(Departing.ReaperLink == &Reaping);
    WriteRelease(&KiPriorityScans[2].Sequence, 4);
    PspReaperListHead.Flink = NULL;
}

static ULONG LockedProcessors;
static BOOLEAN ChangeCandidate;

LONG _InterlockedExchange(LONG volatile *Target, LONG Value)
{
    ULONG Cpu;

    for (Cpu = 0; Cpu < CPUS; ++Cpu)
    {
        if (Target != (PLONG)&Pcr[Cpu].Prcb.PrcbLock)
            continue;
        LockedProcessors |= 1u << Cpu;
        if (Cpu == 2 && ChangeCandidate)
        {
            ChangeCandidate = FALSE;
            HOST_CHECK(!(ReadAcquire(&KiPriorityScans[1].Sequence) & 1));
            HOST_CHECK(Pcr[Cpu].Prcb.PrcbLock == 0);
            HOST_CHECK(Busy[Cpu].Priority == 7);
            Busy[Cpu].Priority = Busy[Cpu].BasePriority = 11;
        }
        break;
    }
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}

static VOID CheckCandidates(BOOLEAN Boost, BOOLEAN Change, BOOLEAN Saturated)
{
    static KTHREAD Woken, Next;
    ULONG Cpu, Target = Saturated ? 3 : (Change ? 1 : 2);

    Reset();
    RtlZeroMemory(&Woken, sizeof(Woken));
    Woken.Priority = Woken.BasePriority = Boost ? 9 : 10;
    Woken.DisableBoost = !Boost;
    Woken.AdjustReason = AdjustUnwait;
    Woken.AdjustIncrement = 1;
    Woken.State = DeferredReady;
    Woken.NextProcessor = Woken.IdealProcessor = 3;
    AllowAll(&Woken);
    Busy[3].Priority = Busy[3].BasePriority = 10;
    Busy[2].Priority = Busy[2].BasePriority = Saturated ? 11 : 7;
    Busy[1].Priority = Busy[1].BasePriority = Saturated ? 10 : 9;
    Busy[0].Priority = Busy[0].BasePriority = 6;
    RtlZeroMemory(&Next, sizeof(Next));
    Next.State = Standby;
    Next.Priority = Next.BasePriority = 10;
    Next.NextProcessor = 0;
    AllowAll(&Next);
    Pcr[0].Prcb.NextThread = &Next;

    DispatchMask = LockedProcessors = 0;
    ChangeCandidate = Change;
    KiDeferredReadyThread(&Woken);
    HOST_CHECK(!ChangeCandidate);
    ChangeCandidate = FALSE;
    HOST_CHECK(Woken.Priority == 10);
    HOST_CHECK(Woken.ThreadLock == 0);
    HOST_CHECK(Woken.NextProcessor == Target);
    HOST_CHECK(Pcr[0].Prcb.NextThread == &Next);
    HOST_CHECK(Next.State == Standby);
    HOST_CHECK(LockedProcessors == ((1u << 3) | (1u << Target) | (Change ? 1u << 2 : 0)));
    HOST_CHECK(DispatchMask == (Target == 2 ? 1u << 2 : 0));
    for (Cpu = 0; Cpu < CPUS; ++Cpu)
    {
        HOST_CHECK(Pcr[Cpu].Prcb.PrcbLock == 0);
        HOST_CHECK(Busy[Cpu].Preempted == (!Saturated && Cpu == Target));
    }
    if (Saturated)
    {
        HOST_CHECK(Woken.State == Ready);
        HOST_CHECK(QueuedOn(&Woken, 3));
    }
    else
    {
        HOST_CHECK(Pcr[Target].Prcb.NextThread == &Woken);
        HOST_CHECK(Woken.State == Standby);
        HOST_CHECK(!QueuedOn(&Woken, 3));
    }
    if (Change)
    {
        HOST_CHECK(Busy[2].Priority == 11);
        HOST_CHECK(Pcr[2].Prcb.NextThread == NULL);
    }
}

static VOID CheckPreemption(ULONG Target, BOOLEAN HasNext, BOOLEAN Restricted)
{
    static KTHREAD Woken, Next;
    PKPRCB Ideal = &Pcr[3].Prcb;
    PKPRCB Selected = &Pcr[Target].Prcb;

    Reset();
    DispatchMask = 0;
    RtlZeroMemory(&Woken, sizeof(Woken));
    Woken.Priority = Woken.BasePriority = 8;
    Woken.QuantumReset = 6;
    Woken.AdjustReason = AdjustUnwait;
    Woken.AdjustIncrement = 1;
    Woken.State = DeferredReady;
    Woken.NextProcessor = Woken.IdealProcessor = 3;
    AllowAll(&Woken);
    PinTo(&Woken, 3);
    if (!Restricted)
        KiAddProcessorToSet(KiThreadAffinity(&Woken), Target);
    if (HasNext)
    {
        RtlZeroMemory(&Next, sizeof(Next));
        Next.State = DeferredReady;
        Next.Priority = Next.BasePriority = Target == 3 && !Restricted ? 8 : 9;
        Busy[3].Priority = Busy[3].BasePriority = Next.Priority - 1;
        Next.NextProcessor = Next.IdealProcessor = 3;
        AllowAll(&Next);
        PinTo(&Next, 3);
        KiDeferredReadyThread(&Next);
        HOST_CHECK(Ideal->NextThread == &Next);
        HOST_CHECK(DispatchMask == 1u << 3);
    }
    else if (Target != 3 || Restricted)
        Busy[3].Priority = Busy[3].BasePriority = 9;

    Queue(&Crowd[0], Target, Busy[Target].Priority, 1);
    KiDeferredReadyThread(&Woken);
    HOST_CHECK(Woken.Priority == 9);
    HOST_CHECK(Woken.ThreadLock == 0);
    if (Restricted)
    {
        HOST_CHECK(QueuedOn(&Woken, 3));
        HOST_CHECK(DispatchMask == (HasNext ? 1u << 3 : 0));
        return;
    }
    HOST_CHECK(Selected->NextThread == &Woken);
    HOST_CHECK(Woken.State == Standby);
    HOST_CHECK(Woken.NextProcessor == Target);
    HOST_CHECK(Busy[Target].Preempted);
    HOST_CHECK(DispatchMask == ((HasNext ? 1u << 3 : 0) | (Target == 1 ? 0 : 1u << Target)));
    if (HasNext)
    {
        if (Target == 3)
            HOST_CHECK(QueuedOn(&Next, 3));
        else
            HOST_CHECK(Ideal->NextThread == &Next);
    }
    HostUseProcessorBlock(&Pcr[Target]);
    KiFinishDispatchInterrupt(Selected);
    HOST_CHECK(Selected->CurrentThread == &Woken);
    HOST_CHECK(Selected->NextThread == NULL);
    HOST_CHECK(QueuedOn(&Busy[Target], Target));
    HOST_CHECK(Selected->DispatcherReadyListHead[Busy[Target].Priority].Flink == &Busy[Target].WaitListEntry);
    HOST_CHECK(QueuedOn(&Crowd[0], Target));
    HOST_CHECK(Selected->PrcbLock == 0);
}

static VOID CheckBalancedPreemption(VOID)
{
    PKPRCB Target = &Pcr[2].Prcb;

    Reset();
    DispatchMask = 0;
    Queue(&Crowd[0], 3, 8, 2);
    Queue(&Crowd[1], 3, 9, 1);
    Crowd[1].BasePriority = 8;
    Crowd[1].DecayBoost = 1;
    Moved = &Crowd[1];
    HOST_CHECK(KiBalanceReadyQueues(Target, KiBalanceQuantum));
    Moved = NULL;
    HOST_CHECK(QueuedOn(&Crowd[0], 3));
    HOST_CHECK(Target->NextThread == &Crowd[1]);
    HOST_CHECK(Crowd[1].Priority == 9);
    HOST_CHECK(DispatchMask == 1u << 2);
    HostUseProcessorBlock(&Pcr[2]);
    Target->QuantumEnd = TRUE;
    KiSetThreadQuantum(&Busy[2], 0);
    KiFinishDispatchInterrupt(Target);
    HOST_CHECK(Target->CurrentThread == &Crowd[1]);
    HOST_CHECK(Crowd[1].Priority == 9);
    HOST_CHECK(QueuedOn(&Busy[2], 2));
}

static VOID Adjust(PKTHREAD Thread, UCHAR Reason, SCHAR Increment)
{
    KiAcquireThreadLock(Thread);
    Thread->State = DeferredReady;
    Thread->AdjustReason = Reason;
    Thread->AdjustIncrement = Increment;
    KiApplyThreadAdjustment(Thread);
    HOST_CHECK(Thread->AdjustReason == AdjustNone);
    HOST_CHECK(Thread->AdjustIncrement == 0);
    Thread->State = Running;
    KiReleaseThreadLock(Thread);
}

static VOID CheckWakePriority(VOID)
{
    PKTHREAD Thread = &Busy[1];

    Reset();
    KiCyclesPerClockQuantum = 100;
    Thread->NextProcessor = 1;
    Adjust(Thread, AdjustUnwait, 1);
    HOST_CHECK(Thread->Priority == 9);
    Adjust(Thread, AdjustUnwait, 1);
    HOST_CHECK(Thread->Priority == 9);
    Adjust(Thread, AdjustUnwait, 2);
    HOST_CHECK(Thread->Priority == 10);
    HOST_CHECK(Thread->DecayBoost == 2);
    Adjust(Thread, AdjustUnwait, 0);
    HOST_CHECK(Thread->Priority == 10);
    Adjust(Thread, AdjustUnwait, 1);
    HOST_CHECK(Thread->Priority == 10);
    KiQuantumEnd();
    HOST_CHECK(Thread->Priority == 10);
    KiSetThreadQuantum(Thread, 0);
    KiQuantumEnd();
    HOST_CHECK(Thread->Priority == 9);
    HOST_CHECK(Thread->DecayBoost == 1);
    KiSetThreadQuantum(Thread, 0);
    KiQuantumEnd();
    HOST_CHECK(Thread->Priority == 8);
    HOST_CHECK(Thread->DecayBoost == 0);

    Thread->DisableBoost = TRUE;
    Adjust(Thread, AdjustUnwait, 2);
    HOST_CHECK(Thread->Priority == 8);
    Adjust(Thread, AdjustBoost, 15);
    HOST_CHECK(Thread->Priority == 15);
    KiSetThreadQuantum(Thread, 0);
    KiQuantumEnd();
    HOST_CHECK(Thread->Priority == 8);
    HOST_CHECK(Thread->PriorityDecrement == 0);
    Thread->DisableBoost = FALSE;

    Thread->PriorityFloorSummary = PRIORITY_MASK(12);
    Thread->Priority = 12;
    Adjust(Thread, AdjustUnwait, 2);
    HOST_CHECK(Thread->Priority == 12);
    HOST_CHECK(KiGetUnflooredPriority(Thread) == 10);
    Thread->PriorityFloorSummary = 0;
    Thread->Priority = Thread->BasePriority = 14;
    Adjust(Thread, AdjustUnwait, 2);
    HOST_CHECK(Thread->Priority == 15);
    Thread->Priority = Thread->BasePriority = 24;
    Thread->DecayBoost = 0;
    Thread->PriorityDecrement = 0;
    Adjust(Thread, AdjustUnwait, 2);
    HOST_CHECK(Thread->Priority == 24);
    Adjust(Thread, AdjustBoost, 15);
    HOST_CHECK(Thread->Priority == 24);
}

int main(void)
{
    static KTHREAD Recent, Starved, Background, Pinned;
    ULONG Index, Passes, Took1, Took2;

    CheckScanLifetime();
    CheckCandidates(FALSE, FALSE, FALSE);
    CheckCandidates(TRUE, FALSE, FALSE);
    CheckCandidates(FALSE, TRUE, FALSE);
    CheckCandidates(TRUE, TRUE, FALSE);
    CheckCandidates(FALSE, FALSE, TRUE);
    CheckCandidates(TRUE, FALSE, TRUE);
    CheckWakePriority();
    CheckBalancedPreemption();
    CheckPreemption(3, FALSE, FALSE);
    CheckPreemption(3, TRUE, FALSE);
    CheckPreemption(2, FALSE, FALSE);
    CheckPreemption(2, TRUE, FALSE);
    CheckPreemption(1, FALSE, FALSE);
    CheckPreemption(1, TRUE, FALSE);
    CheckPreemption(3, FALSE, TRUE);
    CheckPreemption(3, TRUE, TRUE);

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

    /* One entry further, a pass leaves processor 3's lock without looking; the next pass goes on from there */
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
    HOST_CHECK_MSG(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "a second pass never reached the thread behind %d pinned entries", KI_BALANCE_SCAN_LIMIT);
    HOST_CHECK(QueuedOn(&Starved, 1));
    HOST_CHECK_MSG(PrefixInPlace(KI_BALANCE_SCAN_LIMIT, 8), "the pinned entries were moved or reordered");

    /* Behind twice the window, the third pass reaches it, and each pass looks at one window only */
    Reset();
    for (Index = 0; Index < 2 * KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 20);
    for (Index = 2 * KI_BALANCE_SCAN_LIMIT; Index < 3 * KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 10);
        PinTo(&Crowd[Index], 3);
    }
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK_MSG(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the third pass did not reach the thread behind %d pinned entries", 2 * KI_BALANCE_SCAN_LIMIT);
    HOST_CHECK(QueuedOn(&Starved, 1));
    HOST_CHECK(PrefixInPlace(2 * KI_BALANCE_SCAN_LIMIT, 8));

    /* Younger threads keep being preempted onto the head of processor 3's queue: the older thread past the first window still moves */
    Reset();
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT - 1; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 30);
    for (Passes = 0; (Passes < 4) && (Starved.NextProcessor != 1); Passes++)
    {
        PreemptFresh(&Late[Passes]);
        HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
        RunQueued(1);
    }
    HOST_CHECK_MSG(Starved.NextProcessor == 1,
                   "the older thread past the first window stayed behind %u younger arrivals", (unsigned)Passes);
    HOST_CHECK_MSG(Passes == 2, "the older thread moved on pass %u, not on the pass after the first window", (unsigned)Passes);
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT - 1; Index++)
        HOST_CHECK(QueuedOn(&Crowd[Index], 3));

    /* Another processor's pass leaves processor 2's place where it was */
    SplitWindows();
    HOST_CHECK(!Balance(2));
    HOST_CHECK(KiReadyMarks[2].Place.Entry == &Crowd[KI_BALANCE_SCAN_LIMIT - 1].WaitListEntry);
    HOST_CHECK(Balance(1));
    HOST_CHECK(QueuedOn(&Crowd[0], 1));
    HOST_CHECK_MSG(KiReadyMarks[2].Place.Held && (KiReadyMarks[2].Place.Entry == &Crowd[KI_BALANCE_SCAN_LIMIT - 1].WaitListEntry),
                   "processor 1's pass moved processor 2's place");
    HOST_CHECK(Balance(2));
    HOST_CHECK(QueuedOn(&Crowd[KI_BALANCE_SCAN_LIMIT], 2));

    /* Processor 2 balances, then processor 1, in turn: each reaches the entries it may take, whatever the other passed over */
    SplitWindows();
    Alternate(2, 1, &Took2, &Took1);
    HOST_CHECK_MSG(Took1 == 1, "processor 1 first took work on pass %u (0: never), balancing after processor 2", (unsigned)Took1);
    HOST_CHECK_MSG(Took2 == 2, "processor 2 first took work on pass %u (0: never), balancing before processor 1", (unsigned)Took2);
    HOST_CHECK(SplitKept());

    /* The same list, processor 1 first */
    SplitWindows();
    Alternate(1, 2, &Took1, &Took2);
    HOST_CHECK_MSG(Took1 == 1, "processor 1 first took work on pass %u (0: never), balancing before processor 2", (unsigned)Took1);
    HOST_CHECK_MSG(Took2 == 1, "processor 2 first took work on pass %u (0: never), balancing after processor 1", (unsigned)Took2);
    HOST_CHECK(SplitKept());

    /* The entries of a higher priority list count against the same lock hold; the next pass goes past them */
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
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(QueuedOn(&Starved, 1));
    HOST_CHECK(PrefixInPlace(KI_BALANCE_SCAN_LIMIT, 9));

    /* The entry a pass stopped at leaves the queue before the next pass: that pass goes on from the entry before it */
    Reset();
    for (Index = 0; Index < 2 * KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(KiReadyMarks[1].Place.Held && (KiReadyMarks[1].Place.Source == 3) && (KiReadyMarks[1].Place.Priority == 8));
    HOST_CHECK(KiReadyMarks[1].Place.Entry == &Crowd[KI_BALANCE_SCAN_LIMIT - 1].WaitListEntry);
    HOST_CHECK(KiIsProcessorInSet(KiReadyMarks[3].Placed, 1));
    KiAcquirePrcbLock(&Pcr[3].Prcb);
    KiReadyQueueRemove(&Pcr[3].Prcb, &Crowd[KI_BALANCE_SCAN_LIMIT - 1], 8);
    KiReleasePrcbLock(&Pcr[3].Prcb);
    HOST_CHECK_MSG(KiReadyMarks[1].Place.Entry == &Crowd[KI_BALANCE_SCAN_LIMIT - 2].WaitListEntry,
                   "processor 1's place still names an entry that left the queue");
    Crowd[KI_BALANCE_SCAN_LIMIT - 1].WaitListEntry.Flink = NULL;
    Crowd[KI_BALANCE_SCAN_LIMIT - 1].WaitListEntry.Blink = NULL;
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(QueuedOn(&Starved, 1));
    HOST_CHECK_MSG(!KiReadyMarks[1].Place.Held && !KiIsProcessorInSet(KiReadyMarks[3].Placed, 1),
                   "processor 1 kept its place after it went through every list of processor 3");

    /* The entry a pass stopped at was the first of its list and left: the next pass starts that list at its head, not the lists above */
    Reset();
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT - 1; Index++)
    {
        Queue(&Crowd[Index], 3, 9, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Pinned, 3, 8, 40);
    PinTo(&Pinned, 3);
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(KiReadyMarks[1].Place.Entry == &Pinned.WaitListEntry);
    KiAcquirePrcbLock(&Pcr[3].Prcb);
    KiReadyQueueRemove(&Pcr[3].Prcb, &Pinned, 8);
    KiReleasePrcbLock(&Pcr[3].Prcb);
    HOST_CHECK(KiReadyMarks[1].Place.Entry == &Pcr[3].Prcb.DispatcherReadyListHead[8]);
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Late[Index], 3, 9, 30);
        PinTo(&Late[Index], 3);
    }
    HOST_CHECK_MSG(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the pass went back through the priority 9 list instead of going on with the list it stopped in");
    HOST_CHECK(QueuedOn(&Starved, 1));
    HOST_CHECK(PrefixInPlace(KI_BALANCE_SCAN_LIMIT - 1, 9));
    HOST_CHECK(!KiReadyMarks[1].Place.Held && (KiReadyMarks[3].Placed[0] == 0));

    /* A thread found past the first window is taken although threads preempted meanwhile push it further back */
    Reset();
    for (Index = 0; Index < KI_BALANCE_SCAN_LIMIT; Index++)
    {
        Queue(&Crowd[Index], 3, 8, 40);
        PinTo(&Crowd[Index], 3);
    }
    Queue(&Starved, 3, 8, 20);
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    Preempting = KI_BALANCE_SCAN_LIMIT;
    Watch(PreemptLate);
    HOST_CHECK_MSG(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the take lost a thread the survey found past the first window");
    HOST_CHECK(ReleaseWatch == NULL);
    HOST_CHECK(QueuedOn(&Starved, 1));

    /* Without that proof the take looks for the thread within one window only */
    Reset();
    Queue(&Starved, 3, 8, 20);
    Queue(&Crowd[0], 3, 8, 40);
    PinTo(&Crowd[0], 3);
    Preempting = KI_BALANCE_SCAN_LIMIT - 1;
    Watch(OtherChoice);
    HOST_CHECK(KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(QueuedOn(&Starved, 1));

    Reset();
    Queue(&Starved, 3, 8, 20);
    Queue(&Crowd[0], 3, 8, 40);
    PinTo(&Crowd[0], 3);
    Preempting = KI_BALANCE_SCAN_LIMIT;
    Watch(OtherChoice);
    HOST_CHECK_MSG(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "the take walked past %d entries of processor 3's queue under its lock", KI_BALANCE_SCAN_LIMIT);
    HOST_CHECK(ReleaseWatch == NULL);
    HOST_CHECK(QueuedOn(&Starved, 3));
    HOST_CHECK(Pcr[1].Prcb.ReadySummary == 0);

    /* The chosen thread ran and its memory went away before the take: the take does not touch it */
    Reset();
    Gone = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Gone != MAP_FAILED);
    if (Gone == MAP_FAILED)
        return HOST_CHECK_DONE();
    HOST_CHECK(sizeof(KTHREAD) <= 4096);
    Queue(Gone, 3, 8, 20);
    Queue(&Recent, 3, 8, 0);
    Watch(RunAndFree);
    HOST_CHECK(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum));
    HOST_CHECK(KiReadyMarks[3].Chosen[8] == NULL);
    HOST_CHECK(QueuedOn(&Recent, 3));

    /* The chosen thread may no longer run on processor 1 when the take comes: it stays */
    Reset();
    Queue(&Starved, 3, 8, 20);
    Watch(Narrow);
    HOST_CHECK_MSG(!KiBalanceReadyQueues(&Pcr[1].Prcb, KiBalanceQuantum),
                   "a thread whose affinity no longer holds processor 1 was moved there");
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

    CheckDeferredYield();
    return HOST_CHECK_DONE();
}
