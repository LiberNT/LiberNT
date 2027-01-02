/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Work a processor owes itself before it returns to a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/etw.h>
#include <libernt/smpdbg.h>
#include "keprivate.h"
#define NDEBUG
#include <debug.h>

typedef struct _DEFERRED_REVERSE_BARRIER
{
    volatile ULONG Barrier;
    ULONG TotalProcessors;
} DEFERRED_REVERSE_BARRIER, *PDEFERRED_REVERSE_BARRIER;

/* GLOBALS ********************************************************************/

/* Whether a DPC marked threaded is actually run in a thread. Turning this off
   makes every DPC an ordinary one, which is what a debugging run wants. */
ULONG KeThreadDpcEnable = TRUE;

/* How deep a processor's queue may get before the dispatch interrupt is asked
   for even though the DPC that was queued did not ask for it itself. */
ULONG KiMaximumDpcQueueDepth = 4;

/* The rate, in DPCs per clock tick, below which a medium-importance DPC is
   worth an immediate interrupt and above which it can wait for the next one. */
ULONG KiMinimumDpcRate = 3;

/* Queue depth at which the processor's threshold is tightened. */
ULONG KiAdjustDpcThreshold = 20;

/* The rate the adjustment aims for. */
ULONG KiIdealDpcRate = 20;

/*
 * How long a single deferred routine may run before the watchdog treats it as
 * stuck, in seconds, and how long the processor may spend in them altogether.
 * FIXME: the limits Windows 11 uses are not published; these are the figures
 * its documentation and its own watchdog behaviour describe.
 */
ULONG KiDPCTimeoutSeconds = 20;
ULONG KiDPCWatchdogSeconds = 120;

/* How long an interrupt service routine may run, in microseconds. */
ULONG KiTimeLimitIsrMicroseconds;

/* Serialises the one-at-a-time broadcast in KeGenericCallDpc. */
FAST_MUTEX KiGenericCallDpcMutex;

#define KI_REVERSE_BARRIER_SENSE 0x80000000UL

/* PRIVATE DATA ***************************************************************/

/* The thread that runs threaded DPCs for each processor. Windows 11 has no
   KPRCB member for it on this layout, so it is kept beside the kernel. */
static PKTHREAD KiDpcThread[KE_MAXIMUM_PROCESSORS];

/* What wakes that thread: an ordinary DPC, because a processor only looks at
   its ordinary queue when it is interrupted for one. */
static KDPC KiDpcThreadWakeDpc[KE_MAXIMUM_PROCESSORS];

/* PRIVATE FUNCTIONS **********************************************************/

FORCEINLINE
PKSPIN_LOCK
KiDpcQueueLock(
    _In_ PKDPC_DATA DpcData)
{
    return (PKSPIN_LOCK)&DpcData->DpcLock;
}

/*
 * Which queue a DPC belongs in. A threaded DPC only goes to the threaded queue
 * where both the system and that processor allow it; otherwise it is run as an
 * ordinary DPC, which is slower for the system but never wrong for the caller.
 */
FORCEINLINE
PKDPC_DATA
KiSelectDpcQueue(
    _In_ PKPRCB Prcb,
    _In_ PKDPC Dpc)
{
    if ((Dpc->Type == ThreadedDpcObject) &&
        KeThreadDpcEnable &&
        Prcb->ThreadDpcEnable)
    {
        return &Prcb->DpcData[DPC_THREADED];
    }

    return &Prcb->DpcData[DPC_NORMAL];
}

/*
 * Whether queueing this DPC should cost an interrupt right away. On the
 * processor that queued it only a low importance DPC waits, until the queue
 * is deep or DPCs are rare; on another processor nothing but a full queue is
 * worth an interrupt unless that processor is idle. Whatever is left waiting
 * is drained at that processor's next clock tick.
 */
static
BOOLEAN
KiDpcNeedsInterrupt(
    _In_ PKPRCB Prcb,
    _In_ PKDPC_DATA DpcData,
    _In_ PKDPC Dpc,
    _In_ BOOLEAN Local)
{
    BOOLEAN DeepQueue;

    if (Prcb->DpcRoutineActive)
        return FALSE;

    DeepQueue = (DpcData->DpcQueueDepth >= Prcb->MaximumDpcQueueDepth);

    if (Local)
    {
        if (Dpc->Importance != LowImportance)
            return TRUE;

        return DeepQueue || (Prcb->DpcRequestRate < Prcb->MinimumDpcRate);
    }

    if (Prcb->CurrentThread == Prcb->IdleThread)
        return TRUE;

    if ((Dpc->Importance == LowImportance) || (Dpc->Importance == MediumImportance))
        return DeepQueue;

    /* Anything more urgent is worth interrupting the other processor for */
    return TRUE;
}

/*
 * Takes one DPC off a queue. Answers NULL when the queue turned out to be
 * empty, which happens whenever the DPC was removed between the depth check
 * and the lock.
 */
static
PKDPC
KiPopDpc(
    _Inout_ PKDPC_DATA DpcData,
    _Out_ PKDEFERRED_ROUTINE *Routine,
    _Out_ PVOID *Context,
    _Out_ PVOID *SystemArgument1,
    _Out_ PVOID *SystemArgument2)
{
    PSINGLE_LIST_ENTRY Entry;
    PKDPC Dpc;
    KIRQL OldIrql;

    /* The queue is also filled from an interrupt service routine of this
     * processor, so nothing of that level may interrupt the queue lock */
    OldIrql = KfRaiseIrql(HIGH_LEVEL);
    KeAcquireSpinLockAtDpcLevel(KiDpcQueueLock(DpcData));

    Entry = DpcData->DpcList.ListHead.Next;
    if (Entry == NULL)
    {
        KI_SMP_CHECK(KiCheckDpcQueue(DpcData));
        KeReleaseSpinLockFromDpcLevel(KiDpcQueueLock(DpcData));
        KeLowerIrql(OldIrql);
        return NULL;
    }

    DpcData->DpcList.ListHead.Next = Entry->Next;
    if (DpcData->DpcList.ListHead.Next == NULL)
        DpcData->DpcList.LastEntry = &DpcData->DpcList.ListHead;

    Dpc = CONTAINING_RECORD(Entry, KDPC, DpcListEntry);
    ASSERT(Dpc->DpcData == DpcData);
    ASSERT(Entry->Next != Entry);
    ASSERT(DpcData->DpcQueueDepth > 0);

    *Routine = Dpc->DeferredRoutine;
    *Context = Dpc->DeferredContext;
    *SystemArgument1 = Dpc->SystemArgument1;
    *SystemArgument2 = Dpc->SystemArgument2;

    DpcData->ActiveDpc = Dpc;
    DpcData->DpcQueueDepth--;

    /*
     * Clearing DpcData is what lets the DPC be queued again. It is published
     * with release ordering so that a processor which sees the DPC as free
     * also sees it unlinked.
     */
    WritePointerRelease(&Dpc->DpcData, NULL);

    KI_SMP_CHECK(KiCheckDpcQueue(DpcData));
    KeReleaseSpinLockFromDpcLevel(KiDpcQueueLock(DpcData));
    KeLowerIrql(OldIrql);
    return Dpc;
}

/*
 * The thread that runs one processor's threaded DPCs. It sits at the top of
 * the dynamic range so that a threaded DPC still preempts ordinary work, but
 * below real time so a real-time thread is never delayed by one.
 */
static
VOID
NTAPI
KiDpcThreadRoutine(
    _In_ PVOID Context)
{
    PKPRCB Prcb = (PKPRCB)Context;
    PKDPC_DATA DpcData = &Prcb->DpcData[DPC_THREADED];
    PKDEFERRED_ROUTINE Routine;
    PVOID DeferredContext, SystemArgument1, SystemArgument2;
    BOOLEAN Empty;
    PKDPC Dpc;
    KIRQL OldIrql;

    /* A threaded DPC is still a DPC to whoever wrote it: no APC of any kind interrupts one */
    KeEnterGuardedRegion();

    for (;;)
    {
        KeWaitForSingleObject(&Prcb->DpcGate,
                              WrDispatchInt,
                              KernelMode,
                              FALSE,
                              NULL);

        do
        {
            KiSetDpcThreadActive(Prcb);

            for (;;)
            {
                OldIrql = KeRaiseIrqlToDpcLevel();
                Dpc = KiPopDpc(DpcData,
                               &Routine,
                               &DeferredContext,
                               &SystemArgument1,
                               &SystemArgument2);
                KeLowerIrql(OldIrql);

                if (Dpc == NULL)
                    break;

                /* A threaded DPC runs where it may block, unlike an ordinary one */
                ETWP_KERNEL_TIMING Timing;
                BOOLEAN Trace = ReadAcquire(&EtwpKernelLoggerId) && EtwpBeginKernelEvent(&Timing);
                Routine(Dpc, DeferredContext, SystemArgument1, SystemArgument2);
                if (Trace)
                    EtwpEndDpc(&Timing, 66, Routine);
            }

            /*
             * Whoever queues while the thread says it is active does not wake
             * it. The claim is withdrawn under the queue lock, and the queue is
             * looked at once more under it, so nothing queued in between is
             * left behind.
             */
            OldIrql = KfRaiseIrql(HIGH_LEVEL);
            KeAcquireSpinLockAtDpcLevel(KiDpcQueueLock(DpcData));
            KiClearDpcThreadState(Prcb);
            Empty = (BOOLEAN)(DpcData->DpcQueueDepth == 0);
            KI_SMP_CHECK(KiCheckDpcQueue(DpcData));
            KeReleaseSpinLockFromDpcLevel(KiDpcQueueLock(DpcData));
            KeLowerIrql(OldIrql);
        } while (!Empty);
    }
}

static
VOID
NTAPI
KiDpcThreadWakeRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKPRCB Prcb = (PKPRCB)DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);


    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    KeSetEvent(&Prcb->DpcGate, 0, FALSE);
}

/* Says whether a thread is the one working through this processor's threaded DPCs right now */
BOOLEAN
FASTCALL
KiIsDpcThreadBusy(
    _In_ PKPRCB Prcb,
    _In_ PKTHREAD Thread)
{
    return (BOOLEAN)(KiIsDpcThreadActive(Prcb) &&
                     (KiDpcThread[Prcb->Number] == Thread));
}

/* What a flush leaves at the back of a queue: it says the queue got that far */
static
VOID
NTAPI
KiFlushDpcBarrierRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    /* Queued on the threaded queue too, where it runs in the DPC thread */
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeSetEvent((PKEVENT)DeferredContext, 0, FALSE);
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * The shared part of describing a DPC. Importance starts at medium and the
 * processor is left unchosen, which means "whichever one queues it".
 */
VOID
NTAPI
KiInitializeDpc(
    _Out_ PKDPC Dpc,
    _In_ PKDEFERRED_ROUTINE DeferredRoutine,
    _In_opt_ PVOID DeferredContext,
    _In_ UCHAR Type)
{
    Dpc->Type = Type;
    Dpc->Importance = MediumImportance;
    Dpc->Number = 0;
    Dpc->DeferredRoutine = DeferredRoutine;
    Dpc->DeferredContext = DeferredContext;
    Dpc->DpcData = NULL;
    Dpc->ProcessorHistory = 0;
}

VOID
NTAPI
KeInitializeDpc(
    _Out_ PKDPC Dpc,
    _In_ PKDEFERRED_ROUTINE DeferredRoutine,
    _In_opt_ PVOID DeferredContext)
{
    KiInitializeDpc(Dpc, DeferredRoutine, DeferredContext, DpcObject);
}

/*
 * A DPC that may run in a thread instead of at DISPATCH_LEVEL. The routine is
 * then allowed to block, and in exchange it has no claim on being run before
 * the processor goes back to ordinary threads.
 */
VOID
NTAPI
KeInitializeThreadedDpc(
    _Out_ PKDPC Dpc,
    _In_ PKDEFERRED_ROUTINE DeferredRoutine,
    _In_opt_ PVOID DeferredContext)
{
    KiInitializeDpc(Dpc, DeferredRoutine, DeferredContext, ThreadedDpcObject);
}

/*
 * Says how urgent a DPC is. This changes where it is placed in the queue and
 * whether queueing it is worth an interrupt, never whether it runs.
 */
VOID
NTAPI
KeSetImportanceDpc(
    _Inout_ PKDPC Dpc,
    _In_ KDPC_IMPORTANCE Importance)
{
    ASSERT_DPC(Dpc);
    ASSERT((Importance == LowImportance) ||
           (Importance == MediumImportance) ||
           (Importance == MediumHighImportance) ||
           (Importance == HighImportance));

    Dpc->Importance = (UCHAR)Importance;
}

/*
 * Pins a DPC to one processor. The number is stored above the processor range
 * so that a DPC which was never pinned is told apart from one pinned to
 * processor zero.
 */
VOID
NTAPI
KeSetTargetProcessorDpc(
    _Inout_ PKDPC Dpc,
    _In_ CCHAR Number)
{
    ASSERT_DPC(Dpc);

    /* A processor that does not exist, or a DPC already queued, keeps the target it has */
    if ((Number < 0) || ((UCHAR)Number >= (UCHAR)KeNumberProcessors) || (Dpc->DpcData != NULL))
        return;

    KiSetTargetProcessorDpc(Dpc, Number);
}

/*
 * Queues a DPC. Answers FALSE when it was already queued, in which case the
 * arguments it was queued with are the ones that stand: a DPC carries one set
 * of arguments, not a queue of them.
 *
 * Callable from an interrupt service routine, so IRQL is raised out of the way
 * of anything that could preempt the queue manipulation.
 */
BOOLEAN
NTAPI
KeInsertQueueDpc(
    _Inout_ PKDPC Dpc,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKPRCB Prcb, CurrentPrcb;
    PKDPC_DATA DpcData;
    ULONG Processor;
    KIRQL OldIrql;
    BOOLEAN Inserted = FALSE;
    BOOLEAN NeedInterrupt = FALSE;
    BOOLEAN NeedThread = FALSE;

    ASSERT_DPC(Dpc);

    KI_SMP_CHECK(KiSmpJitter(KiJitterInsertDpc));
    OldIrql = KfRaiseIrql(HIGH_LEVEL);
    CurrentPrcb = KeGetCurrentPrcb();

    if (Dpc->Number >= KI_DPC_TARGET_PROCESSOR_OFFSET)
    {
        Processor = (ULONG)(Dpc->Number - KI_DPC_TARGET_PROCESSOR_OFFSET);
        Prcb = KiProcessorBlock[Processor];
    }
    else
    {
        Processor = CurrentPrcb->Number;
        Prcb = CurrentPrcb;
    }

    DpcData = KiSelectDpcQueue(Prcb, Dpc);

    KeAcquireSpinLockAtDpcLevel(KiDpcQueueLock(DpcData));

    /* The lock held is the target queue's; another processor may be claiming the same DPC for its own queue */
    if (InterlockedCompareExchangePointer(&Dpc->DpcData, DpcData, NULL) == NULL)
    {
        Dpc->SystemArgument1 = SystemArgument1;
        Dpc->SystemArgument2 = SystemArgument2;
        Dpc->ProcessorHistory |= AFFINITY_MASK(KiLegacyProcessorNumber(Processor));
        ASSERT(DpcData->DpcList.LastEntry != &Dpc->DpcListEntry);
        ASSERT(DpcData->DpcQueueDepth >= 0);
        DpcData->DpcQueueDepth++;
        DpcData->DpcCount++;

        /*
         * A high importance DPC is put at the front: everything already queued
         * was content to wait, and this one was not.
         */
        Dpc->DpcListEntry.Next = NULL;
        if (Dpc->Importance == HighImportance)
        {
            Dpc->DpcListEntry.Next = DpcData->DpcList.ListHead.Next;
            DpcData->DpcList.ListHead.Next = &Dpc->DpcListEntry;
            if (Dpc->DpcListEntry.Next == NULL)
                DpcData->DpcList.LastEntry = &Dpc->DpcListEntry;
        }
        else
        {
            DpcData->DpcList.LastEntry->Next = &Dpc->DpcListEntry;
            DpcData->DpcList.LastEntry = &Dpc->DpcListEntry;
        }

        if (DpcData == &Prcb->DpcData[DPC_THREADED])
        {
            if (!KiIsDpcThreadActive(Prcb) && !KiIsDpcThreadRequested(Prcb))
            {
                KiSetDpcThreadRequested(Prcb);
                NeedThread = TRUE;
            }
        }
        else if (!KiIsDpcInterruptRequested(Prcb))
        {
            if (KiDpcNeedsInterrupt(Prcb, DpcData, Dpc, (BOOLEAN)(Prcb == CurrentPrcb)))
            {
                KiSetDpcInterruptRequested(Prcb);
                NeedInterrupt = TRUE;
            }
            else
            {
                KiSetDpcPresent(Prcb);
            }
        }

        Inserted = TRUE;
    }

    KI_SMP_CHECK(KiCheckDpcQueue(DpcData));
    KeReleaseSpinLockFromDpcLevel(KiDpcQueueLock(DpcData));

    if (NeedThread)
    {
        /* The thread is woken from a DPC of its own processor, which is where its event may be signalled */
        KeInsertQueueDpc(&KiDpcThreadWakeDpc[Processor], NULL, NULL);
    }

    if (NeedInterrupt)
    {
        if (Prcb == CurrentPrcb)
        {
            HalRequestSoftwareInterrupt(DISPATCH_LEVEL);
        }
        else
        {
            if (SmpDbgEnabled)
                SmpDbgRemoteDpc(Processor, CurrentPrcb->Number);
            KiIpiSendProcessor(Processor, IPI_DPC);
        }
    }

    KeLowerIrql(OldIrql);
    return Inserted;
}

/*
 * Takes a queued DPC back. Answers FALSE when it was not queued, which also
 * covers the case where it is running right now.
 */
BOOLEAN
NTAPI
KeRemoveQueueDpc(
    _Inout_ PKDPC Dpc)
{
    return KeRemoveQueueDpcEx(Dpc, FALSE);
}

/*
 * As above, and with WaitIfActive the caller also waits out a DPC that is
 * already running, so that on return the routine is known not to be executing
 * anywhere. That wait cannot be made at DISPATCH_LEVEL or above, because the
 * DPC it waits for may be this very processor's.
 */
BOOLEAN
NTAPI
KeRemoveQueueDpcEx(
    _Inout_ PKDPC Dpc,
    _In_ BOOLEAN WaitIfActive)
{
    PKDPC_DATA DpcData;
    PSINGLE_LIST_ENTRY Entry, Previous;
    KIRQL OldIrql;
    BOOLEAN Enqueued = FALSE;

    ASSERT_DPC(Dpc);

    KI_SMP_CHECK(KiSmpJitter(KiJitterRemoveDpc));
    OldIrql = KfRaiseIrql(HIGH_LEVEL);

    DpcData = Dpc->DpcData;
    if (DpcData != NULL)
    {
        KeAcquireSpinLockAtDpcLevel(KiDpcQueueLock(DpcData));

        if (Dpc->DpcData == DpcData)
        {
            Previous = &DpcData->DpcList.ListHead;
            Entry = Previous->Next;
            while (Entry != NULL)
            {
                if (Entry == &Dpc->DpcListEntry)
                {
                    Previous->Next = Entry->Next;
                    if (Entry->Next == NULL)
                        DpcData->DpcList.LastEntry = Previous;

                    DpcData->DpcQueueDepth--;
                    Dpc->DpcData = NULL;
                    Dpc->DpcListEntry.Next = NULL;
                    Enqueued = TRUE;
                    break;
                }

                Previous = Entry;
                Entry = Entry->Next;
            }
        }

        KI_SMP_CHECK(KiCheckDpcQueue(DpcData));
        KeReleaseSpinLockFromDpcLevel(KiDpcQueueLock(DpcData));
    }

    KeLowerIrql(OldIrql);

    /*
     * It was not queued; it may still be running. Draining every processor's
     * queue is what makes the answer good. A caller at DISPATCH_LEVEL or above
     * cannot wait for that, and may be the routine itself: it is told at once.
     */
    if (WaitIfActive && !Enqueued && (KeGetCurrentIrql() < DISPATCH_LEVEL))
    {
        KeFlushQueuedDpcs();
    }

    return Enqueued;
}

/*
 * Waits until every DPC queued before this call has run, on every processor.
 * A marker is put at the back of each processor's two queues and waited for:
 * whatever was queued ahead of it has run by the time it does. The marker asks
 * for the processor's attention itself, so one that was only keeping low
 * importance work for later is made to get on with it.
 */
VOID
NTAPI
KeFlushQueuedDpcs(VOID)
{
    ULONG Processor, Pass;
    BOOLEAN Found;
    KEVENT Done;
    KDPC Dpc;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    for (Found = KiFindProcessorInSet(KeActiveProcessors.Bitmap, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(KeActiveProcessors.Bitmap, Processor + 1, &Processor))
    {
        for (Pass = 0; Pass < 2; Pass++)
        {
            KeInitializeEvent(&Done, NotificationEvent, FALSE);

            if (Pass == 0)
                KeInitializeDpc(&Dpc, KiFlushDpcBarrierRoutine, &Done);
            else
                KeInitializeThreadedDpc(&Dpc, KiFlushDpcBarrierRoutine, &Done);

            KiSetTargetProcessorDpc(&Dpc, Processor);
            KeSetImportanceDpc(&Dpc, MediumHighImportance);
            KeInsertQueueDpc(&Dpc, NULL, NULL);

            KeWaitForSingleObject(&Done, Executive, KernelMode, FALSE, NULL);
        }
    }
}

/*
 * Says whether the calling code is inside a DPC routine on this processor.
 * A driver uses it to tell a deferred path from a direct call.
 */
BOOLEAN
NTAPI
KeIsExecutingDpc(VOID)
{
    BOOLEAN Enabled, Active;

    /* A thread that changed processor between finding its processor block and reading it would see another's DPC */
    Enabled = KeDisableInterrupts();
    Active = KeGetCurrentPrcb()->DpcRoutineActive;
    KeRestoreInterrupts(Enabled);

    return Active;
}

/*
 * Says whether this processor has something better to do than carry on with
 * the current routine: a DPC waiting, a thread chosen to run next, or the end
 * of the current thread's turn. A ready thread that has not been chosen gets
 * nothing from a yield, so it does not count.
 */
LOGICAL
NTAPI
KeShouldYieldProcessor(VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();

    if (Prcb->DpcData[DPC_NORMAL].DpcQueueDepth != 0)
        return TRUE;

    if (Prcb->NextThread != NULL)
        return TRUE;

    return Prcb->QuantumEnd != 0;
}

/*
 * Reports what the DPC watchdog has seen on this processor. The counts are in
 * the processor's own units, and are meaningful only to the caller that set
 * the limits.
 */
NTSTATUS
NTAPI
KeQueryDpcWatchdogInformation(
    _Out_ PKDPC_WATCHDOG_INFORMATION WatchdogInformation)
{
    PKPRCB Prcb;

    /* Below DISPATCH_LEVEL there is no one processor to answer for */
    if (KeGetCurrentIrql() < DISPATCH_LEVEL) return STATUS_UNSUCCESSFUL;

    Prcb = KeGetCurrentPrcb();

    WatchdogInformation->DpcTimeLimit = KiPrcbDpcTimeLimit(Prcb);
    WatchdogInformation->DpcTimeCount = KiPrcbDpcTimeCount(Prcb);
    WatchdogInformation->DpcWatchdogLimit = KiPrcbDpcWatchdogPeriod(Prcb);
    WatchdogInformation->DpcWatchdogCount = KiPrcbDpcWatchdogCount(Prcb);
    WatchdogInformation->Reserved = 0;

    return STATUS_SUCCESS;
}

/*
 * Runs the DPCs this processor has queued, in order, until none are left.
 *
 * Entered at DISPATCH_LEVEL on the processor's DPC stack. A DPC routine is
 * expected to come back at the IRQL it was given; one that does not has
 * corrupted the processor's state, and saying so here is worth more than
 * discovering it later somewhere unrelated.
 */
VOID
FASTCALL
KiRetireDpcList(
    _Inout_ PKPRCB Prcb)
{
    PKDPC_DATA DpcData = &Prcb->DpcData[DPC_NORMAL];
    PKDEFERRED_ROUTINE Routine;
    PVOID Context, SystemArgument1, SystemArgument2;
    PKDPC Dpc;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    Prcb->DpcRoutineActive = TRUE;
    KiPrcbDpcWatchdogCount(Prcb) = 0;

    /*
     * The caller arrives from a trap gate, which left interrupts off, and
     * switches the stack under us. A deferred routine runs with interrupts
     * enabled, so that one taking its time still lets the clock in; the
     * caller gets them back off for the stack it has to put back.
     */
#ifndef _ALPHA64_
    _enable();
#endif

    for (;;)
    {
        if (DpcData->DpcQueueDepth == 0)
            break;

        Dpc = KiPopDpc(DpcData,
                       &Routine,
                       &Context,
                       &SystemArgument1,
                       &SystemArgument2);
        if (Dpc == NULL)
            break;

        /*
         * The watchdog measures one routine at a time as well as the pass as
         * a whole, so the per-routine count starts again here while the
         * pass count carries on.
         */
        KiPrcbDpcTimeCount(Prcb) = 0;

        ETWP_KERNEL_TIMING Timing;
        BOOLEAN Trace = ReadAcquire(&EtwpKernelLoggerId) && EtwpBeginKernelEvent(&Timing);
        Routine(Dpc, Context, SystemArgument1, SystemArgument2);
        if (Trace)
            EtwpEndDpc(&Timing, 68, Routine);

        if (KeGetCurrentIrql() != DISPATCH_LEVEL)
        {
            KeBugCheckEx(IRQL_NOT_GREATER_OR_EQUAL,
                         (ULONG_PTR)Routine,
                         KeGetCurrentIrql(),
                         DISPATCH_LEVEL,
                         (ULONG_PTR)Dpc);
        }
    }

#ifndef _ALPHA64_
    _disable();
#endif

    DpcData->ActiveDpc = NULL;
    Prcb->DpcRoutineActive = FALSE;
    KiClearDpcRequestState(Prcb);
    KiPrcbDpcTimeCount(Prcb) = 0;
    KiPrcbDpcWatchdogCount(Prcb) = 0;

    /* The rate is what the next queue decides its urgency against */
    Prcb->DpcRequestRate = ((DpcData->DpcCount - Prcb->DpcLastCount) +
                            Prcb->DpcRequestRate) / 2;
    Prcb->DpcLastCount = DpcData->DpcCount;

    /* A DPC queued after the last look at the queue but before the pass went inactive requested no interrupt: request it now */
    if (DpcData->DpcQueueDepth != 0)
    {
        KiSetDpcInterruptRequested(Prcb);
        HalRequestSoftwareInterrupt(DISPATCH_LEVEL);
    }
}

/*
 * Runs a routine once on every active processor and waits for all of them.
 *
 * Only one of these may be in flight at a time: each processor's broadcast DPC
 * is a single object in its own PRCB, and a second caller would overwrite the
 * arguments of the first.
 */
VOID
NTAPI
KeGenericCallDpc(
    _In_ PKDEFERRED_ROUTINE Routine,
    _In_opt_ PVOID Context)
{
    DEFERRED_REVERSE_BARRIER ReverseBarrier;
    KI_PROCESSOR_SET Targets;
    volatile LONG Count;
    ULONG Processor, Total;
    BOOLEAN Found;
    PKPRCB Prcb, CurrentPrcb;
    PKDPC Dpc;
    KIRQL OldIrql;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    ExAcquireFastMutex(&KiGenericCallDpcMutex);

    OldIrql = KeRaiseIrqlToDpcLevel();
    CurrentPrcb = KeGetCurrentPrcb();
    KiCopyProcessorSet(Targets, KeActiveProcessors.Bitmap);

    Total = KiCountProcessorSet(Targets);
    Count = (LONG)Total;
    ReverseBarrier.Barrier = Total;
    ReverseBarrier.TotalProcessors = Total;

    for (Found = KiFindProcessorInSet(Targets, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(Targets, Processor + 1, &Processor))
    {
        if (Processor == CurrentPrcb->Number)
            continue;

        Prcb = KiProcessorBlock[Processor];
        Dpc = &Prcb->CallDpc;

        KeInitializeDpc(Dpc, Routine, Context);
        KiSetTargetProcessorDpc(Dpc, Processor);
        KeSetImportanceDpc(Dpc, HighImportance);
        KeInsertQueueDpc(Dpc, (PVOID)&Count, &ReverseBarrier);
    }

    /* This processor runs its share itself rather than interrupting itself */
    if (KiIsProcessorInSet(Targets, CurrentPrcb->Number))
    {
        Dpc = &CurrentPrcb->CallDpc;
        KeInitializeDpc(Dpc, Routine, Context);
        KiSetTargetProcessorDpc(Dpc, CurrentPrcb->Number);

        ASSERT(CurrentPrcb == KeGetCurrentPrcb());
        Routine(Dpc, Context, (PVOID)&Count, &ReverseBarrier);
    }
    KeLowerIrql(OldIrql);

    /* Spun below DISPATCH_LEVEL so the other processors can make progress */
    while (Count != 0)
        YieldProcessor();

    KeMemoryBarrier();
    ExReleaseFastMutex(&KiGenericCallDpcMutex);
}

/*
 * What a generic-call routine calls last. Nothing but a count: the caller is
 * watching it fall to zero.
 */
VOID
NTAPI
KeSignalCallDpcDone(
    _In_ PVOID SystemArgument1)
{
    InterlockedDecrement((PLONG)SystemArgument1);
}

/*
 * Holds every processor in a generic call until all of them have arrived, then
 * lets them all go. Answers TRUE on exactly one of them, which is how a
 * broadcast names the processor that does the single-threaded part of the work.
 */
BOOLEAN
NTAPI
KeSignalCallDpcSynchronize(
    _In_ PVOID SystemArgument2)
{
    PDEFERRED_REVERSE_BARRIER Barrier =
        (PDEFERRED_REVERSE_BARRIER)SystemArgument2;
    ULONG Total = Barrier->TotalProcessors;
    ULONG Sense;

    if (Total <= 1)
        return TRUE;

    ASSERT(Total < KI_REVERSE_BARRIER_SENSE);

    /* The top bit flips on every release, so a processor that is slow to see one release cannot mistake the next arrival count for it */
    Sense = *(volatile ULONG *)&Barrier->Barrier & KI_REVERSE_BARRIER_SENSE;

    if (((ULONG)InterlockedDecrement((PLONG)&Barrier->Barrier) & ~KI_REVERSE_BARRIER_SENSE) == 0)
    {
        /* Last one in releases the rest and takes the single-processor work */
        InterlockedExchange((PLONG)&Barrier->Barrier, (LONG)((Sense ^ KI_REVERSE_BARRIER_SENSE) | Total));
        return TRUE;
    }

    while ((*(volatile ULONG *)&Barrier->Barrier & KI_REVERSE_BARRIER_SENSE) == Sense)
        YieldProcessor();

    KeMemoryBarrier();
    return FALSE;
}

/*
 * Creates the per-processor threads that run threaded DPCs. Until this runs,
 * a threaded DPC is queued as an ordinary one, so failing here costs latency
 * rather than correctness.
 */
VOID
NTAPI
KiStartDpcThreads(VOID)
{
    PKPRCB Prcb;
    HANDLE ThreadHandle;
    PETHREAD Thread;
    NTSTATUS Status;
    ULONG Processor;
    BOOLEAN Found;
    KPRIORITY Priority = HIGH_PRIORITY;

    for (Found = KiFindProcessorInSet(KeActiveProcessors.Bitmap, 0, &Processor);
         Found;
         Found = KiFindProcessorInSet(KeActiveProcessors.Bitmap, Processor + 1, &Processor))
    {
        Prcb = KiProcessorBlock[Processor];
        if (Prcb == NULL)
            continue;

        if (KiDpcThread[Processor] != NULL)
            continue;

        Status = PsCreateSystemThread(&ThreadHandle,
                                      THREAD_ALL_ACCESS,
                                      NULL,
                                      NULL,
                                      NULL,
                                      KiDpcThreadRoutine,
                                      Prcb);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("No threaded DPC thread for processor %lu: %lx\n",
                    Processor, Status);
            continue;
        }

        Status = ObReferenceObjectByHandle(ThreadHandle,
                                           THREAD_ALL_ACCESS,
                                           PsThreadType,
                                           KernelMode,
                                           (PVOID *)&Thread,
                                           NULL);
        ObCloseHandle(ThreadHandle, KernelMode);

        if (!NT_SUCCESS(Status))
            continue;

        KeSetPriorityThread(&Thread->Tcb, Priority);
        KiSetProcessorAffinityThread(&Thread->Tcb, Processor);

        KeInitializeDpc(&KiDpcThreadWakeDpc[Processor],
                        KiDpcThreadWakeRoutine,
                        Prcb);
        KiSetTargetProcessorDpc(&KiDpcThreadWakeDpc[Processor], Processor);
        KeSetImportanceDpc(&KiDpcThreadWakeDpc[Processor], HighImportance);

        KiDpcThread[Processor] = &Thread->Tcb;
        Prcb->ThreadDpcEnable = TRUE;
    }
}

/* EOF */
