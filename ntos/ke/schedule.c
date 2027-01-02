/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Choosing which thread a processor runs next, and handing it over
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <libernt/smpdbg.h>
#include "keprivate.h"
#define NDEBUG
#include <debug.h>

#define KI_EMPTY_YIELD_FREE_NS 8000
#define KI_EMPTY_YIELD_GAP_NS 1000

typedef struct _KI_EMPTY_YIELD
{
    PKTHREAD Thread;
    LONGLONG Start;
    LONGLONG LastTime;
} KI_EMPTY_YIELD;

static KI_EMPTY_YIELD KiEmptyYields[KE_MAXIMUM_PROCESSORS];

static
ULONGLONG
KiTrackEmptyYield(
    _In_ PKPRCB Prcb,
    _In_ PKTHREAD Thread)
{
    KI_EMPTY_YIELD *Slot;
    LARGE_INTEGER Frequency;
    LONGLONG Now;
    LONGLONG Gap;
    LONGLONG Free;
    ULONGLONG Stall = 0;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(Prcb == KeGetCurrentPrcb());
    ASSERT(Thread == KeGetCurrentThread());
    ASSERT(Prcb->Number < KE_MAXIMUM_PROCESSORS);

    if (KI_EMPTY_YIELD_STALL_NS == 0)
        return 0;

    Slot = &KiEmptyYields[Prcb->Number];
    Now = KeQueryPerformanceCounter(&Frequency).QuadPart;
    ASSERT(Frequency.QuadPart > 0);
    Gap = (LONGLONG)(((ULONGLONG)Frequency.QuadPart * KI_EMPTY_YIELD_GAP_NS + 999999999ULL) / 1000000000ULL);
    Free = (LONGLONG)(((ULONGLONG)Frequency.QuadPart * KI_EMPTY_YIELD_FREE_NS + 999999999ULL) / 1000000000ULL);
    ASSERT(Gap > 0 && Free >= Gap);

    if ((Slot->Thread != Thread) || (Now - Slot->LastTime > Gap))
    {
        Slot->Thread = Thread;
        Slot->Start = Now;
    }
    ASSERT(Slot->Thread == Thread);

    if (Now - Slot->Start >= Free)
        Stall = ((ULONGLONG)Frequency.QuadPart * KI_EMPTY_YIELD_STALL_NS + 999999999ULL) / 1000000000ULL;

    Slot->LastTime = Now + (LONGLONG)Stall;
    return Stall;
}

static
VOID
KiStallEmptyYield(
    _In_ ULONGLONG Ticks)
{
    LONGLONG Start;

    if (Ticks == 0)
        return;
    Start = KeQueryPerformanceCounter(NULL).QuadPart;
    while ((ULONGLONG)(KeQueryPerformanceCounter(NULL).QuadPart - Start) < Ticks)
        YieldProcessor();
}

/* GLOBALS ********************************************************************/

/* Processors with nothing to run. A bit here is a promise to whoever is
   looking for somewhere to put a thread, not a lock on the processor. */
KAFFINITY KiIdleSummary[KE_MAXIMUM_GROUPS];

/* Of the idle processors above, those whose physical core is wholly idle.
   Placing a thread on one of these costs no sibling any throughput. */
KAFFINITY KiIdleSMTSummary[KE_MAXIMUM_GROUPS];

/* PRIVATE FUNCTIONS **********************************************************/

FORCEINLINE
BOOLEAN
KiThreadRunnableSet(
    _In_ PKTHREAD Thread,
    _Out_writes_(KE_MAXIMUM_GROUPS) KAFFINITY *Affinity)
{
    KI_PROCESSOR_SET NonParkedSet;

    if (!KiAndProcessorSets(Affinity, KiThreadAffinity(Thread), KeActiveProcessors.Bitmap))
        return FALSE;

    /*
     * A parked processor is still active but should not be given work while
     * anything unparked can take it.
     */
    KiGetNonParkedProcessorSet(NonParkedSet);
    if (KiAndProcessorSets(NonParkedSet, NonParkedSet, Affinity))
        KiCopyProcessorSet(Affinity, NonParkedSet);

    return TRUE;
}

FORCEINLINE
ULONG
KiFirstSetProcessor(
    _In_ const KAFFINITY *Set)
{
    ULONG Number = 0;
    BOOLEAN Found;

    Found = KiFindProcessorInSet(Set, 0, &Number);
    ASSERT(Found);
    UNREFERENCED_PARAMETER(Found);
    return Number;
}

FORCEINLINE
BOOLEAN
KiThreadMayRunElsewhere(
    _In_ PKTHREAD Thread,
    _In_ PKPRCB Prcb)
{
    const KAFFINITY *Affinity = KiThreadAffinity(Thread);
    KAFFINITY Usable;
    ULONG Word;

    for (Word = 0; Word < KiProcessorSetWords; Word++)
    {
        Usable = Affinity[Word] & KeActiveProcessors.Bitmap[Word];
        if (Word == KI_SET_WORD(Prcb->Number))
            Usable &= ~KI_SET_BIT(Prcb->Number);
        if (Usable != 0)
            return TRUE;
    }

    return FALSE;
}

/*
 * The idle summary is read by every processor and written by whichever one
 * changes its own state, under that processor's own lock. Nothing orders two
 * such writers against each other, so the whole word is updated atomically.
 * KAFFINITY is pointer-wide on every target, which is what makes the pointer
 * exchange the right primitive here.
 */
FORCEINLINE
VOID
KiUpdateAffinitySummary(
    _Inout_ KAFFINITY *Summary,
    _In_ KAFFINITY SetMask,
    _In_ KAFFINITY ClearMask)
{
    KAFFINITY Old, New;

    do
    {
        Old = *(volatile KAFFINITY *)Summary;
        New = (Old | SetMask) & ~ClearMask;
        if (New == Old)
            return;
    } while ((KAFFINITY)(ULONG_PTR)InterlockedCompareExchangePointer(
                 (PVOID volatile *)Summary,
                 (PVOID)(ULONG_PTR)New,
                 (PVOID)(ULONG_PTR)Old) != Old);
}

/*
 * Announces a processor as idle. Its bit also joins the summary of wholly idle
 * cores when every processor sharing its core is already idle: a thread placed
 * on such a processor takes throughput from nobody, which is worth more than
 * placing it on an idle processor whose sibling is busy.
 */
FORCEINLINE
VOID
KiMarkProcessorIdle(
    _In_ PKPRCB Prcb)
{
    ULONG Word = KI_SET_WORD(Prcb->Number);
    KAFFINITY Mask = KI_SET_BIT(Prcb->Number);
    KAFFINITY Siblings = (KAFFINITY)Prcb->MultiThreadProcessorSet;

    KiUpdateAffinitySummary(&KiIdleSummary[Word], Mask, 0);

    if ((Siblings == 0) || ((Siblings & ~Mask) == 0))
    {
        /* No siblings: the processor is a whole core on its own */
        KiUpdateAffinitySummary(&KiIdleSMTSummary[Word], Mask, 0);
        return;
    }

    if ((Siblings & ~*(volatile KAFFINITY *)&KiIdleSummary[Word]) == 0)
        KiUpdateAffinitySummary(&KiIdleSMTSummary[Word], Siblings, 0);
}

/*
 * Announces a processor as busy. Its whole core leaves the wholly-idle summary
 * with it: a sibling that is still idle is no longer free of competition, so
 * placing work there is no better than placing it anywhere else idle.
 */
FORCEINLINE
VOID
KiMarkProcessorBusy(
    _In_ PKPRCB Prcb)
{
    ULONG Word = KI_SET_WORD(Prcb->Number);
    KAFFINITY Mask = KI_SET_BIT(Prcb->Number);
    KAFFINITY Siblings = (KAFFINITY)Prcb->MultiThreadProcessorSet;

    KiUpdateAffinitySummary(&KiIdleSummary[Word], 0, Mask);
    KiUpdateAffinitySummary(&KiIdleSMTSummary[Word],
                            0,
                            (Siblings != 0) ? Siblings : Mask);
}

static
VOID
KiApplyThreadAdjustment(
    _Inout_ PKTHREAD Thread)
{
    KPRIORITY Priority;
    SCHAR Increment;
    UCHAR Reason;

    ASSERT(Thread->ThreadLock != 0);
    ASSERT(Thread->State == DeferredReady);
    Reason = Thread->AdjustReason;
    ASSERT(Reason == AdjustNone || Reason == AdjustUnwait || Reason == AdjustBoost);
    Increment = Thread->AdjustIncrement;
    Thread->AdjustReason = AdjustNone;
    Thread->AdjustIncrement = 0;

    if (KiGetThreadQuantum(Thread) <= 0)
        KiSetThreadQuantum(Thread, Thread->QuantumReset);

    if (Reason == AdjustNone)
        return;

    if (Thread->BasePriority >= LOW_REALTIME_PRIORITY)
    {
        KiSetThreadQuantum(Thread, Thread->QuantumReset);
        return;
    }

    if (Reason == AdjustUnwait)
    {
        if (Thread->DisableBoost || Increment <= 0)
            return;

        Priority = Thread->BasePriority + Increment;
    }
    else
    {
        Priority = Increment;
    }

    if (Priority > (LOW_REALTIME_PRIORITY - 1))
        Priority = LOW_REALTIME_PRIORITY - 1;

    if (Priority <= KiGetUnflooredPriority(Thread))
        return;

    ASSERT(Priority > Thread->BasePriority);
    Thread->PriorityDecrement = (Reason == AdjustBoost) ? Priority - Thread->BasePriority : 0;
    Thread->Priority = (SCHAR)KiApplyPriorityFloor(Thread, Priority);
}

/*
 * Where this thread should run. An idle processor is worth more than the ideal
 * one, because a thread placed on a busy processor waits for a quantum while an
 * idle processor would have started it at once. Among idle processors, one whose
 * whole core is idle is preferred: its siblings are not paying for the choice.
 */
static
BOOLEAN
KiProcessorsNotRunningDpcs(
    _Out_writes_(KE_MAXIMUM_GROUPS) KAFFINITY *Quiet,
    _In_ const KAFFINITY *Set)
{
    ULONG Processor;
    BOOLEAN Found, Any = FALSE;

    KiClearProcessorSet(Quiet);
    for (Found = KiFindProcessorInSet(Set, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(Set, Processor + 1, &Processor))
    {
        if (!KiProcessorBlock[Processor]->DpcRoutineActive)
        {
            KiAddProcessorToSet(Quiet, Processor);
            Any = TRUE;
        }
    }

    return Any;
}

volatile ULONG KiProcessorServiceLoad[MAXIMUM_PROCESSORS];

/* An idle processor whose recent ticks went this much to interrupts and DPCs is passed over for a lighter idle one */
#define KI_SERVICE_LOAD_HEAVY (KI_SERVICE_LOAD_SCALE / 4)

VOID
FASTCALL
KiAccountServiceLoad(
    _In_ PKPRCB Prcb,
    _In_ BOOLEAN Service,
    _In_ ULONG Ticks)
{
    ULONG Load;
    ULONG Tick;

    ASSERT(Prcb == KeGetCurrentPrcb());
    ASSERT(Prcb->Number < MAXIMUM_PROCESSORS);
    ASSERT(Ticks != 0);

    /* Only this processor writes its entry: an exponential average over about 16 ticks */
    Load = KiProcessorServiceLoad[Prcb->Number];
    ASSERT(Load <= KI_SERVICE_LOAD_SCALE);
    for (Tick = 0; Tick < Ticks && Tick < 64; Tick++)
    {
        Load -= Load / 16;
        if (Service)
            Load += KI_SERVICE_LOAD_SCALE / 16;
    }
    ASSERT(Load <= KI_SERVICE_LOAD_SCALE);
    KiProcessorServiceLoad[Prcb->Number] = Load;
}

static
ULONG
KiPreferLightProcessor(
    _In_ ULONG Chosen,
    _In_ const KAFFINITY *IdleSet)
{
    ULONG Best = Chosen;
    ULONG BestLoad;
    ULONG Processor;
    ULONG Load;
    BOOLEAN Found;

    ASSERT(Chosen < MAXIMUM_PROCESSORS);
    BestLoad = KiProcessorServiceLoad[Chosen];
    if (BestLoad <= KI_SERVICE_LOAD_HEAVY)
        return Chosen;

    for (Found = KiFindProcessorInSet(IdleSet, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(IdleSet, Processor + 1, &Processor))
    {
        ASSERT(Processor < MAXIMUM_PROCESSORS);
        Load = KiProcessorServiceLoad[Processor];
        if (Load < BestLoad / 2)
        {
            Best = Processor;
            BestLoad = Load;
        }
    }

    return Best;
}

static
ULONG
KiSelectTargetProcessor(
    _In_ PKTHREAD Thread,
    _Out_writes_(KE_MAXIMUM_GROUPS) KAFFINITY *Affinity)
{
    KI_PROCESSOR_SET IdleSet, Narrowed;
    ULONG Ideal = Thread->IdealProcessor;

    if (!KiThreadRunnableSet(Thread, Affinity))
    {
        /* Nothing it may use is running: leave it where it last was */
        return Thread->NextProcessor;
    }

    KiHeteroPreferredProcessorSet(Thread, Affinity);
    ASSERT(!KiIsProcessorSetEmpty(Affinity));

    if (KiAndProcessorSets(IdleSet, Affinity, KiIdleSummary))
    {
        ULONG Current = KeGetCurrentPrcb()->Number;
        BOOLEAN CurrentIdle;
        ULONG Chosen;

        CurrentIdle = KiIsProcessorInSet(IdleSet, Current) &&
                      (!KiDoProcessorSetsIntersect(IdleSet, KiHeteroPerformanceSet) ||
                       KiIsProcessorInSet(KiHeteroPerformanceSet, Current));

        /* A processor in the middle of a DPC is idle only in name: a thread sent there waits for the routine to end */
        if (KiProcessorsNotRunningDpcs(Narrowed, IdleSet))
            KiCopyProcessorSet(IdleSet, Narrowed);

        if (KiAndProcessorSets(Narrowed, IdleSet, KiHeteroPerformanceSet))
            KiCopyProcessorSet(IdleSet, Narrowed);

        /* An idle processor readying a thread from its own interrupt or DPC runs it next, without waking another */
        if (CurrentIdle)
            Chosen = Current;
        else if (KiIsProcessorInSet(IdleSet, Ideal))
            Chosen = Ideal;
        else if (KiAndProcessorSets(Narrowed, IdleSet, KiIdleSMTSummary))
            Chosen = KiFirstSetProcessor(Narrowed);
        else
            Chosen = KiFirstSetProcessor(IdleSet);

        return KiPreferLightProcessor(Chosen, IdleSet);
    }

    KiCheckProcessorUnpark(Thread);

    if (KiIsProcessorInSet(Affinity, Ideal))
        return Ideal;

    return KiFindIdealProcessor(Affinity, Ideal);
}

static
BOOLEAN
KiCanStealToProcessor(
    _In_ PKTHREAD Thread,
    _In_ ULONG TargetCpu)
{
    KI_PROCESSOR_SET Affinity, Narrowed;

    KiAndProcessorSets(Affinity, KiThreadAffinity(Thread), KeActiveProcessors.Bitmap);
    if (!KiIsProcessorInSet(Affinity, TargetCpu))
        return FALSE;

    KiCopyProcessorSet(Narrowed, Affinity);
    KiHeteroPreferredProcessorSet(Thread, Narrowed);
    if (!KiIsProcessorInSet(Narrowed, TargetCpu))
        return FALSE;

    KiGetNonParkedProcessorSet(Narrowed);
    return KiIsProcessorInSet(Narrowed, TargetCpu) || !KiDoProcessorSetsIntersect(Affinity, Narrowed);
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Puts a ready thread on a processor's queues. Unlike the current-processor
 * form in the dispatcher headers this may be a remote processor, so nothing
 * here may touch the current processor's own state.
 *
 * Entered with that processor's PRCB lock held; it is released before return.
 */
_Requires_lock_held_(Prcb->PrcbLock)
_Releases_lock_(Prcb->PrcbLock)
VOID
FASTCALL
KiQueueReadyThread(
    _Inout_ PKTHREAD Thread,
    _Inout_ PKPRCB Prcb)
{
    KPRIORITY Priority;
    BOOLEAN Preempted;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    /* The idle thread is never queued: it is what a processor falls back to */
    if (Thread == Prcb->IdleThread)
    {
        KiReleasePrcbLock(Prcb);
        return;
    }

    if (!KiIsProcessorInSet(KiThreadAffinity(Thread), Prcb->Number))
    {
        /* It may not run here after all; let the deferred pass place it again */
        Thread->State = DeferredReady;
        KiReleasePrcbLock(Prcb);
        KiInsertDeferredReadyList(Thread);
        return;
    }

    Priority = Thread->Priority;
    ASSERT((Priority >= 0) && (Priority <= HIGH_PRIORITY));

    Preempted = Thread->Preempted;
    Thread->Preempted = FALSE;
    Thread->State = Ready;
    Thread->NextProcessor = Prcb->Number;
    Thread->WaitTime = KeTickCount.LowPart;

    KiAssertReadyQueue(Prcb, Priority);

    /*
     * A thread that was taken off the processor before its turn ended goes
     * back to the front of its queue: it is owed the rest of that turn.
     */
    if (Preempted)
    {
        InsertHeadList(&Prcb->DispatcherReadyListHead[Priority],
                       &Thread->WaitListEntry);
    }
    else
    {
        InsertTailList(&Prcb->DispatcherReadyListHead[Priority],
                       &Thread->WaitListEntry);
    }

    Prcb->ReadySummary |= PRIORITY_MASK(Priority);
    KiAssertReadyQueue(Prcb, Priority);

    KiReleasePrcbLock(Prcb);
}

typedef struct DECLSPEC_CACHEALIGN _KI_PRIORITY_SCAN
{
    volatile LONG Sequence;
} KI_PRIORITY_SCAN;

static KI_PRIORITY_SCAN KiPriorityScans[KE_MAXIMUM_PROCESSORS];

static
ULONG
KiFindPreemptionTarget(
    _In_ PKTHREAD Thread,
    _In_reads_(KE_MAXIMUM_GROUPS) const KAFFINITY *Candidates)
{
    ULONG Processor, Best = KE_MAXIMUM_PROCESSORS;
    KPRIORITY Lowest = Thread->Priority;
    PKPRCB Prcb;
    PKTHREAD Current, Next;
    KPRIORITY Running;
    BOOLEAN Found;
    KI_PRIORITY_SCAN *Scan;
    ULONG Sequence;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(Thread->ThreadLock != 0);
    ASSERT(Thread->State == DeferredReady);
    ASSERT(KeGetCurrentPrcb()->Number < KE_MAXIMUM_PROCESSORS);
    Scan = &KiPriorityScans[KeGetCurrentPrcb()->Number];
    Sequence = (ULONG)InterlockedIncrement(&Scan->Sequence);
    ASSERT(Sequence & 1);
    for (Found = KiFindProcessorInSet(Candidates, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(Candidates, Processor + 1, &Processor))
    {
        Prcb = KiProcessorBlock[Processor];
        Current = ReadPointerNoFence((PVOID const volatile *)&Prcb->CurrentThread);
        Next = ReadPointerNoFence((PVOID const volatile *)&Prcb->NextThread);
        if (!Current || Current == Thread || Next == Thread || Next == Prcb->IdleThread)
            continue;
        Running = (UCHAR)ReadNoFence8((volatile CHAR *)&Current->Priority);
        if (Running >= Lowest)
            continue;
        if (Next && (UCHAR)ReadNoFence8((volatile CHAR *)&Next->Priority) >= Thread->Priority)
            continue;
        Lowest = Running;
        Best = Processor;
    }
    WriteRelease(&Scan->Sequence, (LONG)(Sequence + 1));
    return Best;
}

typedef enum
{
    KiPlaceOrQueue,
    KiTryPreferred,
    KiTryAlternate
} KI_PLACEMENT;

/*
 * Takes a thread that has been declared ready and gives it a processor: either
 * the processor it displaces something on, or a place in that processor's
 * queues. Notify is the processor to ask for a dispatch, or
 * KE_MAXIMUM_PROCESSORS. The caller asks once it has released the thread lock,
 * which is the first thing the thread takes when it runs there.
 */
static
BOOLEAN
KiTryPlaceReadyThread(
    _Inout_ PKTHREAD Thread,
    _In_ ULONG Processor,
    _In_ KI_PLACEMENT Placement,
    _Out_ PULONG Notify)
{
    PKPRCB Prcb;
    PKTHREAD Current, Displaced;
    KPRIORITY Priority = Thread->Priority;
    BOOLEAN Wake;

    ASSERT(Thread->ThreadLock != 0);
    ASSERT(Thread->State == DeferredReady);
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(Processor < KE_MAXIMUM_PROCESSORS);
    *Notify = KE_MAXIMUM_PROCESSORS;
    if ((Processor != Thread->NextProcessor) && KiDeferReadyWhileLeavingProcessor(Thread))
        return TRUE;
    Prcb = KiProcessorBlock[Processor];

    KiAcquirePrcbLock(Prcb);

    Current = Prcb->CurrentThread;
    if (Placement == KiTryAlternate && (!Current || Current == Thread || Current->Priority >= Priority))
    {
        KiReleasePrcbLock(Prcb);
        return FALSE;
    }

    Displaced = Prcb->NextThread;
    if ((Displaced != NULL) &&
        (Displaced != Thread) &&
        (Displaced != Prcb->IdleThread) &&
        (Priority > (KPRIORITY)Displaced->Priority))
    {
        ASSERT(Displaced->State == Standby);
        ASSERT(Displaced->NextProcessor == Processor);

        Thread->State = Standby;
        Thread->NextProcessor = Processor;
        Prcb->NextThread = Thread;

        KiQueueReadyThread(Displaced, Prcb);
        return TRUE;
    }

    /*
     * Displace what is running only when nothing else is already standing by
     * for that processor; two candidates would otherwise lose one of them.
     */
    if ((Prcb->NextThread == NULL) &&
        (Current != NULL) &&
        (Current != Thread) &&
        (Priority > (KPRIORITY)Current->Priority) &&
        !Current->DeferPreemption &&
        !((Current == Prcb->IdleThread) && Prcb->DpcRoutineActive &&
          KiThreadMayRunElsewhere(Thread, Prcb)))
    {
        if (Current != Prcb->IdleThread)
            Current->Preempted = TRUE;

        Thread->State = Standby;
        Thread->NextProcessor = Processor;
        Prcb->NextThread = Thread;
        KiMarkProcessorBusy(Prcb);
        Wake = (Current != Prcb->IdleThread) || KiArchIdleProcessorNeedsWake(Prcb);

        KiReleasePrcbLock(Prcb);

        if (SmpDbgEnabled)
            SmpDbgSchedulerIpi(Processor, Thread, (ULONG)Priority);

        if (Wake)
            *Notify = Processor;
        return TRUE;
    }

    if (Placement != KiPlaceOrQueue)
    {
        KiReleasePrcbLock(Prcb);
        return FALSE;
    }

    /*
     * A thread that asked not to be preempted keeps the processor, but the
     * request is remembered: the next time its turn comes up for review the
     * thread that should have displaced it gets its chance.
     */
    if ((Current != NULL) &&
        Current->DeferPreemption &&
        (Priority > (KPRIORITY)Current->Priority))
    {
        InterlockedBitTestAndSet((PLONG)&Current->ThreadFlags, KTHREAD_QUEUE_DEFER_PREEMPTION_BIT);
    }

    Wake = (Current == Prcb->IdleThread);
    KiQueueReadyThread(Thread, Prcb);

    /*
     * The processor was idle but something was already standing by for it, so
     * the dispatch interrupt it owes has been asked for already.
     */
    if (Wake)
        *Notify = Processor;
    return TRUE;
}

static
VOID
KiReleasePlacedThread(
    _Inout_ PKTHREAD Thread,
    _In_ ULONG Notify)
{
    KiReleaseThreadLock(Thread);
    if (Notify != KE_MAXIMUM_PROCESSORS)
        KiRescheduleThread(TRUE, Notify);
}

VOID
FASTCALL
KiDeferredReadyThread(
    _Inout_ PKTHREAD Thread)
{
    KI_PROCESSOR_SET Affinity;
    ULONG Target, Processor, Notify;
    BOOLEAN Placed;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KiAcquireThreadLock(Thread);
    ASSERT(Thread->State == DeferredReady);

    KiApplyThreadAdjustment(Thread);
    Target = KiSelectTargetProcessor(Thread, Affinity);
    KiRemoveProcessorFromSet(Affinity, Target);
    Placed = KiTryPlaceReadyThread(Thread, Target, KiIsProcessorSetEmpty(Affinity) ? KiPlaceOrQueue : KiTryPreferred, &Notify);
    while (!Placed)
    {
        Processor = KiFindPreemptionTarget(Thread, Affinity);
        if (Processor == KE_MAXIMUM_PROCESSORS)
        {
            KiTryPlaceReadyThread(Thread, Target, KiPlaceOrQueue, &Notify);
            break;
        }
        KiRemoveProcessorFromSet(Affinity, Processor);
        Placed = KiTryPlaceReadyThread(Thread, Processor, KiTryAlternate, &Notify);
    }

    KiReleasePlacedThread(Thread, Notify);
}

/*
 * Works through the threads this processor declared ready while it held the
 * dispatcher. They were only pushed onto a list then, because placing a thread
 * needs another processor's lock and the dispatcher must not be held across it.
 */
VOID
FASTCALL
KiProcessDeferredReadyList(
    _Inout_ PKPRCB Prcb)
{
    PSINGLE_LIST_ENTRY Entry;
    PKTHREAD Thread;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    while ((Entry = Prcb->DeferredReadyListHead.Next) != NULL)
    {
        Prcb->DeferredReadyListHead.Next = NULL;

        while (Entry != NULL)
        {
            Thread = CONTAINING_RECORD(Entry, KTHREAD, SwapListEntry);
            Entry = Entry->Next;
            KiDeferredReadyThread(Thread);
        }
    }
}

/*
 * Declares a thread ready. The work of placing it is deferred so that the
 * caller, which holds the thread's lock and an object's, never has to reach
 * for another processor's lock underneath them.
 */
VOID
NTAPI
KiReadyThread(
    _Inout_ PKTHREAD Thread)
{
    KiInsertDeferredReadyList(Thread);
}

/*
 * Picks the thread this processor runs next. When nothing is ready the idle
 * thread is the answer and the processor announces itself as available, which
 * is how another processor comes to place work here without an interrupt.
 *
 * Entered with the PRCB lock held.
 */
_Requires_lock_held_(Prcb->PrcbLock)
static
PKTHREAD
KiStealReadyThread(
    _Inout_ PKPRCB Prcb,
    _In_ KPRIORITY MinimumPriority);

PKTHREAD
FASTCALL
KiSelectNextThread(
    _Inout_ PKPRCB Prcb)
{
    PKTHREAD Thread;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    /* A thread queued elsewhere that outranks everything queued here runs here first */
    if (Prcb->ReadySummary != 0)
    {
        LONG Highest;

        BitScanReverse((PULONG)&Highest, Prcb->ReadySummary);
        if (Highest < HIGH_PRIORITY)
        {
            Thread = KiStealReadyThread(Prcb, Highest + 1);
            if (Thread != NULL)
            {
                ASSERT(Thread->State == Standby);
                ASSERT(Thread->NextProcessor == Prcb->Number);
                KiMarkProcessorBusy(Prcb);
                return Thread;
            }
        }
    }

    Thread = KiSelectReadyThread(0, Prcb);
    if (Thread != NULL)
    {
        KiMarkProcessorBusy(Prcb);
        Thread->NextProcessor = Prcb->Number;
        return Thread;
    }

    Prcb->IdleSchedule = FALSE;
    KiMarkProcessorIdle(Prcb);

    Thread = Prcb->IdleThread;
    Thread->NextProcessor = Prcb->Number;
    return Thread;
}

VOID
NTAPI
KiYieldStartupProcessor(
    _Inout_ PKPRCB Prcb,
    _Inout_ PKTHREAD StartupThread)
{
    ASSERT(Prcb == KeGetCurrentPrcb());
    ASSERT(Prcb->IdleThread == StartupThread);

    KfRaiseIrql(DISPATCH_LEVEL);
    KeSetPriorityThread(StartupThread, 0);

    KiAcquirePrcbLock(Prcb);
    if (Prcb->NextThread == NULL)
        KiMarkProcessorIdle(Prcb);
    KiReleasePrcbLock(Prcb);
}

/*
 * Takes the highest-priority thread on another processor's ready queues that
 * may run on this one. An idle processor does this so that work queued while
 * every processor was busy does not wait for its own processor to come free.
 * The other processor's lock is only tried, because this one's is held.
 */
_Requires_lock_held_(Prcb->PrcbLock)
static
PKTHREAD
KiStealReadyThread(
    _Inout_ PKPRCB Prcb,
    _In_ KPRIORITY MinimumPriority)
{
    ULONG Offset, Index;
    ULONG Count = KeProcessorCount;
    ULONG Floor = ~(PRIORITY_MASK(MinimumPriority) - 1);

    /* TODO: search by topology distance and keep a summary of processors with queued work instead of visiting every one */
    for (Offset = 1; Offset < Count; Offset++)
    {
        PKPRCB Remote;
        ULONG Summary;
        LONG Priority;

        Index = (Prcb->Number + Offset) % Count;
        Remote = KiProcessorBlock[Index];
        if ((Remote == NULL) || ((ReadNoFence((PLONG)&Remote->ReadySummary) & Floor) == 0))
            continue;

        if (InterlockedExchange((PLONG)&Remote->PrcbLock, 1) != 0)
            continue;

        KI_SMP_CHECK(KiTrackAcquire(KiLockPrcb, TRUE));
        for (Summary = Remote->ReadySummary & Floor; Summary != 0; Summary &= ~PRIORITY_MASK(Priority))
        {
            PLIST_ENTRY Head, Entry;

            BitScanReverse((PULONG)&Priority, Summary);
            KiAssertReadyQueue(Remote, Priority);
            Head = &Remote->DispatcherReadyListHead[Priority];

            for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
            {
                PKTHREAD Thread = CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry);

                ASSERT(Thread->State == Ready);
                ASSERT(Thread != Remote->IdleThread);
                if (!KiIsProcessorInSet(KiThreadAffinity(Thread), Prcb->Number))
                    continue;
                if (!KiCanStealToProcessor(Thread, Prcb->Number))
                    continue;
                if (KiThreadLeavingProcessor(Thread))
                    continue;

                KiReadyQueueRemove(Remote, Thread, Priority);

                /* Off that queue for good before its lock goes: nothing may unlink it again there */
                Thread->NextProcessor = Prcb->Number;
                Thread->State = Standby;

                KiAssertReadyQueue(Remote, Priority);
                KiReleasePrcbLock(Remote);
                return Thread;
            }
        }

        KiReleasePrcbLock(Remote);
    }

    return NULL;
}

/*
 * What the idle loop asks for once it has been told there is work. Answers the
 * ready thread to run, or the idle thread itself when none is ready.
 *
 * Entered and left with the PRCB lock held; the idle loop makes the thread current.
 */
_Requires_lock_held_(Prcb->PrcbLock)
PKTHREAD
FASTCALL
KiIdleSchedule(
    _Inout_ PKPRCB Prcb)
{
    PKTHREAD Thread;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    Prcb->IdleSchedule = FALSE;

    Thread = KiSelectReadyThread(0, Prcb);
    if (Thread == NULL)
        Thread = KiStealReadyThread(Prcb, 0);

    if (Thread == NULL) return Prcb->IdleThread;

    Thread->NextProcessor = Prcb->Number;
    return Thread;
}

VOID
FASTCALL
KiYieldDelayExecution(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKTHREAD Next;
    PKPRCB Prcb;
    KIRQL OldIrql;
    BOOLEAN Yielded;
    ULONGLONG Stall = 0;

    OldIrql = KeRaiseIrqlToSynchLevel();
    Prcb = KeGetCurrentPrcb();
    KiAcquirePrcbLock(Prcb);

    if (Prcb->NextThread == NULL)
    {
        /* FIXME: Windows 11 gives the processor back to a higher-priority yielder after about 2.5 ms; here the thread it yielded to keeps its whole turn */
        Next = KiSelectReadyThread(0, Prcb);
        if (Next == NULL)
            Next = KiStealReadyThread(Prcb, Thread->Priority);

        if (Next != NULL)
        {
            Next->State = Standby;
            Next->NextProcessor = Prcb->Number;
            Prcb->NextThread = Next;
            Thread->Preempted = FALSE;
        }
    }

    Yielded = (Prcb->NextThread != NULL);
    if (!Yielded)
        Stall = KiTrackEmptyYield(Prcb, Thread);

    KiReleasePrcbLock(Prcb);
    KiExitDispatcher(OldIrql);

    KiStallEmptyYield(Stall);
}

/*
 * Gives the processor up. Returns the status the wait ended with, which is only
 * known once this thread runs again.
 *
 * Entered at SYNCH_LEVEL with the thread's wait already committed and no lock
 * held; returns at the thread's own wait IRQL.
 */
LONG_PTR
FASTCALL
KiSwapThread(
    _Inout_ PKTHREAD Thread,
    _Inout_ PKPRCB Prcb,
    _In_ BOOLEAN NormalWait)
{
    KIRQL WaitIrql = Thread->WaitIrql;
    PKTHREAD NextThread;
    LONG_PTR WaitStatus;
    BOOLEAN ApcPending;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(Thread == Prcb->CurrentThread);

    /*
     * While this thread is off the processor it does not count against its
     * queue's concurrency, so another thread may be let through. A thread
     * blocking on the queue itself has already accounted for that.
     */
    if (NormalWait && (Thread->Queue != NULL) &&
        (Thread->WaitReason != WrQueue))
    {
        KxActivateWaiterQueue(Thread);
    }

    /* Placing these needs other processors' locks, so it happens unlocked */
    KiCheckDeferredReadyList(Prcb);

    KiAcquirePrcbLock(Prcb);

    NextThread = Prcb->NextThread;
    if (NextThread != NULL)
    {
        Prcb->NextThread = NULL;
    }
    else
    {
        NextThread = KiSelectNextThread(Prcb);
    }

    ASSERT(NextThread != NULL);

    if (NextThread == Thread)
    {
        /* Another processor ended the wait and placed the thread here before it could leave */
        ASSERT(Prcb->CurrentThread == Thread);
        Thread->State = Running;
        KiReleasePrcbLock(Prcb);

        ApcPending = Thread->ApcState.KernelApcPending &&
                     (Thread->SpecialApcDisable == 0) &&
                     (WaitIrql == PASSIVE_LEVEL);
    }
    else
    {
        NextThread->State = Running;
        Prcb->CurrentThread = NextThread;

        KiReleasePrcbLock(Prcb);

        /* The incoming thread must be off whatever processor last ran it */
        KiWaitForThreadSwapOut(NextThread);

        ApcPending = KiSwapContext(WaitIrql, Thread);
    }

    if (NormalWait)
        KiEndThreadWait(Thread);

    /*
     * Back on this thread's own stack. A kernel APC that came in while it was
     * blocked is delivered now, before the caller sees the wait status.
     */
    WaitStatus = Thread->WaitStatus;

    if (ApcPending)
    {
        ASSERT(WaitIrql == PASSIVE_LEVEL);
        KeLowerIrql(APC_LEVEL);
        KiDeliverApc(KernelMode, NULL, NULL);
    }

    KeLowerIrql(WaitIrql);
    return WaitStatus;
}

/* The queue may change between reading NextProcessor and locking it, so both are checked again under the lock */
static
PKPRCB
KiAcquireReadyThreadPrcb(
    _In_ PKTHREAD Thread)
{
    PKPRCB Prcb;
    ULONG Processor;

    for (;;)
    {
        Processor = Thread->NextProcessor;
        Prcb = KiProcessorBlock[Processor];
        KiAcquirePrcbLock(Prcb);

        if (Thread->State != Ready)
        {
            KiReleasePrcbLock(Prcb);
            return NULL;
        }

        if (Thread->NextProcessor == Processor)
            return Prcb;

        KiReleasePrcbLock(Prcb);
    }
}

/*
 * Moves a thread to a new priority, honouring whichever floors are in force.
 * The caller holds the thread lock, and the PRCB lock of the processor the
 * thread is queued on if it is queued at all.
 */
VOID
FASTCALL
KiSetPriorityThread(
    _Inout_ PKTHREAD Thread,
    _In_ KPRIORITY Priority)
{
    PKPRCB Prcb;
    KPRIORITY OldPriority, QueuedPriority;
    PKTHREAD Current, Better;
    ULONG Processor;
    UCHAR State;

    ASSERT((Priority >= 0) && (Priority <= HIGH_PRIORITY));
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    Priority = KiApplyPriorityFloor(Thread, Priority);

    for (;;)
    {
        if (Thread->Priority == (SCHAR)Priority)
            return;

        State = Thread->State;

        if (State == Ready)
        {
            /*
             * A queued thread has to change queue, and the summary bit of the
             * queue it leaves goes with it when that queue empties.
             */
            Prcb = KiAcquireReadyThreadPrcb(Thread);
            if (Prcb == NULL)
                continue;

            /* The queue it is on now, read under the lock that owns it */
            QueuedPriority = Thread->Priority;

            KiAssertReadyQueue(Prcb, QueuedPriority);
            KiReadyQueueRemove(Prcb, Thread, QueuedPriority);

            Thread->Priority = (SCHAR)Priority;
            Thread->Preempted = FALSE;
            Thread->State = DeferredReady;
            KiReleasePrcbLock(Prcb);

            /* Placed again on the way out of the dispatcher, where it can displace the running thread */
            KiInsertDeferredReadyList(Thread);
            return;
        }

        if ((State == Standby) || (State == Running))
        {
            Processor = Thread->NextProcessor;
            Prcb = KiProcessorBlock[Processor];
            KiAcquirePrcbLock(Prcb);

            /*
             * The priority indexes the queue the thread is placed on, so it may
             * only be written under the lock of the processor that owns it. A
             * thread that moved on since its state was read is looked at again.
             */
            if ((Thread->State != State) || (Thread->NextProcessor != Processor))
            {
                KiReleasePrcbLock(Prcb);
                continue;
            }

            OldPriority = Thread->Priority;
            Thread->Priority = (SCHAR)Priority;

            /*
             * Lowering a thread that holds a processor can make a queued one
             * the better choice; let that processor pick again.
             */
            if (Priority < OldPriority)
            {
                if (State == Standby)
                {
                    if (Prcb->NextThread == Thread)
                    {
                        Better = KiSelectReadyThread(Priority + 1, Prcb);
                        if (Better == NULL)
                            Better = KiStealReadyThread(Prcb, Priority + 1);
                        if (Better != NULL)
                        {
                            ASSERT(Better != Thread);
                            Better->State = Standby;
                            Better->NextProcessor = Processor;
                            Prcb->NextThread = Better;
                            KiQueueReadyThread(Thread, Prcb);
                            return;
                        }
                    }
                }
                else
                {
                    Current = Prcb->CurrentThread;
                    if ((Current == Thread) && (Prcb->NextThread == NULL))
                    {
                        Better = KiSelectReadyThread(Priority + 1, Prcb);
                        if (Better == NULL)
                            Better = KiStealReadyThread(Prcb, Priority + 1);
                        if (Better != NULL)
                        {
                            Better->State = Standby;
                            Better->NextProcessor = Processor;
                            Prcb->NextThread = Better;
                            Thread->Preempted = TRUE;
                            KiReleasePrcbLock(Prcb);
                            KiRescheduleThread(TRUE, Processor);
                            return;
                        }
                    }
                }
            }

            KiReleasePrcbLock(Prcb);
            return;
        }

        Thread->Priority = (SCHAR)Priority;
        return;
    }
}

/*
 * Confines a thread to a set of processors. A thread already running somewhere
 * the new set excludes is moved off it; one that is queued there is queued
 * again where it is allowed to be.
 *
 * Entered with the thread lock held at SYNCH_LEVEL.
 */
VOID
FASTCALL
KiSetAffinityThread(
    _Inout_ PKTHREAD Thread,
    _In_ const KAFFINITY *Affinity)
{
    KAFFINITY *Target = KiThreadAffinity(Thread);
    KI_PROCESSOR_SET Usable;
    PKPRCB Prcb;
    ULONG Processor, Word;
    BOOLEAN Found;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    Found = KiAndProcessorSets(Usable, Affinity, KeActiveProcessors.Bitmap);
    ASSERT(Found);
    UNREFERENCED_PARAMETER(Found);

    /* A processor that reads the set without this lock tests one bit of it, and must never find the set empty */
    for (Word = 0; Word < KiProcessorSetWords; Word++)
        *(volatile KAFFINITY *)&Target[Word] = Target[Word] | Affinity[Word];
    for (Word = 0; Word < KiProcessorSetWords; Word++)
        *(volatile KAFFINITY *)&Target[Word] = Affinity[Word];
    Thread->AffinityVersion++;

    /*
     * Keep the ideal processor inside the new set; otherwise every placement
     * would start from a processor the thread may not use.
     */
    if (!KiIsProcessorInSet(Affinity, Thread->IdealProcessor))
        Thread->IdealProcessor = KiFirstSetProcessor(Usable);

    /* The state is read without the lock that changes it, so a thread that moved on is looked at again */
Retry:
    switch (Thread->State)
    {
        case Ready:
        {
            if (KiIsProcessorInSet(Affinity, Thread->NextProcessor))
                break;

            Prcb = KiAcquireReadyThreadPrcb(Thread);
            if (Prcb == NULL)
                goto Retry;

            if (KiIsProcessorInSet(Affinity, Prcb->Number))
            {
                KiReleasePrcbLock(Prcb);
                break;
            }

            KiAssertReadyQueue(Prcb, Thread->Priority);
            KiReadyQueueRemove(Prcb, Thread, Thread->Priority);

            Thread->State = DeferredReady;
            KiReleasePrcbLock(Prcb);

            KiInsertDeferredReadyList(Thread);
            break;
        }

        case Standby:
        {
            Processor = Thread->NextProcessor;
            if (KiIsProcessorInSet(Affinity, Processor))
                break;

            Prcb = KiProcessorBlock[Processor];
            KiAcquirePrcbLock(Prcb);

            if (Prcb->NextThread == Thread)
            {
                Prcb->NextThread = NULL;
                KiReleasePrcbLock(Prcb);
                KiInsertDeferredReadyList(Thread);
                break;
            }

            KiReleasePrcbLock(Prcb);
            goto Retry;
        }

        case Running:
        {
            Processor = Thread->NextProcessor;
            if (KiIsProcessorInSet(Affinity, Processor))
                break;

            /*
             * It is running where it is no longer allowed to. Asking that
             * processor to dispatch moves it at the next safe point; the
             * ready path will then place it inside the new set.
             */
            Prcb = KiProcessorBlock[Processor];
            KiAcquirePrcbLock(Prcb);
            if (Prcb->CurrentThread != Thread)
            {
                KiReleasePrcbLock(Prcb);
                goto Retry;
            }
            if (Prcb->NextThread == NULL)
            {
                /* What it picks is off the ready queue from here on, so it must not still look ready */
                Prcb->NextThread = KiSelectNextThread(Prcb);
                Prcb->NextThread->State = Standby;
            }
            ASSERT(Prcb->NextThread != Thread);
            KiReleasePrcbLock(Prcb);
            KiRescheduleThread(TRUE, Processor);
            break;
        }

        default:
            break;
    }
}

/*
 * Charges the wait decrement against a thread's turn. A thread that waits
 * repeatedly inside one turn still uses it up, which is what keeps a tight
 * wait loop from holding a processor indefinitely.
 */
VOID
NTAPI
KiAdjustQuantumThread(
    _Inout_ PKTHREAD Thread)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    KPRIORITY Priority;

    ASSERT(Thread == Prcb->CurrentThread);

    KiAcquireThreadLock(Thread);
    if (Thread->BasePriority >= LOW_REALTIME_PRIORITY || Thread->DisableQuantum ||
        !KiDecrementThreadQuantum(Thread, WAIT_QUANTUM_DECREMENT))
    {
        KiReleaseThreadLock(Thread);
        return;
    }

    /* The turn is over: hand back the boost and start a new one */
    KiSetThreadQuantum(Thread, Thread->QuantumReset);

    Priority = KiComputeNewPriority(Thread, 1);
    if (Priority < Thread->BasePriority)
        Priority = Thread->BasePriority;

    KiSetPriorityThread(Thread, Priority);
    KiReleaseThreadLock(Thread);

    KiAcquirePrcbLock(Prcb);
    if ((Prcb->NextThread == NULL) && (Prcb->CurrentThread == Thread))
    {
        PKTHREAD Next = KiSelectReadyThread(Thread->Priority, Prcb);

        if (Next != NULL)
        {
            Next->State = Standby;
            Next->NextProcessor = Prcb->Number;
            Prcb->NextThread = Next;
        }
    }
    KiReleasePrcbLock(Prcb);
}

/*
 * Gives the processor to the thread standing by for it. The architecture's
 * dispatch interrupt asks for a turn to be ended and expects the switch to have
 * happened when that returns; the outgoing thread queues behind its peers.
 */
static
VOID
KiSwitchToStandbyThread(
    _Inout_ PKPRCB Prcb,
    _Inout_ PKTHREAD Thread)
{
    PKTHREAD NextThread;
    KIRQL OldIrql;

    if (Prcb->NextThread == NULL)
        return;

    /* The idle loop takes a standby thread itself, and the idle thread is never put on a queue */
    if (Thread == Prcb->IdleThread)
        return;

    OldIrql = KeRaiseIrqlToSynchLevel();
    KiAcquirePrcbLock(Prcb);

    NextThread = Prcb->NextThread;
    if ((NextThread == NULL) || KiConsumeSelfNextThread(Prcb, Thread))
    {
        KiReleasePrcbLock(Prcb);
        KeLowerIrql(OldIrql);
        return;
    }

    Prcb->NextThread = NULL;
    Prcb->CurrentThread = NextThread;
    NextThread->State = Running;

    Thread->WaitReason = WrQuantumEnd;
    Thread->NextProcessor = Prcb->Number;
    KxQueueReadyThread(Thread, Prcb);

    /* A thread placed here by another processor may still be leaving it */
    KiWaitForThreadSwapOut(NextThread);

    KiSwapContext(APC_LEVEL, Thread);

    KeLowerIrql(OldIrql);
}

/*
 * The end of a thread's turn, reached from the clock interrupt by way of a
 * dispatch interrupt. The thread keeps running only if nothing of its priority
 * or better is waiting for this processor.
 */
VOID
NTAPI
KiQuantumEnd(VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    PKTHREAD Thread = Prcb->CurrentThread;
    PKTHREAD Next;
    KPRIORITY Priority;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (SmpDbgEnabled)
        SmpDbgQuantumEnd(Prcb->Number);

    Prcb->QuantumEnd = FALSE;

    /* The thread working through threaded DPCs gives the processor up when its queue is empty, not when the clock says so */
    if (KiIsDpcThreadBusy(Prcb, Thread))
    {
        KiSetThreadQuantum(Thread, Thread->QuantumReset);
        return;
    }

    if (Thread != Prcb->IdleThread)
        KiCheckProcessorUnpark(Thread);

    /*
     * A preemption that was deferred is honoured here. This is the point the
     * thread agreed to: it asked not to be interrupted mid-operation, not to
     * keep the processor indefinitely.
     */
    if (Thread->QueueDeferPreemption)
    {
        InterlockedAnd((PLONG)&Thread->ThreadFlags,
                       ~((1L << KTHREAD_QUEUE_DEFER_PREEMPTION_BIT) | (1L << KTHREAD_DEFER_PREEMPTION_BIT)));
        Thread->WaitReason = WrDeferredPreempt;

        KiAcquirePrcbLock(Prcb);
        if (Prcb->NextThread == NULL)
        {
            Next = KiSelectReadyThread(Thread->Priority + 1, Prcb);
            if (Next != NULL)
            {
                Next->State = Standby;
                Next->NextProcessor = Prcb->Number;
                Prcb->NextThread = Next;
                Thread->Preempted = TRUE;
            }
        }
        KiReleasePrcbLock(Prcb);
    }

    /* An expired turn is replenished whether or not the thread keeps running */
    if (!KiIsThreadQuantumExpired(Thread))
    {
        KiAcquirePrcbLock(Prcb);
        if (Prcb->NextThread == NULL)
        {
            Next = KiSelectReadyThread(Thread->Priority + 1, Prcb);
            if (Next != NULL)
            {
                Next->State = Standby;
                Next->NextProcessor = Prcb->Number;
                Prcb->NextThread = Next;
                Thread->Preempted = TRUE;
            }
        }
        KiReleasePrcbLock(Prcb);
        KiSwitchToStandbyThread(Prcb, Thread);
        return;
    }

    KiAcquireThreadLock(Thread);

    KiSetThreadQuantum(Thread, Thread->QuantumReset);

    /* A turn that ran out goes to the back of its queue, even behind a preemption already standing by */
    Thread->Preempted = FALSE;

    if ((Thread->BasePriority < LOW_REALTIME_PRIORITY) &&
        !Thread->DisableQuantum)
    {
        Priority = KiComputeNewPriority(Thread, 1);
        KiSetPriorityThread(Thread, Priority);
    }

    KiReleaseThreadLock(Thread);

    if (Thread == Prcb->IdleThread)
        return;

    /* A thread waiting on another processor takes this turn before the thread that just used one up runs again */
    KiBalanceReadyQueues(Prcb, KiBalanceQuantum);

    KiAcquirePrcbLock(Prcb);

    if (Prcb->NextThread == NULL)
    {
        Next = KiSelectReadyThread(Thread->Priority, Prcb);
        if (Next != NULL)
        {
            Next->State = Standby;
            Next->NextProcessor = Prcb->Number;
            Prcb->NextThread = Next;
            Thread->Preempted = FALSE;
        }
    }

    if ((Prcb->NextThread == NULL) && KiShouldVacateProcessor(Thread, Prcb))
    {
        Prcb->IdleThread->State = Standby;
        Prcb->NextThread = Prcb->IdleThread;
    }

    KiReleasePrcbLock(Prcb);

    KiSwitchToStandbyThread(Prcb, Thread);
}

static
VOID
KiWaitForPriorityScans(VOID)
{
    ULONG Processor;
    LONG Sequence;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(KeProcessorCount <= KE_MAXIMUM_PROCESSORS);
    /* Only a scan started before switch-out can still hold the departing thread. */
    KeMemoryBarrier();
    for (Processor = 0; Processor < KeProcessorCount; ++Processor)
    {
        Sequence = ReadAcquire(&KiPriorityScans[Processor].Sequence);
        if (Sequence & 1)
        {
            while (ReadAcquire(&KiPriorityScans[Processor].Sequence) == Sequence)
                YieldProcessor();
        }
    }
}

/*
 * Hands a dead thread to whoever reaps it. The thread cannot do this for
 * itself: its stack is still in use until the switch away from it completes.
 */
VOID
FASTCALL
KiQueueThreadForReaping(
    _Inout_ PKTHREAD Thread)
{
    PETHREAD EThread = CONTAINING_RECORD(Thread, ETHREAD, Tcb);
    PVOID Head, Next;

    ASSERT(Thread->State == Terminated);
    KiWaitForPriorityScans();

    /*
     * The reaper's list is a lock-free stack: the thread being reaped cannot
     * take a lock, because this runs on the processor that just switched away
     * from its stack.
     */
    do
    {
        Head = PspReaperListHead.Flink;
        EThread->ReaperLink = (PETHREAD)Head;
        Next = Head;
    } while (InterlockedCompareExchangePointer((PVOID volatile *)&PspReaperListHead.Flink,
                                               EThread,
                                               Next) != Next);

    /*
     * Only the thread that found the list empty owes the reaper a wake-up. This
     * runs at SYNCH_LEVEL right after a switch, so the work item goes into the
     * worker queue under the queue's own lock rather than through ExQueueWorkItem.
     */
    if (Head == NULL)
    {
        KiAcquireDispatcherObject(&ExWorkerQueue[CriticalWorkQueue].WorkerQueue.Header);
        KiInsertQueue(&ExWorkerQueue[CriticalWorkQueue].WorkerQueue,
                      &PspReaperWorkItem.List,
                      FALSE);
        KiReleaseDispatcherObject(&ExWorkerQueue[CriticalWorkQueue].WorkerQueue.Header);
    }
}

/*
 * Looks for a processor in the given set that is the least busy. Used when no
 * idle processor is available and the ideal one is out of bounds, so the answer
 * only has to be the best of a set of busy processors.
 */
ULONG
NTAPI
KiFindIdealProcessor(
    _In_ const KAFFINITY *ProcessorSet,
    _In_ ULONG OriginalIdealProcessor)
{
    ULONG Best = OriginalIdealProcessor;
    ULONG BestSummary = MAXULONG;
    ULONG Processor;
    BOOLEAN Found;
    PKPRCB Prcb;
    ULONG Summary;

    if (KiIsProcessorSetEmpty(ProcessorSet))
        return OriginalIdealProcessor;

    if (!KiIsProcessorInSet(ProcessorSet, OriginalIdealProcessor))
        Best = KiFirstSetProcessor(ProcessorSet);

    for (Found = KiFindProcessorInSet(ProcessorSet, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(ProcessorSet, Processor + 1, &Processor))
    {
        Prcb = KiProcessorBlock[Processor];
        if (Prcb == NULL)
            continue;

        /*
         * The ready summary is a good enough measure of load here: its highest
         * set bit is the best thread already queued, and a processor with
         * nothing queued at all reads as zero.
         */
        Summary = Prcb->ReadySummary;
        if (Summary == 0)
            return Processor;

        if (Summary < BestSummary)
        {
            BestSummary = Summary;
            Best = Processor;
        }
    }

    return Best;
}

/* Entries one balance looks at under a remote processor's lock, so the hold stays short however deep the queue */
#define KI_BALANCE_SCAN_LIMIT 32

KI_READY_MARKS KiReadyMarks[KE_MAXIMUM_PROCESSORS];

/*
 * Pulls work towards a processor that has none. Only a thread that may run on
 * the target is taken, and only from a processor that would still have work
 * left, so balancing never empties one queue to fill another.
 */
BOOLEAN
FASTCALL
KiBalanceReadyQueues(
    _Inout_ PKPRCB Target,
    _In_ KI_BALANCE_REASON Reason)
{
    PKPRCB Source, BestSource = NULL;
    PKTHREAD Thread, BestThread = NULL;
    PKI_READY_MARKS Marks;
    PKI_READY_PLACE Place;
    PLIST_ENTRY Head, Entry;
    ULONG Processor, Summary, BestWaitTime = 0, Own, Scanned, Notify;
    LONG Priority, BestPriority = -1;
    BOOLEAN Found, Mine;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(Target->Number < KE_MAXIMUM_PROCESSORS);
    Place = &KiReadyMarks[Target->Number].Place;

    /* Only work better than anything this processor already has queued is worth pulling over */
    Own = ReadNoFence((PLONG)&Target->ReadySummary);
    if (Own != 0)
    {
        BitScanReverse((PULONG)&BestPriority, Own);
        if (BestPriority >= HIGH_PRIORITY)
            return FALSE;
        BestPriority++;
    }

    /* The thread that has waited longest at the best priority any queue holds is the one owed a processor */
    for (Found = KiFindProcessorInSet(KeActiveProcessors.Bitmap, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(KeActiveProcessors.Bitmap, Processor + 1, &Processor))
    {
        Source = KiProcessorBlock[Processor];
        if ((Source == NULL) || (Source == Target))
            continue;

        /* One queued thread is that processor's own next turn; leave it */
        if (Source->ReadySummary == 0)
            continue;

        KiAcquirePrcbLock(Source);

        ASSERT(Source->Number < KE_MAXIMUM_PROCESSORS);
        Marks = &KiReadyMarks[Source->Number];
        Mine = Place->Held && (Place->Source == Source->Number);
        Scanned = 0;
        for (Summary = Source->ReadySummary; Summary != 0; Summary &= ~PRIORITY_MASK(Priority))
        {
            BitScanReverse((PULONG)&Priority, Summary);
            if (Priority < BestPriority)
                break;

            /* This processor's earlier passes went through the lists above its place: it goes on from there */
            if (Mine && (Priority > Place->Priority))
                continue;

            KiAssertReadyQueue(Source, Priority);
            Head = &Source->DispatcherReadyListHead[Priority];
            Entry = (Mine && (Priority == Place->Priority)) ? Place->Entry : Head;
            if (Entry != Head)
            {
                ASSERT(Entry->Flink->Blink == Entry);
                ASSERT(Entry->Blink->Flink == Entry);
                ASSERT(CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry)->State == Ready);
                ASSERT(CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry)->NextProcessor == Source->Number);
                ASSERT(CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry)->Priority == Priority);
            }

            for (Entry = Entry->Flink;
                 (Entry != Head) && (Scanned < KI_BALANCE_SCAN_LIMIT);
                 Entry = Entry->Flink)
            {
                Scanned++;
                Thread = CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry);
                if ((Thread->State != Ready) ||
                    !KiIsProcessorInSet(KiThreadAffinity(Thread), Target->Number) ||
                    !KiCanStealToProcessor(Thread, Target->Number) ||
                    KiThreadLeavingProcessor(Thread))
                {
                    continue;
                }

                /* A preempted thread goes back to the head with a fresh tick, so every entry of the window is compared */
                if ((BestThread == NULL) || (Priority > BestPriority) || ((LONG)(Thread->WaitTime - BestWaitTime) < 0))
                {
                    BestSource = Source;
                    BestThread = Thread;
                    BestPriority = Priority;
                    BestWaitTime = Thread->WaitTime;
                }
            }

            if ((Priority == BestPriority) || (Scanned == KI_BALANCE_SCAN_LIMIT))
                break;
        }

        if (Scanned == KI_BALANCE_SCAN_LIMIT)
        {
            /* This processor's next pass goes on after the last entry this one looked at, whatever others passed over */
            if (!Place->Held)
            {
                Place->Held = TRUE;
                Place->Source = Source->Number;
                KiAddProcessorToSet(Marks->Placed, Target->Number);
                Mine = TRUE;
            }
            if (Mine)
            {
                Place->Entry = Entry->Blink;
                Place->Priority = Priority;
            }
        }
        else if (Mine && (Place->Priority >= BestPriority))
        {
            /* It went through every list here that could give it work: its next pass starts at the top */
            Place->Held = FALSE;
            Place->Entry = NULL;
            KiRemoveProcessorFromSet(Marks->Placed, Target->Number);
        }

        if (BestSource == Source)
            Marks->Chosen[BestPriority] = &BestThread->WaitListEntry;

        KiReleasePrcbLock(Source);
    }

    if (BestThread == NULL)
        return FALSE;

    Source = BestSource;
    Priority = BestPriority;

    KiAcquirePrcbLock(Source);

    /* The survey dropped each lock: take the thread only if that queue still holds it, it may have run and gone since */
    Marks = &KiReadyMarks[Source->Number];
    Thread = NULL;
    if (Marks->Chosen[Priority] == &BestThread->WaitListEntry)
    {
        Thread = BestThread;
    }
    else if (Source->ReadySummary & PRIORITY_MASK(Priority))
    {
        Head = &Source->DispatcherReadyListHead[Priority];
        for (Entry = Head->Flink, Scanned = 0;
             (Entry != Head) && (Scanned < KI_BALANCE_SCAN_LIMIT);
             Entry = Entry->Flink, Scanned++)
        {
            if (CONTAINING_RECORD(Entry, KTHREAD, WaitListEntry) == BestThread)
            {
                Thread = BestThread;
                break;
            }
        }
    }

    if ((Thread == NULL) ||
        (Thread->State != Ready) ||
        !KiIsProcessorInSet(KiThreadAffinity(Thread), Target->Number) ||
        !KiCanStealToProcessor(Thread, Target->Number) ||
        KiThreadLeavingProcessor(Thread))
    {
        KiReleasePrcbLock(Source);
        return FALSE;
    }

    ASSERT(Thread->Priority == Priority);
    ASSERT(Thread->NextProcessor == Source->Number);
    KiAssertReadyQueue(Source, Priority);
    KiReadyQueueRemove(Source, Thread, Priority);

    Thread->State = DeferredReady;
    KiReleasePrcbLock(Source);

    KiAcquireThreadLock(Thread);
    Thread->NextProcessor = Target->Number;
    Thread->AdjustReason = AdjustNone;
    KiApplyThreadAdjustment(Thread);
    KiTryPlaceReadyThread(Thread, Target->Number, KiPlaceOrQueue, &Notify);
    KiReleasePlacedThread(Thread, Notify);

    KiCheckDeferredReadyList(KeGetCurrentPrcb());

    if (Reason == KiBalanceIdle)
        KiRescheduleThread(TRUE, Target->Number);

    return TRUE;
}

/*
 * Gives up the rest of this thread's turn to anything else that is ready. The
 * answer tells the caller whether anything took it.
 */
NTSTATUS
NTAPI
NtYieldExecution(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKPRCB Prcb;
    PKTHREAD Next;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_NO_YIELD_PERFORMED;
    ULONGLONG Stall = 0;

    OldIrql = KeRaiseIrqlToSynchLevel();
    Prcb = KeGetCurrentPrcb();

    if (Prcb->ReadySummary == 0)
    {
        Stall = KiTrackEmptyYield(Prcb, Thread);
        KeLowerIrql(OldIrql);
        KiStallEmptyYield(Stall);
        return Status;
    }

    /* Handing the processor over ends this turn as a quantum end does, so a boost decays */
    KiAcquireThreadLock(Thread);
    KiSetThreadQuantum(Thread, Thread->QuantumReset);
    if ((Thread->BasePriority < LOW_REALTIME_PRIORITY) && !Thread->DisableQuantum)
        KiSetPriorityThread(Thread, KiComputeNewPriority(Thread, 1));
    KiReleaseThreadLock(Thread);

    KiAcquirePrcbLock(Prcb);

    /* Any thread ready on this processor takes the turn, whatever its priority */
    if (Prcb->NextThread == NULL)
    {
        Next = KiSelectReadyThread(0, Prcb);
        if (Next != NULL)
        {
            Next->State = Standby;
            Next->NextProcessor = Prcb->Number;
            Prcb->NextThread = Next;
        }
    }

    if (Prcb->NextThread != NULL)
    {
        Thread->Preempted = FALSE;
        Thread->WaitReason = WrYieldExecution;
        Status = STATUS_SUCCESS;
    }
    else
    {
        Stall = KiTrackEmptyYield(Prcb, Thread);
    }

    KiReleasePrcbLock(Prcb);

    KiExitDispatcher(OldIrql);

    KiStallEmptyYield(Stall);

    return Status;
}

/* EOF */
