/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What a kernel thread is made of and how its state is changed from outside
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#undef KeGetCurrentThread
#undef KeGetPreviousMode

/* The boost a resumed thread is given. Coming back from a suspension is not a
   claim on the processor: the thread rejoins the queue it would have been in. */
#define KI_RESUME_BOOST 0

/* PRIVATE FUNCTIONS **********************************************************/

FORCEINLINE
ULONG
KiLowestSetProcessor(
    _In_ const KAFFINITY *Set)
{
    ULONG Number = 0;
    BOOLEAN Found;

    Found = KiFindProcessorInSet(Set, 0, &Number);
    ASSERT(Found);
    UNREFERENCED_PARAMETER(Found);
    return Number;
}


/*
 * Arms the suspend APC if this is the first thing holding the thread. The
 * event is cleared first: the APC's own routine waits on it, and a stale
 * signal would let the thread straight back out.
 *
 * Entered with the thread's APC lock held at SYNCH_LEVEL.
 */
static
VOID
KiArmThreadSuspension(
    _Inout_ PKTHREAD Thread)
{
    ASSERT(KeGetCurrentIrql() == SYNCH_LEVEL);
    ASSERT(Thread->SuspendCount + Thread->FreezeCount == 1);

    /* An APC still queued from an earlier suspension is reused; the resume that ended that one signalled the event */
    KeClearEvent(&Thread->SuspendEvent);
    ASSERT(Thread->SuspendEvent.Header.SignalState == 0);

    if (!Thread->SchedulerApc.Inserted)
        KiInsertQueueApc(&Thread->SchedulerApc, KI_RESUME_BOOST);

    ASSERT(Thread->SchedulerApc.Inserted);
}

/*
 * Lets a thread out of a suspension, if nothing else is still holding it.
 *
 * Entered with the thread's APC lock held at SYNCH_LEVEL.
 */
static
VOID
KiReleaseThreadSuspension(
    _Inout_ PKTHREAD Thread)
{
    if ((Thread->SuspendCount != 0) || (Thread->FreezeCount != 0))
        return;

    /* Callers hold the APC lock at SYNCH_LEVEL, so the event is signalled the
     * way the dispatcher does it and the caller leaves the dispatcher */
    KiAcquireDispatcherObject(&Thread->SuspendEvent.Header);
    Thread->SuspendEvent.Header.SignalState = 1;
    if (!IsListEmpty(&Thread->SuspendEvent.Header.WaitListHead))
        KiWaitTest(&Thread->SuspendEvent, KI_RESUME_BOOST);
    KiReleaseDispatcherObject(&Thread->SuspendEvent.Header);
}

/*
 * Works out the band a base priority has to stay inside. A thread of a
 * real-time process cannot be moved out of the real-time range and one of a
 * dynamic process cannot be moved into it: a caller that could do either
 * would be changing the process's scheduling class from a thread call.
 */
static
KPRIORITY
KiClampBasePriority(
    _In_ PKPROCESS Process,
    _In_ KPRIORITY Priority)
{
    if (Process->BasePriority >= LOW_REALTIME_PRIORITY)
    {
        if (Priority < LOW_REALTIME_PRIORITY)
            return LOW_REALTIME_PRIORITY;
        if (Priority > HIGH_PRIORITY)
            return HIGH_PRIORITY;

        return Priority;
    }

    if (Priority >= LOW_REALTIME_PRIORITY)
        return LOW_REALTIME_PRIORITY - 1;
    if (Priority <= LOW_PRIORITY)
        return 1;

    return Priority;
}

/* PUBLIC FUNCTIONS: IDENTITY *************************************************/

/*
 * The out-of-line forms. Kernel code reads the thread out of the processor
 * block directly; these exist because drivers reach them through the export
 * table.
 */
PKTHREAD
NTAPI
KeGetCurrentThread(VOID)
{
    return _KeGetCurrentThread();
}

KPROCESSOR_MODE
NTAPI
KeGetPreviousMode(VOID)
{
    return _KeGetCurrentThread()->PreviousMode;
}

/* PUBLIC FUNCTIONS: CREATION **************************************************/

/*
 * Builds a kernel thread. Everything the dispatcher, the APC machinery and the
 * timer path will touch is set here, and the architecture layer is then asked
 * to lay out the stack the thread will start on.
 *
 * The thread is not runnable when this returns: it is Initialized, and
 * KeStartThread followed by KeReadyThread is what sets it going.
 */
NTSTATUS
NTAPI
KeInitThread(
    _Out_ PKTHREAD Thread,
    _In_opt_ PVOID KernelStack,
    _In_opt_ PKSYSTEM_ROUTINE SystemRoutine,
    _In_opt_ PKSTART_ROUTINE StartRoutine,
    _In_opt_ PVOID StartContext,
    _In_opt_ PCONTEXT Context,
    _In_opt_ PVOID Teb,
    _In_ PKPROCESS Process)
{
    PKWAIT_BLOCK TimerBlock = &Thread->WaitBlock[TIMER_WAIT_BLOCK];

    Thread->Header.Type = ThreadObject;
    Thread->Header.Signalling = FALSE;
    Thread->Header.Size = (UCHAR)(sizeof(KTHREAD) / sizeof(LONG));
    Thread->Header.Inserted = FALSE;
    Thread->Header.DebugActive = FALSE;
    Thread->Header.SignalState = 0;
    InitializeListHead(&Thread->Header.WaitListHead);

    Thread->MiscFlags = 0;
    Thread->ThreadFlags = 0;
    Thread->ApcQueueable = TRUE;
    Thread->EnableStackSwap = TRUE;
    Thread->KernelStackResident = TRUE;
    Thread->Alerted[KernelMode] = FALSE;
    Thread->Alerted[UserMode] = FALSE;

    Thread->Process = Process;
    Thread->State = Initialized;
    Thread->WaitStatus = STATUS_SUCCESS;
    Thread->WaitBlockList = NULL;
    Thread->WaitPrcb = NULL;
    Thread->Queue = NULL;
    Thread->WaitIrql = PASSIVE_LEVEL;
    Thread->WaitMode = KernelMode;
    Thread->PreviousMode = KernelMode;
    KiArchSetInitialServiceTable(Thread);
    Thread->SuspendCount = 0;
    Thread->FreezeCount = 0;
    Thread->Saturation = 0;
    Thread->AdjustReason = AdjustNone;
    Thread->AdjustIncrement = 0;
    Thread->Preempted = FALSE;
    Thread->CombinedApcDisable = 0;
    Thread->KernelTime = 0;
    Thread->UserTime = 0;
    Thread->ContextSwitches = 0;

    InitializeListHead(&Thread->MutantListHead);

    /* The APC environments: the thread's own one, and the one it attaches to */
    InitializeListHead(&Thread->ApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Thread->ApcState.ApcListHead[UserMode]);
    Thread->ApcState.Process = Process;
    Thread->ApcState.KernelApcInProgress = FALSE;
    Thread->ApcState.KernelApcPending = FALSE;
    Thread->ApcState.UserApcPending = FALSE;

    InitializeListHead(&Thread->SavedApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Thread->SavedApcState.ApcListHead[UserMode]);
    Thread->SavedApcState.Process = NULL;
    Thread->SavedApcState.KernelApcInProgress = FALSE;
    Thread->SavedApcState.KernelApcPending = FALSE;
    Thread->SavedApcState.UserApcPending = FALSE;

    Thread->ApcStatePointer[OriginalApcEnvironment] = &Thread->ApcState;
    Thread->ApcStatePointer[AttachedApcEnvironment] = &Thread->SavedApcState;
    Thread->ApcStateIndex = OriginalApcEnvironment;

    KeInitializeSpinLock(&Thread->ApcQueueLock);
    Thread->ThreadLock = 0;

    /*
     * The suspend APC lives in the thread, so there is nothing to allocate
     * and nothing for its rundown to free.
     */
    KeInitializeApc(&Thread->SchedulerApc,
                    Thread,
                    OriginalApcEnvironment,
                    KiSuspendNop,
                    KiSuspendRundown,
                    KiSuspendThread,
                    KernelMode,
                    NULL);

    KeInitializeEvent(&Thread->SuspendEvent, NotificationEvent, FALSE);

    /*
     * The thread's own timer, and the block that represents it in a wait. The
     * block is filled in once here because every timed wait uses the same one.
     */
    KeInitializeTimerEx(&Thread->Timer, SynchronizationTimer);
    TimerBlock->Thread = Thread;
    TimerBlock->WaitKey = (USHORT)STATUS_TIMEOUT;
    TimerBlock->WaitType = WaitAny;
    TimerBlock->WaitListEntry.Flink = NULL;
    TimerBlock->WaitListEntry.Blink = NULL;
    Thread->TimerActive = FALSE;
    Thread->WaitBlockCount = 0;

    Thread->Teb = Teb;
    Thread->LargeStack = FALSE;

    Thread->InitialStack = KernelStack;
    Thread->StackBase = KernelStack;
#ifdef _M_ALPHA
    Thread->StackLimit = (ULONG_PTR)KernelStack - KERNEL_LARGE_STACK_SIZE;
#else
    Thread->StackLimit = (ULONG_PTR)KernelStack - KERNEL_STACK_SIZE;
#endif
    Thread->KernelStack = KernelStack;

    Thread->Priority = (SCHAR)Process->BasePriority;
    Thread->BasePriority = (SCHAR)Process->BasePriority;
    Thread->QuantumReset = (UCHAR)Process->QuantumReset;
    Thread->PriorityDecrement = 0;
    KiSetThreadQuantum(Thread, Process->QuantumReset);

    KiCopyProcessorSet(KiThreadAffinity(Thread), KiProcessAffinity(Process));
    KiCopyProcessorSet(KiThreadUserAffinity(Thread), KiProcessAffinity(Process));
    KiSetThreadPrimaryGroup(Thread, KiProcessPrimaryGroup(Process));
    Thread->IdealProcessor = 0;
    Thread->UserIdealProcessor = 0;
    Thread->NextProcessor = 0;

    if (KernelStack == NULL)
        return STATUS_SUCCESS;

    KiInitializeContextThread(Thread,
                              SystemRoutine,
                              StartRoutine,
                              StartContext,
                              Context);

    return STATUS_SUCCESS;
}

/*
 * The form the kernel's own early paths use, where a failure has nowhere to be
 * reported to and would leave a half-built thread behind.
 */
VOID
NTAPI
KeInitializeThread(
    _In_ PKPROCESS Process,
    _Out_ PKTHREAD Thread,
    _In_opt_ PKSYSTEM_ROUTINE SystemRoutine,
    _In_opt_ PKSTART_ROUTINE StartRoutine,
    _In_opt_ PVOID StartContext,
    _In_opt_ PCONTEXT Context,
    _In_opt_ PVOID Teb,
    _In_opt_ PVOID KernelStack)
{
    NTSTATUS Status;

    Status = KeInitThread(Thread,
                          KernelStack,
                          SystemRoutine,
                          StartRoutine,
                          StartContext,
                          Context,
                          Teb,
                          Process);

    if (!NT_SUCCESS(Status))
    {
        KeBugCheckEx(PHASE1_INITIALIZATION_FAILED,
                     Status,
                     (ULONG_PTR)Thread,
                     (ULONG_PTR)Process,
                     0);
    }
}

/*
 * Gives back what KeInitThread took. The stack itself belongs to whoever gave
 * it, so all that is undone here is the thread's claim on it.
 */
VOID
NTAPI
KeUninitThread(
    _Inout_ PKTHREAD Thread)
{
    /* The bounds stay as the record of where the stack was, which a snapshot of an ended thread still reports */
    Thread->InitialStack = NULL;
    Thread->KernelStack = NULL;
}

/*
 * Joins a thread to its process. Until this runs the thread has the process's
 * scheduling attributes copied but is not on its list, so the process cannot
 * see it and nothing will suspend or freeze it with the rest.
 */
VOID
NTAPI
KeStartThread(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    PKPROCESS Process = Thread->ApcState.Process;
    PKNODE Node;
    KI_PROCESSOR_SET Affinity, Narrowed;
    USHORT Group;
    ULONG Ideal;

    ASSERT(Thread->State == Initialized);

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    Thread->BasePriority = (SCHAR)Process->BasePriority;
    Thread->Priority = Thread->BasePriority;
    Thread->QuantumReset = (UCHAR)Process->QuantumReset;
    InterlockedOr((PLONG)&Thread->ThreadFlags,
                  (Process->DisableBoost ? (1L << KTHREAD_DISABLE_BOOST_BIT) : 0) |
                  (Process->AutoAlignment ? (1L << KTHREAD_AUTO_ALIGNMENT_BIT) : 0) |
                  (Process->DisableQuantum ? (1L << KTHREAD_DISABLE_QUANTUM_BIT) : 0));
    KiSetThreadQuantum(Thread, Process->QuantumReset);

    Group = KiProcessPrimaryGroup(Process);
    KiCopyProcessorSet(KiThreadAffinity(Thread), KiProcessAffinity(Process));
    KiCopyProcessorSet(KiThreadUserAffinity(Thread), KiProcessAffinity(Process));
    KiSetThreadPrimaryGroup(Thread, Group);

    /*
     * Threads of one process are spread over the processors of its node in
     * turn, so that a process which creates many threads does not start them
     * all on whichever processor happened to run the creator.
     */
    if (KiAndProcessorSets(Affinity, KiProcessAffinity(Process), KeActiveProcessors.Bitmap))
    {
        /* TODO: a node's processor mask describes only the first word of processors */
        Node = KeNodeBlock[KiProcessIdealNode(Process)];
        if ((KeNumberNodes > 1) && (Node != NULL) && ((Affinity[0] & Node->ProcessorMask) != 0))
        {
            KiClearProcessorSet(Narrowed);
            Narrowed[0] = Affinity[0] & Node->ProcessorMask;
            KiCopyProcessorSet(Affinity, Narrowed);
        }

        /* TODO: ThreadSeed holds only processor numbers below 256 */
        if (!KiFindProcessorInSet(Affinity, (ULONG)KiProcessThreadSeed(Process) + 1, &Ideal))
            Ideal = KiLowestSetProcessor(Affinity);

        Thread->IdealProcessor = Ideal;
        KiProcessThreadSeed(Process) = (UCHAR)Ideal;
        Thread->UserIdealProcessor = Ideal;
        Thread->NextProcessor = Ideal;
    }

    InsertTailList(&Process->ThreadListHead, &Thread->ThreadListEntry);
    InterlockedIncrement((PLONG)&Process->StackCount);

    KiReleaseProcessLock(&ProcessLock);
}

/*
 * The last thing a thread does. Its object is signalled so that whoever waited
 * for it is released, it is taken off its process, and the processor is given
 * up for good: the switch away from this stack is what hands it to the reaper.
 */
VOID
NTAPI
KeTerminateThread(
    _In_ KPRIORITY Increment)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    PKTHREAD Thread = KeGetCurrentThread();
    PKPROCESS Process = Thread->ApcState.Process;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    /* No APC may arrive between signalling the exit and leaving the processor */
    KeEnterCriticalRegion();

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    RemoveEntryList(&Thread->ThreadListEntry);
    InterlockedDecrement((PLONG)&Process->StackCount);

    /* A thread leaving a queue no longer counts against it, so a waiter may take its place */
    {
        PKQUEUE Queue = KiLockThreadQueue(Thread);

        if (Queue != NULL)
        {
            KiAcquireThreadLock(Thread);
            RemoveEntryList(&Thread->QueueListEntry);
            Thread->Queue = NULL;
            KiReleaseThreadLock(Thread);

            KiActivateWaiterQueue(Queue);
            KiReleaseDispatcherObject(&Queue->Header);
        }
    }

    /* A waiter released below may query the thread before the switch that would otherwise charge its last cycles */
    KiChargeThreadCycleTime(KeGetCurrentPrcb(), Thread);

    KiAcquireDispatcherObject(&Thread->Header);
    Thread->Header.SignalState = TRUE;
    if (!IsListEmpty(&Thread->Header.WaitListHead))
        KxUnwaitThread(&Thread->Header, Increment);
    KiReleaseDispatcherObject(&Thread->Header);

    Thread->State = Terminated;
    Thread->WaitIrql = ProcessLock.OldIrql;

    KiReleaseProcessLockFromSynchLevel(&ProcessLock);

    /* The dispatcher is released by the swap, which never comes back here */
    KiSwapThread(Thread, KeGetCurrentPrcb(), FALSE);

    /* Unreachable: a terminated thread is never chosen to run again */
    KeBugCheckEx(ATTEMPTED_SWITCH_FROM_DPC,
                 (ULONG_PTR)Thread,
                 0,
                 0,
                 0);
}

/*
 * Gives up everything a thread still holds that other threads could be waiting
 * on. A mutant held at this point is marked abandoned, which is how the next
 * holder learns that whatever it protected may be half-finished.
 */
VOID
NTAPI
KeRundownThread(VOID)
{
    KIRQL OldIrql;
    PKTHREAD Thread = KeGetCurrentThread();
    PKMUTANT Mutant;
    PLIST_ENTRY Entry;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    if (IsListEmpty(&Thread->MutantListHead))
        return;

    OldIrql = KiEnterDispatcher();

    for (;;)
    {
        KiAcquireThreadLock(Thread);
        Entry = Thread->MutantListHead.Flink;
        KiReleaseThreadLock(Thread);
        if (Entry == &Thread->MutantListHead)
            break;

        Mutant = CONTAINING_RECORD(Entry, KMUTANT, MutantListEntry);
        KiAcquireDispatcherObject(&Mutant->Header);

        /* Someone releasing it as abandoned on this thread's behalf can have taken it off the list first */
        if (Mutant->OwnerThread != Thread)
        {
            KiReleaseDispatcherObject(&Mutant->Header);
            continue;
        }

        /*
         * A mutant that keeps APCs out cannot be abandoned: the thread was
         * running with kernel APCs disabled and has reached its own rundown,
         * which it could not have done without releasing it.
         */
        if (Mutant->ApcDisable != 0)
        {
            KeBugCheckEx(THREAD_TERMINATE_HELD_MUTEX,
                         (ULONG_PTR)Thread,
                         (ULONG_PTR)Mutant,
                         0,
                         0);
        }

        KiAcquireThreadLock(Thread);
        RemoveEntryList(Entry);
        KiReleaseThreadLock(Thread);
        Mutant->OwnerThread = NULL;
        Mutant->Abandoned = TRUE;
        Mutant->Header.SignalState = 1;

        if (!IsListEmpty(&Mutant->Header.WaitListHead))
            KiWaitTest(Mutant, MUTANT_INCREMENT);

        KiReleaseDispatcherObject(&Mutant->Header);
    }

    KiExitDispatcher(OldIrql);
}

/* PUBLIC FUNCTIONS: SUSPENSION ************************************************/

/*
 * The kernel routine of the suspend APC. There is nothing to clean up: the APC
 * is part of the thread, so it is neither freed nor reused.
 */
VOID
NTAPI
KiSuspendNop(
    _In_ PKAPC Apc,
    _Inout_ PKNORMAL_ROUTINE *NormalRoutine,
    _Inout_ PVOID *NormalContext,
    _Inout_ PVOID *SystemArgument1,
    _Inout_ PVOID *SystemArgument2)
{
    UNREFERENCED_PARAMETER(Apc);
    UNREFERENCED_PARAMETER(NormalRoutine);
    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
}

/*
 * The rundown routine of the suspend APC, reached where the thread died with
 * the suspension still queued. Nothing is owned, so nothing is given back.
 */
VOID
NTAPI
KiSuspendRundown(
    _In_ PKAPC Apc)
{
    UNREFERENCED_PARAMETER(Apc);
}

/*
 * Where a suspended thread actually stops. The APC runs in the thread itself
 * and blocks it on its own event, which is why a suspension can only take
 * effect at a point the thread was willing to be interrupted at.
 */
VOID
NTAPI
KiSuspendThread(
    _In_opt_ PVOID NormalContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

#ifdef _M_ARM64
    if (KiChpeDeferSuspension(KeGetCurrentThread()))
        return;
#endif

    KeWaitForSingleObject(&KeGetCurrentThread()->SuspendEvent,
                          Suspended,
                          KernelMode,
                          FALSE,
                          NULL);
}

/*
 * Holds a thread. Suspensions nest, so the thread only stops on the first one
 * and only runs again when the last is taken back. Answers the count before
 * this call.
 */
ULONG
NTAPI
KeSuspendThread(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    ULONG PreviousCount;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    PreviousCount = (ULONG)(UCHAR)Thread->SuspendCount;

    if (PreviousCount == MAXIMUM_SUSPEND_COUNT)
    {
        KiReleaseApcLock(&ApcLock);
        ExRaiseStatus(STATUS_SUSPEND_COUNT_EXCEEDED);
    }

    /* A thread that no longer takes APCs cannot be stopped; only counted */
    if (Thread->ApcQueueable)
    {
        Thread->SuspendCount++;
        if ((PreviousCount == 0) && (Thread->FreezeCount == 0))
            KiArmThreadSuspension(Thread);
    }

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return PreviousCount;
}

/*
 * Takes one suspension back. Answers the count before this call, so a caller
 * that sees zero knows the thread was not suspended at all.
 */
ULONG
NTAPI
KeResumeThread(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    ULONG PreviousCount;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    PreviousCount = (ULONG)(UCHAR)Thread->SuspendCount;
    if (PreviousCount != 0)
    {
        Thread->SuspendCount--;
        KiReleaseThreadSuspension(Thread);
    }

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return PreviousCount;
}

/*
 * Takes every suspension back at once, however deep. Used where a thread must
 * run whatever anyone else asked for, such as to be made to terminate.
 */
ULONG
NTAPI
KeForceResumeThread(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    ULONG PreviousCount;

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    PreviousCount = (ULONG)(UCHAR)Thread->SuspendCount +
                    (ULONG)(UCHAR)Thread->FreezeCount;

    Thread->SuspendCount = 0;
    Thread->FreezeCount = 0;
    KiReleaseThreadSuspension(Thread);

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return PreviousCount;
}

/*
 * Holds every other thread of this process. Used where one thread has to look
 * at the process as a whole and needs the rest of it to stand still.
 *
 * Freezes are counted separately from suspensions so that thawing cannot
 * accidentally resume a thread somebody else had suspended.
 */
VOID
NTAPI
KeFreezeAllThreads(VOID)
{
    KLOCK_QUEUE_HANDLE ProcessLock, ApcLock;
    PKTHREAD Current = KeGetCurrentThread();
    PKPROCESS Process = Current->ApcState.Process;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    KeEnterCriticalRegion();
    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);
        if (Thread == Current)
            continue;

        KiAcquireApcLockAtSynchLevel(Thread, &ApcLock);

        if (Thread->ApcQueueable &&
            ((ULONG)(UCHAR)Thread->FreezeCount != MAXIMUM_SUSPEND_COUNT))
        {
            Thread->FreezeCount++;
            if ((Thread->SuspendCount == 0) && (Thread->FreezeCount == 1))
                KiArmThreadSuspension(Thread);
        }

        KiReleaseApcLockFromSynchLevel(&ApcLock);
    }

    KiReleaseProcessLock(&ProcessLock);
}

/*
 * Lets the rest of the process go again. The critical region taken out by the
 * freeze is given back here, which pairs the two calls.
 */
VOID
NTAPI
KeThawAllThreads(VOID)
{
    KLOCK_QUEUE_HANDLE ProcessLock, ApcLock;
    PKTHREAD Current = KeGetCurrentThread();
    PKPROCESS Process = Current->ApcState.Process;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);
        if (Thread == Current)
            continue;

        KiAcquireApcLockAtSynchLevel(Thread, &ApcLock);

        if (Thread->FreezeCount != 0)
        {
            Thread->FreezeCount--;
            KiReleaseThreadSuspension(Thread);
        }

        KiReleaseApcLockFromSynchLevel(&ApcLock);
    }

    KiReleaseProcessLockFromSynchLevel(&ProcessLock);
    KiExitDispatcher(ProcessLock.OldIrql);
    KeLeaveCriticalRegion();
}

/* PUBLIC FUNCTIONS: ALERTS ****************************************************/

/*
 * Tells a thread that something wants its attention. A thread waiting
 * alertably in that mode is released with STATUS_ALERTED; otherwise the alert
 * is remembered and the next alertable wait sees it at once.
 *
 * Answers whether the thread was already alerted in that mode.
 */
BOOLEAN
NTAPI
KeAlertThread(
    _Inout_ PKTHREAD Thread,
    _In_ KPROCESSOR_MODE AlertMode)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    BOOLEAN PreviousState;

    ASSERT((AlertMode == KernelMode) || (AlertMode == UserMode));

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    /* The thread takes an alert back under its own lock when it starts a wait, so the flag is only looked at inside it */
    KiAcquireThreadLock(Thread);

    PreviousState = Thread->Alerted[(UCHAR)AlertMode];

    if (!PreviousState)
    {
        if ((Thread->State == Waiting) &&
            Thread->Alertable &&
            (AlertMode <= Thread->WaitMode))
        {
            KiUnwaitThread(Thread, STATUS_ALERTED, THREAD_ALERT_INCREMENT);
        }
        else
        {
            Thread->Alerted[(UCHAR)AlertMode] = TRUE;
        }
    }

    KiReleaseThreadLock(Thread);
    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return PreviousState;
}

/*
 * Alerts a thread and lets it out of a suspension in one step, so that an
 * alert cannot be swallowed by the thread still being held.
 */
ULONG
NTAPI
KeAlertResumeThread(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    ULONG PreviousCount;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    KiAcquireThreadLock(Thread);
    if (!Thread->Alerted[KernelMode])
    {
        if ((Thread->State == Waiting) && Thread->Alertable)
            KiUnwaitThread(Thread, STATUS_ALERTED, THREAD_ALERT_INCREMENT);
        else
            Thread->Alerted[KernelMode] = TRUE;
    }
    KiReleaseThreadLock(Thread);


    PreviousCount = (ULONG)(UCHAR)Thread->SuspendCount;
    if (PreviousCount != 0)
    {
        Thread->SuspendCount--;
        KiReleaseThreadSuspension(Thread);
    }

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return PreviousCount;
}

/*
 * Consumes an alert aimed at the calling thread. A user-mode test with user
 * APCs queued and no alert pending reports them instead, which is how the
 * caller learns that there is work for it to run before it waits again.
 */
BOOLEAN
NTAPI
KeTestAlertThread(
    _In_ KPROCESSOR_MODE AlertMode)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    PKTHREAD Thread = KeGetCurrentThread();
    BOOLEAN PreviousState;

    ASSERT((AlertMode == KernelMode) || (AlertMode == UserMode));

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);
    KiAcquireThreadLock(Thread);

    PreviousState = Thread->Alerted[(UCHAR)AlertMode];
    if (PreviousState)
    {
        Thread->Alerted[(UCHAR)AlertMode] = FALSE;
    }
    else if ((AlertMode == UserMode) &&
             !IsListEmpty(&Thread->ApcState.ApcListHead[UserMode]))
    {
        Thread->ApcState.UserApcPending = TRUE;
    }

    KiReleaseThreadLock(Thread);
    KiReleaseApcLock(&ApcLock);
    return PreviousState;
}

/*
 * Consumes an alert aimed at the calling thread in whichever mode it last
 * entered the kernel from, which is what a system call returning to user mode
 * needs before it reports success.
 */
BOOLEAN
NTAPI
KiTestAlert(VOID)
{
    return KeTestAlertThread(KeGetCurrentThread()->PreviousMode);
}

/*
 * The alert a thread waits for by its own identity rather than on an object.
 * A thread parked for one is released directly; otherwise the alert is left
 * pending in the thread's flags for its next such wait to find.
 *
 * Answers whether the thread was woken by this call.
 */
BOOLEAN
NTAPI
KeAlertThreadByThreadId(
    _Inout_ PKTHREAD Thread)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    BOOLEAN Woken = FALSE;

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    KiAcquireThreadLock(Thread);
    if ((Thread->State == Waiting) &&
        (Thread->WaitReason == WrAlertByThreadId))
    {
        KiUnwaitThread(Thread, STATUS_ALERTED, EVENT_INCREMENT);
        Woken = TRUE;
    }
    else
    {
        InterlockedBitTestAndSet((PLONG)&Thread->ThreadFlags,
                                 KTHREAD_ALERTED_BY_THREAD_ID_BIT);
    }
    KiReleaseThreadLock(Thread);

    KiReleaseApcLockFromSynchLevel(&ApcLock);
    KiExitDispatcher(ApcLock.OldIrql);

    return Woken;
}

/* PUBLIC FUNCTIONS: SCHEDULING ATTRIBUTES *************************************/

/*
 * Makes a thread runnable. Used once after creation and by whoever brings a
 * thread back from a state the dispatcher does not manage.
 */
VOID
NTAPI
KeReadyThread(
    _Inout_ PKTHREAD Thread)
{
    KIRQL OldIrql;

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);
    KiReadyThread(Thread);
    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);
}

/*
 * Whether a thread has finished. The thread object is signalled exactly once,
 * when the thread terminates, and stays signalled.
 */
BOOLEAN
NTAPI
KeReadStateThread(
    _In_ PKTHREAD Thread)
{
    ASSERT_THREAD(Thread);

    return (BOOLEAN)(Thread->Header.SignalState != 0);
}

/*
 * Moves a thread's current priority. The base priority is untouched, so the
 * usual decay will bring the thread back towards it; a caller that wants the
 * change to last has to move the base instead.
 */
KPRIORITY
NTAPI
KeSetPriorityThread(
    _Inout_ PKTHREAD Thread,
    _In_ KPRIORITY Priority)
{
    KIRQL OldIrql;
    KPRIORITY OldPriority;

    ASSERT_THREAD(Thread);
    ASSERT((Priority >= LOW_PRIORITY) && (Priority <= HIGH_PRIORITY));
    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    OldPriority = Thread->Priority;

    /* An explicit priority replaces any boost, and the thread decays back to it */
    Thread->BasePriority = (SCHAR)Priority;
    Thread->Saturation = 0;
    Thread->PriorityDecrement = 0;
    KiSetThreadQuantum(Thread, Thread->QuantumReset);
    KiSetPriorityThread(Thread, Priority);

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return OldPriority;
}

/*
 * Moves a thread's base priority, which is the level its current priority
 * decays back to. The increment is relative to the process, and is clamped to
 * the band the process's own class allows.
 *
 * Answers the previous increment.
 */
LONG
NTAPI
KeSetBasePriorityThread(
    _Inout_ PKTHREAD Thread,
    _In_ LONG Increment)
{
    KIRQL OldIrql;
    PKPROCESS Process;
    KPRIORITY OldBase, NewBase;
    LONG OldIncrement;

    ASSERT_THREAD(Thread);
    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    Process = Thread->ApcState.Process;
    OldBase = Thread->BasePriority;
    OldIncrement = OldBase - Process->BasePriority;

    /*
     * Saturation records a request that went past the band so that reversing
     * it lands back where it started rather than at the clamp.
     */
    if (Thread->Saturation != 0)
        OldIncrement = (Thread->Saturation > 0) ? (HIGH_PRIORITY + 1) / 2
                                                : -((HIGH_PRIORITY + 1) / 2);

    if (Increment >= ((HIGH_PRIORITY + 1) / 2))
    {
        Thread->Saturation = 1;
        NewBase = (Process->BasePriority >= LOW_REALTIME_PRIORITY)
                      ? HIGH_PRIORITY
                      : LOW_REALTIME_PRIORITY - 1;
    }
    else if (Increment <= -((HIGH_PRIORITY + 1) / 2))
    {
        Thread->Saturation = -1;
        NewBase = (Process->BasePriority >= LOW_REALTIME_PRIORITY)
                      ? LOW_REALTIME_PRIORITY
                      : 1;
    }
    else
    {
        Thread->Saturation = 0;
        NewBase = KiClampBasePriority(Process,
                                      Process->BasePriority + Increment);
    }

    Thread->BasePriority = (SCHAR)NewBase;
    Thread->PriorityDecrement = 0;
    KiSetThreadQuantum(Thread, Thread->QuantumReset);
    KiSetPriorityThread(Thread, NewBase);

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return OldIncrement;
}

/*
 * Moves a thread's base priority to an absolute level rather than to one
 * relative to its process. Answers the previous base priority.
 */
LONG
NTAPI
KeSetActualBasePriorityThread(
    _Inout_ PKTHREAD Thread,
    _In_ LONG Priority)
{
    KIRQL OldIrql;
    KPRIORITY OldBase, NewBase;

    ASSERT_THREAD(Thread);
    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    OldBase = Thread->BasePriority;
    NewBase = KiClampBasePriority(Thread->ApcState.Process, Priority);

    Thread->Saturation = 0;
    Thread->BasePriority = (SCHAR)NewBase;
    Thread->PriorityDecrement = 0;
    KiSetThreadQuantum(Thread, Thread->QuantumReset);
    KiSetPriorityThread(Thread, NewBase);

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return OldBase;
}

/*
 * Raises a thread for one turn without touching its base priority, so the
 * decay takes the boost back. Used where something a thread was waiting for
 * has arrived and the waiter should see it before the system moves on.
 */
VOID
NTAPI
KeBoostPriorityThread(
    _Inout_ PKTHREAD Thread,
    _In_ KPRIORITY Increment)
{
    KIRQL OldIrql;
    KPRIORITY Priority;

    ASSERT_THREAD(Thread);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    /* Real-time threads are not boosted: their priority is the caller's word */
    if ((Thread->BasePriority < LOW_REALTIME_PRIORITY) &&
        !Thread->DisableBoost &&
        (Thread->PriorityDecrement == 0))
    {
        Priority = Thread->BasePriority + Increment;
        if (Priority > (LOW_REALTIME_PRIORITY - 1))
            Priority = LOW_REALTIME_PRIORITY - 1;

        if (Priority > Thread->Priority)
        {
            Thread->PriorityDecrement = Priority - Thread->BasePriority;
            KiSetThreadQuantum(Thread, Thread->QuantumReset);
            KiSetPriorityThread(Thread, Priority);
        }
    }

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);
}

KPRIORITY
NTAPI
KeQueryPriorityThread(
    _In_ PKTHREAD Thread)
{
    ASSERT_THREAD(Thread);

    return Thread->Priority;
}

/*
 * The base priority as an increment over the process's, which is the form
 * KeSetBasePriorityThread takes.
 */
LONG
NTAPI
KeQueryBasePriorityThread(
    _In_ PKTHREAD Thread)
{
    KIRQL OldIrql;
    LONG Increment;

    ASSERT_THREAD(Thread);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    if (Thread->Saturation != 0)
    {
        Increment = (Thread->Saturation > 0) ? (HIGH_PRIORITY + 1) / 2
                                             : -((HIGH_PRIORITY + 1) / 2);
    }
    else
    {
        Increment = Thread->BasePriority - Thread->ApcState.Process->BasePriority;
    }

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return Increment;
}

/*
 * Replaces one of the floors a thread's priority is held above and answers the
 * floor it replaces. The caller keeps the floor's value in a byte of its own;
 * the thread only counts how many holders ask for each level. A request for a
 * level no floor can have is a question: the floor is reported and left alone.
 */
CHAR
NTAPI
KeExchangePriorityFloorThread(
    _Inout_ PKTHREAD Thread,
    _Inout_ PCHAR StoredFloor,
    _In_ LONG NewFloor)
{
    KPRIORITY Unfloored;
    CHAR Previous;
    KIRQL OldIrql;

    ASSERT_THREAD(Thread);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    Previous = *StoredFloor;

    if ((ULONG)NewFloor <= LOW_REALTIME_PRIORITY)
    {
        Unfloored = KiGetUnflooredPriority(Thread);

        KiUpdatePriorityFloor(Thread, Previous, NewFloor);
        *StoredFloor = (CHAR)NewFloor;

        KiSetPriorityThread(Thread, Unfloored);
    }

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return Previous;
}

/*
 * The priority the thread would actually run at, which is its current priority
 * raised to the highest floor in force on it.
 */
KPRIORITY
NTAPI
KeQueryEffectivePriorityThread(
    _In_ PKTHREAD Thread)
{
    KIRQL OldIrql;
    KPRIORITY Priority;

    ASSERT_THREAD(Thread);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);
    Priority = KiApplyPriorityFloor(Thread, KiGetUnflooredPriority(Thread));
    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return Priority;
}

/*
 * How long a thread has run. The two counts are in clock ticks and are charged
 * from the clock interrupt, so they move in increments of the clock and not
 * continuously.
 */
ULONG
NTAPI
KeQueryRuntimeThread(
    _In_ PKTHREAD Thread,
    _Out_ PULONG UserTime)
{
    ASSERT_THREAD(Thread);

    *UserTime = Thread->UserTime;
    return Thread->KernelTime;
}

/* Affinity wins over CPU sets that share none of its processors */
VOID
FASTCALL
KiThreadCpuSetAffinity(
    _In_ PKTHREAD Thread,
    _In_ const KAFFINITY *Affinity,
    _Out_writes_(KE_MAXIMUM_GROUPS) KAFFINITY *Effective)
{
    PETHREAD Ethread = CONTAINING_RECORD(Thread, ETHREAD, Tcb);
    KAFFINITY Selected;

    KiCopyProcessorSet(Effective, Affinity);
    if (Ethread->IndirectCpuSets)
        return;

    /* TODO: a thread that selected no CPU sets is not yet held to its process's default ones */
    /* TODO: the selected CPU sets describe only the first word of processors */
    Selected = (KAFFINITY)Ethread->SelectedCpuSets;
    if ((Affinity[0] & Selected) != 0)
    {
        KiClearProcessorSet(Effective);
        Effective[0] = Affinity[0] & Selected;
    }
}

/* Entered with the thread lock held at SYNCH_LEVEL */
VOID
FASTCALL
KiSetUserAffinityThread(
    _Inout_ PKTHREAD Thread,
    _In_ const KAFFINITY *Affinity)
{
    KI_PROCESSOR_SET Effective;

    ASSERT(KiDoProcessorSetsIntersect(Affinity, KeActiveProcessors.Bitmap));

    KiCopyProcessorSet(KiThreadUserAffinity(Thread), Affinity);
    if (!Thread->SystemAffinityActive)
    {
        KiThreadCpuSetAffinity(Thread, Affinity, Effective);
        KiSetAffinityThread(Thread, Effective);
    }
}

USHORT
NTAPI
KeQueryPrimaryGroupThread(
    _In_ PKTHREAD Thread)
{
    return KiThreadPrimaryGroup(Thread);
}

KAFFINITY
NTAPI
KeQueryGroupAffinityThread(
    _In_ PKTHREAD Thread,
    _In_ USHORT Group)
{
    return KiQueryGroupOfProcessorSet(KiThreadAffinity(Thread), Group);
}

/* The affinity in force names one group while a system affinity region lasts, which need not be the primary group */
VOID
NTAPI
KeQueryActualGroupAffinityThread(
    _In_ PKTHREAD Thread,
    _Out_ PGROUP_AFFINITY Affinity)
{
    USHORT Groups = KeQueryMaximumGroupCount();
    USHORT Group;

    RtlZeroMemory(Affinity, sizeof(*Affinity));
    Affinity->Group = KiThreadPrimaryGroup(Thread);
    Affinity->Mask = KiQueryGroupOfProcessorSet(KiThreadAffinity(Thread), Affinity->Group);

    for (Group = 0; (Affinity->Mask == 0) && (Group < Groups); Group++)
    {
        Affinity->Mask = KiQueryGroupOfProcessorSet(KiThreadAffinity(Thread), Group);
        if (Affinity->Mask != 0)
            Affinity->Group = Group;
    }
}

/*
 * Windows documents the group a thread is confined to this way as becoming its
 * primary group. No processors stand for those of the process, and processors
 * the process does not have open their whole group to it.
 */
VOID
NTAPI
KeSetGroupAffinityThread(
    _Inout_ PKTHREAD Thread,
    _In_ USHORT Group,
    _In_ KAFFINITY Affinity)
{
    PKPROCESS Process = Thread->Process;
    KAFFINITY *ProcessAffinity = KiProcessAffinity(Process);
    KLOCK_QUEUE_HANDLE ProcessLock;
    KI_PROCESSOR_SET NewAffinity;

    ASSERT_THREAD(Thread);

    KiClearProcessorSet(NewAffinity);
    KiAssignGroupOfProcessorSet(NewAffinity, Group, Affinity);

    /* The process keeps its processors until the thread is placed on them */
    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    if (Affinity == 0)
    {
        Group = KiProcessPrimaryGroup(Process);
        KiCopyProcessorSet(NewAffinity, ProcessAffinity);
    }
    else if (!KiIsProcessorSubset(NewAffinity, ProcessAffinity))
    {
        KiAssignGroupOfProcessorSet(ProcessAffinity,
                                    Group,
                                    KiQueryGroupOfProcessorSet(ProcessAffinity, Group) | KeQueryGroupAffinity(Group));
    }

    KiAcquireThreadLock(Thread);
    KiSetThreadPrimaryGroup(Thread, Group);
    KiSetUserAffinityThread(Thread, NewAffinity);
    KiReleaseThreadLock(Thread);

    KiReleaseProcessLockFromSynchLevel(&ProcessLock);
    KiExitDispatcher(ProcessLock.OldIrql);
}

VOID
NTAPI
KiSetProcessorAffinityThread(
    _Inout_ PKTHREAD Thread,
    _In_ ULONG Number)
{
    KI_PROCESSOR_SET Affinity;
    KIRQL OldIrql;

    ASSERT_THREAD(Thread);
    ASSERT(Number < KeProcessorCount);

    KiClearProcessorSet(Affinity);
    KiAddProcessorToSet(Affinity, Number);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);
    KiSetThreadPrimaryGroup(Thread, (USHORT)(Number / KiMaximumGroupSize));
    KiSetUserAffinityThread(Thread, Affinity);
    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);
}

/*
 * Confines a thread to a set of processors on the caller's behalf. The set
 * becomes the thread's user affinity, which is what a system affinity region
 * will restore when it ends.
 */
KAFFINITY
NTAPI
KeSetAffinityThread(
    _Inout_ PKTHREAD Thread,
    _In_ KAFFINITY Affinity)
{
    KI_PROCESSOR_SET NewAffinity;
    KIRQL OldIrql;
    KAFFINITY OldAffinity;
    USHORT Group;

    ASSERT_THREAD(Thread);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    /* Windows documents a mask without a group as naming processors of the thread's primary group */
    Group = KiThreadPrimaryGroup(Thread);
    KiClearProcessorSet(NewAffinity);
    KiAssignGroupOfProcessorSet(NewAffinity, Group, Affinity);

    /* A system affinity region in force wins until it ends, and is what the caller is told it replaced */
    OldAffinity = KiQueryGroupOfProcessorSet(Thread->SystemAffinityActive ? KiThreadAffinity(Thread)
                                                                          : KiThreadUserAffinity(Thread),
                                             Group);
    KiSetUserAffinityThread(Thread, NewAffinity);

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return OldAffinity;
}

/*
 * Confines a thread to processors of its primary group that its process has.
 * Processors the machine lacks do not count. Answers whether the mask was one
 * the process allows; it is looked at and set while the process keeps its own.
 */
BOOLEAN
NTAPI
KeSetLegacyAffinityThread(
    _Inout_ PKTHREAD Thread,
    _In_ KAFFINITY Affinity)
{
    PKPROCESS Process = Thread->Process;
    KLOCK_QUEUE_HANDLE ProcessLock;
    KI_PROCESSOR_SET NewAffinity;
    BOOLEAN Allowed;

    ASSERT_THREAD(Thread);

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);
    KiAcquireThreadLock(Thread);

    KiClearProcessorSet(NewAffinity);
    KiAssignGroupOfProcessorSet(NewAffinity, KiThreadPrimaryGroup(Thread), Affinity);
    Allowed = KiAndProcessorSets(NewAffinity, NewAffinity, KeActiveProcessors.Bitmap) &&
              KiIsProcessorSubset(NewAffinity, KiProcessAffinity(Process));
    if (Allowed)
        KiSetUserAffinityThread(Thread, NewAffinity);

    KiReleaseThreadLock(Thread);
    KiReleaseProcessLockFromSynchLevel(&ProcessLock);
    KiExitDispatcher(ProcessLock.OldIrql);

    return Allowed;
}

/*
 * Confines the calling thread for as long as the kernel needs it there,
 * overriding whatever the caller asked for. Answers what to give back, which
 * is zero when no region was already in force.
 */
KAFFINITY
NTAPI
KeSetSystemAffinityThreadEx(
    _In_ KAFFINITY Affinity)
{
    GROUP_AFFINITY Previous;

    /* FIXME: the documentation does not say what a mask naming no active processor does; here it changes nothing */
    if ((Affinity & KeQueryGroupAffinity(0)) == 0)
        return 0;

    /* Windows documents this mask as naming processors of group 0 */
    KiSetSystemGroupAffinityThread(0, Affinity, &Previous);
    return Previous.Mask;
}

VOID
NTAPI
KiSetSystemGroupAffinityThread(
    _In_ USHORT Group,
    _In_ KAFFINITY Affinity,
    _Out_ PGROUP_AFFINITY Previous)
{
    KI_PROCESSOR_SET NewAffinity;

    KiClearProcessorSet(NewAffinity);
    KiAssignGroupOfProcessorSet(NewAffinity, Group, Affinity);
    KiSetSystemAffinityThread(NewAffinity, Previous);
}

VOID
NTAPI
KiSetSystemProcessorAffinityThread(
    _In_ ULONG Number,
    _Out_ PGROUP_AFFINITY Previous)
{
    KI_PROCESSOR_SET NewAffinity;

    KiClearProcessorSet(NewAffinity);
    KiAddProcessorToSet(NewAffinity, Number);
    KiSetSystemAffinityThread(NewAffinity, Previous);
}

/* The region it replaced is answered the way the group interface names one, zeroed when there was none */
VOID
NTAPI
KiSetSystemAffinityThread(
    _In_ const KAFFINITY *NewAffinity,
    _Out_ PGROUP_AFFINITY Previous)
{
    PKTHREAD Thread = KeGetCurrentThread();
    USHORT Groups = KeQueryMaximumGroupCount();
    KIRQL OldIrql;
    USHORT Index;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    RtlZeroMemory(Previous, sizeof(*Previous));
    ASSERT(KiDoProcessorSetsIntersect(NewAffinity, KeActiveProcessors.Bitmap));

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    if (Thread->SystemAffinityActive)
    {
        for (Index = 0; Index < Groups; Index++)
        {
            Previous->Mask = KiQueryGroupOfProcessorSet(KiThreadAffinity(Thread), Index);
            if (Previous->Mask != 0)
            {
                Previous->Group = Index;
                break;
            }
        }
    }

    KiSetThreadMiscFlag(Thread, KTHREAD_SYSTEM_AFFINITY_ACTIVE_BIT);
    KiSetAffinityThread(Thread, NewAffinity);

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);
}

VOID
NTAPI
KeSetSystemAffinityThread(
    _In_ KAFFINITY Affinity)
{
    KeSetSystemAffinityThreadEx(Affinity);
}

/*
 * Ends a system affinity region. With a non-zero affinity the region does not
 * end: the caller is restoring an outer region it found in force.
 */
VOID
NTAPI
KeRevertToUserAffinityThreadEx(
    _In_ KAFFINITY Affinity)
{
    /* Windows documents this mask as naming processors of group 0; one that names no active processor ends the region */
    if ((Affinity & KeQueryGroupAffinity(0)) == 0)
        Affinity = 0;

    KiRevertToUserGroupAffinityThread(0, Affinity);
}

VOID
NTAPI
KiRevertToUserGroupAffinityThread(
    _In_ USHORT Group,
    _In_ KAFFINITY Affinity)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KI_PROCESSOR_SET NewAffinity;
    KIRQL OldIrql;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    if (Affinity != 0)
    {
        KiClearProcessorSet(NewAffinity);
        KiAssignGroupOfProcessorSet(NewAffinity, Group, Affinity);
        ASSERT(KiDoProcessorSetsIntersect(NewAffinity, KeActiveProcessors.Bitmap));
        KiSetAffinityThread(Thread, NewAffinity);
    }
    else
    {
        KiClearThreadMiscFlag(Thread, KTHREAD_SYSTEM_AFFINITY_ACTIVE_BIT);
        KiThreadCpuSetAffinity(Thread, KiThreadUserAffinity(Thread), NewAffinity);
        KiSetAffinityThread(Thread, NewAffinity);
    }

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);
}

VOID
NTAPI
KeRevertToUserAffinityThread(VOID)
{
    KeRevertToUserAffinityThreadEx(0);
}

/*
 * Names the processor a thread would rather run on. It is a preference, not a
 * restriction: the affinity decides where the thread may run at all.
 *
 * Answers the previous preference.
 */
UCHAR
NTAPI
KeSetIdealProcessorThread(
    _Inout_ PKTHREAD Thread,
    _In_ UCHAR Processor)
{
    KIRQL OldIrql;
    UCHAR Previous;
    ULONG Number;

    ASSERT_THREAD(Thread);
    ASSERT(Processor < KiMaximumGroupSize || Processor == MAXIMUM_PROCESSORS);

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    Previous = (UCHAR)(Thread->UserIdealProcessor % KiMaximumGroupSize);
    if (Processor < KiMaximumGroupSize)
    {
        /* A processor named without a group is one of the thread's primary group */
        Number = (ULONG)KiThreadPrimaryGroup(Thread) * KiMaximumGroupSize + Processor;
        ASSERT(Number < KE_MAXIMUM_PROCESSORS);
        Thread->UserIdealProcessor = Number;

        /* TODO: no layout-neutral flag records that the choice was explicit */
        if (!Thread->SystemAffinityActive)
            Thread->IdealProcessor = Number;
    }

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return Previous;
}

/* Answers the previous preference, and STATUS_INVALID_PARAMETER for a processor that is not there */
NTSTATUS
NTAPI
KeSetIdealProcessorThreadEx(
    _Inout_ PKTHREAD Thread,
    _In_ PPROCESSOR_NUMBER Processor,
    _Out_ PPROCESSOR_NUMBER Previous)
{
    ULONG Number = KeGetProcessorIndexFromNumber(Processor);
    KIRQL OldIrql;

    ASSERT_THREAD(Thread);

    if (Number == INVALID_PROCESSOR_INDEX)
        return STATUS_INVALID_PARAMETER;

    OldIrql = KiEnterDispatcher();
    KiAcquireThreadLock(Thread);

    Previous->Group = (USHORT)(Thread->UserIdealProcessor / KiMaximumGroupSize);
    Previous->Number = (UCHAR)(Thread->UserIdealProcessor % KiMaximumGroupSize);
    Previous->Reserved = 0;
    Thread->UserIdealProcessor = Number;

    /* FIXME: Windows documents the ideal processor as one of the primary group; whether naming another group moves the primary group is not established, and here it does not */
    if (!Thread->SystemAffinityActive)
        Thread->IdealProcessor = Number;

    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);

    return STATUS_SUCCESS;
}

/*
 * Lets the memory manager take this thread's kernel stack away while it waits,
 * or stops it doing so. A thread that holds state on its stack across a long
 * wait turns it off. Answers the previous setting.
 */
BOOLEAN
NTAPI
KeSetKernelStackSwapEnable(
    _In_ BOOLEAN Enable)
{
    PKTHREAD Thread = KeGetCurrentThread();

    if (Enable)
    {
        return InterlockedBitTestAndSet((PLONG)&Thread->ThreadFlags,
                                        KTHREAD_ENABLE_STACK_SWAP_BIT);
    }

    return InterlockedBitTestAndReset((PLONG)&Thread->ThreadFlags,
                                      KTHREAD_ENABLE_STACK_SWAP_BIT);
}

/*
 * Turns priority boosting off for a thread, which a caller does when it has
 * set a priority it means to keep. Answers the previous setting.
 */
BOOLEAN
NTAPI
KeSetDisableBoostThread(
    _Inout_ PKTHREAD Thread,
    _In_ BOOLEAN Disable)
{
    ASSERT_THREAD(Thread);
    ASSERT((Disable == FALSE) || (Disable == TRUE));

    if (Disable)
    {
        return InterlockedBitTestAndSet((PLONG)&Thread->ThreadFlags,
                                        KTHREAD_DISABLE_BOOST_BIT);
    }

    return InterlockedBitTestAndReset((PLONG)&Thread->ThreadFlags,
                                      KTHREAD_DISABLE_BOOST_BIT);
}

/*
 * Whether unaligned data accesses made by this thread are fixed up rather than
 * raised. Answers the previous setting.
 */
BOOLEAN
NTAPI
KeSetAutoAlignmentThread(
    _Inout_ PKTHREAD Thread,
    _In_ BOOLEAN Enable)
{
    ASSERT_THREAD(Thread);

    if (Enable)
    {
        return InterlockedBitTestAndSet((PLONG)&Thread->ThreadFlags,
                                        KTHREAD_AUTO_ALIGNMENT_BIT);
    }

    return InterlockedBitTestAndReset((PLONG)&Thread->ThreadFlags,
                                      KTHREAD_AUTO_ALIGNMENT_BIT);
}

/*
 * The next processor of a set, starting after the one named and wrapping
 * round. It is what spreads successive choices over a set rather than
 * returning its lowest member every time.
 */
UCHAR
NTAPI
KeFindNextRightSetAffinity(
    _In_ UCHAR Number,
    _In_ KAFFINITY Set)
{
    KAFFINITY Above;
    ULONG Bit;

    ASSERT(Set != 0);

    /* Everything strictly above Number; empty once Number is the top bit */
    Above = Set & ~((AFFINITY_MASK(Number) << 1) - 1);

    NT_VERIFY(BitScanForwardAffinity(&Bit, (Above != 0) ? Above : Set));
    return (UCHAR)Bit;
}

/* EOF */
