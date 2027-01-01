/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The kernel's half of a process, and running inside somebody else's
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

typedef struct _PROCESS_VALUES
{
    LARGE_INTEGER TotalKernelTime;
    LARGE_INTEGER TotalUserTime;
    IO_COUNTERS IoInfo;
} PROCESS_VALUES, *PPROCESS_VALUES;

/* GLOBALS ********************************************************************/

/* Every process in the system, so that the balance manager and the swapper
   have somewhere to start from. */
LIST_ENTRY KiProcessListHead;

static KSPIN_LOCK KiProcessListLock;

/* Processes and stacks the swapper has been asked to bring in or push out. */
LIST_ENTRY KiProcessInSwapListHead;
LIST_ENTRY KiProcessOutSwapListHead;
LIST_ENTRY KiStackInSwapListHead;

/* How the swapper is told there is something on those lists. */
KEVENT KiSwapEvent;

/* The system service tables. The shadow one carries the window manager's
   services as well, and a thread is pointed at one or the other by whether it
   has ever made a window manager call. */
KSERVICE_TABLE_DESCRIPTOR KeServiceDescriptorTable[SSDT_MAX_ENTRIES];
KSERVICE_TABLE_DESCRIPTOR KeServiceDescriptorTableShadow[SSDT_MAX_ENTRIES];
/* TODO: no thread is dispatched through the filtered table */
KSERVICE_TABLE_DESCRIPTOR KeServiceDescriptorTableFilter[SSDT_MAX_ENTRIES];

/* The user-mode routines the kernel returns to for the things it cannot do
   from kernel mode. ntdll publishes their addresses during its own startup. */
PVOID KeUserApcDispatcher;
PVOID KeUserCallbackDispatcher;
PVOID KeUserExceptionDispatcher;
PVOID KeUserExceptionDispatcherWorker;
PVOID KeRaiseUserExceptionDispatcher;
PVOID KeUserEmulationDispatcher;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Moves one thread's base priority with its process, keeping the distance the
 * thread had asked for. A thread at the saturation end of its band stays
 * there, because that is what saturation means.
 *
 * Entered with the process lock held at SYNCH_LEVEL.
 */
static
VOID
KiAdjustThreadToProcessPriority(
    _Inout_ PKTHREAD Thread,
    _In_ KPRIORITY OldProcessBase,
    _In_ KPRIORITY NewProcessBase)
{
    KPRIORITY Priority;

    KiAcquireThreadLock(Thread);

    if (Thread->Saturation > 0)
    {
        Priority = (NewProcessBase >= LOW_REALTIME_PRIORITY)
                       ? HIGH_PRIORITY
                       : LOW_REALTIME_PRIORITY - 1;
    }
    else if (Thread->Saturation < 0)
    {
        Priority = (NewProcessBase >= LOW_REALTIME_PRIORITY)
                       ? LOW_REALTIME_PRIORITY
                       : 1;
    }
    else
    {
        Priority = Thread->BasePriority + (NewProcessBase - OldProcessBase);

        if (NewProcessBase >= LOW_REALTIME_PRIORITY)
        {
            if (Priority < LOW_REALTIME_PRIORITY)
                Priority = LOW_REALTIME_PRIORITY;
            if (Priority > HIGH_PRIORITY)
                Priority = HIGH_PRIORITY;
        }
        else
        {
            if (Priority >= LOW_REALTIME_PRIORITY)
                Priority = LOW_REALTIME_PRIORITY - 1;
            if (Priority <= LOW_PRIORITY)
                Priority = 1;
        }
    }

    Thread->BasePriority = (SCHAR)Priority;
    Thread->PriorityDecrement = 0;
    KiSetPriorityThread(Thread, Priority);

    KiReleaseThreadLock(Thread);
}

/*
 * Swaps the thread's APC environments so that the one it is running in belongs
 * to the process being attached to, and the one it came from is held aside.
 *
 * Entered with the thread's APC lock held at SYNCH_LEVEL; it is released here,
 * because the address space change must not be made under it.
 */
VOID
NTAPI
KiAttachProcess(
    _Inout_ struct _KTHREAD *Thread,
    _Inout_ struct _KPROCESS *Process,
    _Inout_ PKLOCK_QUEUE_HANDLE ApcLock,
    _Out_ struct _KAPC_STATE *SavedApcState)
{
    PKPROCESS OldProcess = Thread->ApcState.Process;

    ASSERT(Process != OldProcess);

    /* Put the environment the thread came from out of reach */
    KiMoveApcState(&Thread->ApcState, SavedApcState);

    InitializeListHead(&Thread->ApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Thread->ApcState.ApcListHead[UserMode]);
    Thread->ApcState.Process = Process;
    Thread->ApcState.KernelApcInProgress = FALSE;
    Thread->ApcState.KernelApcPending = FALSE;
    Thread->ApcState.UserApcPending = FALSE;

    /*
     * Where the thread's own saved slot was used, the two environments trade
     * places so that an APC aimed at the original one still finds it.
     */
    if (SavedApcState == &Thread->SavedApcState)
    {
        Thread->ApcStatePointer[OriginalApcEnvironment] = &Thread->SavedApcState;
        Thread->ApcStatePointer[AttachedApcEnvironment] = &Thread->ApcState;
        Thread->ApcStateIndex = AttachedApcEnvironment;
    }

    InterlockedIncrement((PLONG)&Process->StackCount);

    KiReleaseApcLockFromSynchLevel(ApcLock);

    /* The architecture layer puts the new address space in place */
    KiSwapProcess(Process, OldProcess);

    KiExitDispatcher(ApcLock->OldIrql);
}

/*
 * Puts a process on, or takes it off, the list of every process the kernel
 * knows. The first one is put there while the processor is still above the
 * level the list's lock is taken at, so the level is only ever raised.
 */
static
VOID
KiLinkProcess(
    _Inout_ PKPROCESS Process,
    _In_ BOOLEAN Link)
{
    KIRQL OldIrql = KeGetCurrentIrql();

    if (OldIrql < SYNCH_LEVEL) KeRaiseIrql(SYNCH_LEVEL, &OldIrql);
    KiAcquireFlagLock(&KiProcessListLock);

    if (Link)
        InsertTailList(&KiProcessListHead, &Process->ProcessListEntry);
    else
        RemoveEntryList(&Process->ProcessListEntry);

    KiReleaseFlagLock(&KiProcessListLock);
    if (OldIrql < SYNCH_LEVEL) KeLowerIrql(OldIrql);
}

static KI_PROCESS_AFFINITY KiInitialProcessAffinity;
static volatile LONG KiPrimaryGroupSeed;

/* The primary group only says which group a mask given without one names; it does not decide where threads run */
static
USHORT
KiSelectPrimaryGroup(
    _In_ const KAFFINITY *Affinity)
{
    USHORT Groups = KeQueryActiveGroupCount();
    USHORT First = (USHORT)((ULONG)InterlockedIncrement(&KiPrimaryGroupSeed) % Groups);
    USHORT Offset, Group;

    for (Offset = 0; Offset < Groups; Offset++)
    {
        Group = (USHORT)((First + Offset) % Groups);
        if ((KiQueryGroupOfProcessorSet(Affinity, Group) & KeQueryGroupAffinity(Group)) != 0)
            return Group;
    }

    return 0;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Builds the kernel's half of a process. The threads it will own inherit their
 * scheduling attributes from here, so what is set now decides how every one of
 * them starts.
 */
VOID
NTAPI
KeInitializeProcess(
    _Out_ struct _KPROCESS *Process,
    _In_ KPRIORITY Priority,
    _In_opt_ const KAFFINITY *Affinity,
    _In_ PULONG_PTR DirectoryTableBase,
    _In_ BOOLEAN Enable)
{
    ULONG Word;

    if (Process == &KiInitialProcess.Pcb)
        KiAttachProcessAffinity(Process, &KiInitialProcessAffinity);

    Process->Header.Type = ProcessObject;
    Process->Header.Signalling = FALSE;
    Process->Header.Size = sizeof(KPROCESS) / sizeof(LONG);
    Process->Header.Inserted = FALSE;
    Process->Header.DebugActive = FALSE;
    Process->Header.SignalState = 0;
    InitializeListHead(&Process->Header.WaitListHead);

    InitializeListHead(&Process->ProfileListHead);
    InitializeListHead(&Process->ThreadListHead);
    InitializeListHead(&Process->ReadyListHead);
    Process->SwapListEntry.Next = NULL;

    KeInitializeSpinLock(&Process->ProcessLock);

    /* No set means every processor, those not started yet included */
    for (Word = 0; Word < KiProcessorSetWords; Word++)
    {
        KiProcessAffinity(Process)[Word] = (Affinity != NULL) ? Affinity[Word] : (KAFFINITY)-1;
        KiProcessActiveProcessors(Process)[Word] = 0;
    }
    KiSetProcessPrimaryGroup(Process, KiSelectPrimaryGroup(KiProcessAffinity(Process)));
    Process->BasePriority = (SCHAR)Priority;
    Process->QuantumReset = 6;
    KiProcessThreadSeed(Process) = 0;
    KiProcessIdealNode(Process) = 0;
    Process->StackCount = 0;
    Process->ProcessFlags = 0;
    Process->AutoAlignment = Enable;
    Process->KernelTime = 0;
    Process->UserTime = 0;
    Process->ReadyTime = 0;
    Process->CycleTime = 0;
    Process->ContextSwitches = 0;
    Process->FreezeCount = 0;
    KiArchInitializeProcess(Process);

    KPROCESS_DTB0(Process) = DirectoryTableBase[0];
    KPROCESS_DTB1(Process) = DirectoryTableBase[1];

    KiLinkProcess(Process, TRUE);
}

/*
 * Undoes the kernel's half of a process before its memory goes back. A
 * process whose kernel half was never built is not on the list.
 */
VOID
NTAPI
KeUninitializeProcess(
    _Inout_ struct _KPROCESS *Process)
{
    if (Process->ProcessListEntry.Flink == NULL) return;

    KiLinkProcess(Process, FALSE);
    Process->ProcessListEntry.Flink = NULL;
    Process->ProcessListEntry.Blink = NULL;
}

/*
 * Signals a process. The object becomes signalled once, when the process has
 * no threads left, and stays that way. Answers the previous state.
 */
ULONG
NTAPI
KeSetProcess(
    _Inout_ struct _KPROCESS *Process,
    _In_ KPRIORITY Increment,
    _In_ BOOLEAN InWait)
{
    KIRQL OldIrql;
    LONG PreviousState;
    PKTHREAD Thread;

    ASSERT_PROCESS(Process);
    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    OldIrql = KiEnterDispatcher();
    KiAcquireDispatcherObject(&Process->Header);

    PreviousState = Process->Header.SignalState;
    Process->Header.SignalState = 1;

    if ((PreviousState == 0) && !IsListEmpty(&Process->Header.WaitListHead))
        KiWaitTest(Process, Increment);

    KiReleaseDispatcherObject(&Process->Header);

    if (!InWait)
    {
        KiExitDispatcher(OldIrql);
    }
    else
    {
        Thread = KeGetCurrentThread();
        KiSetThreadMiscFlag(Thread, KTHREAD_WAIT_NEXT_BIT);
        Thread->WaitIrql = OldIrql;
    }

    return (ULONG)PreviousState;
}

/*
 * Moves a process's base priority, and every one of its threads with it.
 * Answers the previous base priority.
 *
 * A quantum of zero leaves the quantum alone, which is how the priority can be
 * changed without disturbing how long each thread gets.
 */
KPRIORITY
NTAPI
KeSetPriorityAndQuantumProcess(
    _Inout_ PKPROCESS Process,
    _In_ KPRIORITY Priority,
    _In_ UCHAR Quantum)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    KPRIORITY OldBase;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;

    ASSERT_PROCESS(Process);
    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);
    ASSERT((Priority >= LOW_PRIORITY) && (Priority <= HIGH_PRIORITY));

    if (Priority == 0)
        Priority = 1;

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    OldBase = Process->BasePriority;

    if (Quantum != 0)
        Process->QuantumReset = (SCHAR)Quantum;

    if (OldBase == Priority)
    {
        KiReleaseProcessLock(&ProcessLock);
        return OldBase;
    }

    Process->BasePriority = (SCHAR)Priority;


    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);

        if (Quantum != 0)
            Thread->QuantumReset = (UCHAR)Quantum;

        KiAdjustThreadToProcessPriority(Thread, OldBase, Priority);
    }

    KiReleaseProcessLockFromSynchLevel(&ProcessLock);
    KiExitDispatcher(ProcessLock.OldIrql);

    return OldBase;
}

/*
 * Changes how long each of a process's threads gets at a time, without
 * touching their priorities.
 */
VOID
NTAPI
KeSetQuantumProcess(
    _Inout_ PKPROCESS Process,
    _In_ UCHAR Quantum)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;

    ASSERT_PROCESS(Process);
    ASSERT(Quantum != 0);

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    Process->QuantumReset = (SCHAR)Quantum;

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);
        Thread->QuantumReset = Quantum;
    }

    KiReleaseProcessLock(&ProcessLock);
}

USHORT
NTAPI
KeQueryPrimaryGroupProcess(
    _In_ PKPROCESS Process)
{
    return KiProcessPrimaryGroup(Process);
}

KAFFINITY
NTAPI
KeQueryGroupAffinityProcess(
    _In_ PKPROCESS Process,
    _In_ USHORT Group)
{
    return KiQueryGroupOfProcessorSet(KiProcessAffinity(Process), Group);
}

/*
 * Confines a process, and every thread it owns, to a set of processors.
 * Answers the previous set.
 */
KAFFINITY
NTAPI
KeSetAffinityProcess(
    _Inout_ PKPROCESS Process,
    _In_ KAFFINITY Affinity)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    KI_PROCESSOR_SET NewAffinity;
    KAFFINITY OldAffinity;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;
    USHORT Group;

    ASSERT_PROCESS(Process);

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    /* Windows documents a mask without a group as naming processors of the process's primary group */
    Group = KiProcessPrimaryGroup(Process);
    KiClearProcessorSet(NewAffinity);
    KiAssignGroupOfProcessorSet(NewAffinity, Group, Affinity);
    ASSERT(KiDoProcessorSetsIntersect(NewAffinity, KeActiveProcessors.Bitmap));

    OldAffinity = KiQueryGroupOfProcessorSet(KiProcessAffinity(Process), Group);
    KiCopyProcessorSet(KiProcessAffinity(Process), NewAffinity);

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);

        KiAcquireThreadLock(Thread);
        KiSetThreadPrimaryGroup(Thread, Group);
        KiSetUserAffinityThread(Thread, NewAffinity);
        KiReleaseThreadLock(Thread);
    }

    KiReleaseProcessLockFromSynchLevel(&ProcessLock);
    KiExitDispatcher(ProcessLock.OldIrql);

    return OldAffinity;
}

/*
 * Turns priority boosting off for a process and every thread it owns. Answers
 * the previous setting.
 */
BOOLEAN
NTAPI
KeSetDisableBoostProcess(
    _Inout_ PKPROCESS Process,
    _In_ BOOLEAN Disable)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    BOOLEAN Previous;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;

    ASSERT_PROCESS(Process);
    ASSERT((Disable == FALSE) || (Disable == TRUE));

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    Previous = (BOOLEAN)(Process->DisableBoost != 0);
    if (Disable)
        InterlockedOr(&Process->ProcessFlags, 1 << KPSF_DISABLE_BOOST_BIT);
    else
        InterlockedAnd(&Process->ProcessFlags, ~(1 << KPSF_DISABLE_BOOST_BIT));
    ASSERT((BOOLEAN)(Process->DisableBoost != 0) == Disable);

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);
        KeSetDisableBoostThread(Thread, Disable);
    }

    KiReleaseProcessLock(&ProcessLock);
    return Previous;
}

/*
 * Whether unaligned accesses made in this process are fixed up. Answers the
 * previous setting.
 */
BOOLEAN
NTAPI
KeSetAutoAlignmentProcess(
    _Inout_ PKPROCESS Process,
    _In_ BOOLEAN Enable)
{
    BOOLEAN Previous;

    ASSERT_PROCESS(Process);

    Previous = (BOOLEAN)(Process->AutoAlignment != 0);
    if (Enable)
        InterlockedOr(&Process->ProcessFlags, 1 << KPSF_AUTO_ALIGNMENT_BIT);
    else
        InterlockedAnd(&Process->ProcessFlags, ~(1 << KPSF_AUTO_ALIGNMENT_BIT));

    return Previous;
}

/*
 * Whether the stack bounds of this process's threads are checked on every
 * kernel entry. Answers the previous setting.
 */
BOOLEAN
NTAPI
KeSetCheckStackExtentsProcess(
    _Inout_ PKPROCESS Process,
    _In_ BOOLEAN Enable)
{
    BOOLEAN Previous;

    ASSERT_PROCESS(Process);

    Previous = (BOOLEAN)(Process->CheckStackExtents != 0);
    if (Enable)
        InterlockedOr(&Process->ProcessFlags, 1 << KPSF_CHECK_STACK_EXTENTS_BIT);
    else
        InterlockedAnd(&Process->ProcessFlags, ~(1 << KPSF_CHECK_STACK_EXTENTS_BIT));

    return Previous;
}

/*
 * How long a process has run, counted in clock ticks across all of its
 * threads. The threads that have already exited are counted in the process's
 * own totals, so the two have to be added.
 */
ULONG
NTAPI
KeQueryRuntimeProcess(
    _In_ PKPROCESS Process,
    _Out_ PULONG UserTime)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    PKTHREAD Thread;
    PLIST_ENTRY Entry;
    ULONG TotalKernel, TotalUser;

    ASSERT_PROCESS(Process);

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    TotalKernel = (ULONG)Process->KernelTime;
    TotalUser = (ULONG)Process->UserTime;

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);
        TotalKernel += Thread->KernelTime;
        TotalUser += Thread->UserTime;
    }

    KiReleaseProcessLock(&ProcessLock);

    *UserTime = TotalUser;
    return TotalKernel;
}

/*
 * The totals a caller reporting on a process needs: time in hundreds of
 * nanoseconds rather than ticks, and the input and output each of its threads
 * has done.
 */
VOID
NTAPI
KeQueryValuesProcess(
    _In_ PKPROCESS Process,
    _Out_ PPROCESS_VALUES Values)
{
    KLOCK_QUEUE_HANDLE ProcessLock;
    PEPROCESS EProcess = CONTAINING_RECORD(Process, EPROCESS, Pcb);
    PKTHREAD Thread;
    PLIST_ENTRY Entry;
    ULONG64 KernelTicks, UserTicks;

    ASSERT_PROCESS(Process);

    RtlZeroMemory(Values, sizeof(*Values));

    KiAcquireProcessLockRaiseToSynch(Process, &ProcessLock);

    KernelTicks = Process->KernelTime;
    UserTicks = Process->UserTime;

    for (Entry = Process->ThreadListHead.Flink;
         Entry != &Process->ThreadListHead;
         Entry = Entry->Flink)
    {
        Thread = CONTAINING_RECORD(Entry, KTHREAD, ThreadListEntry);

        KernelTicks += Thread->KernelTime;
        UserTicks += Thread->UserTime;
    }

    KiReleaseProcessLock(&ProcessLock);

    /*
     * The input and output totals are charged to the process rather than to
     * each thread, because only the process outlives the threads that did the
     * work and the caller is asking about the process.
     */
    Values->IoInfo.ReadOperationCount =
        (ULONGLONG)EProcess->ReadOperationCount.QuadPart;
    Values->IoInfo.WriteOperationCount =
        (ULONGLONG)EProcess->WriteOperationCount.QuadPart;
    Values->IoInfo.OtherOperationCount =
        (ULONGLONG)EProcess->OtherOperationCount.QuadPart;
    Values->IoInfo.ReadTransferCount =
        (ULONGLONG)EProcess->ReadTransferCount.QuadPart;
    Values->IoInfo.WriteTransferCount =
        (ULONGLONG)EProcess->WriteTransferCount.QuadPart;
    Values->IoInfo.OtherTransferCount =
        (ULONGLONG)EProcess->OtherTransferCount.QuadPart;

    Values->TotalKernelTime.QuadPart = KernelTicks * KeMaximumIncrement;
    Values->TotalUserTime.QuadPart = UserTicks * KeMaximumIncrement;
}

/* PUBLIC FUNCTIONS: ATTACHING *************************************************/

/*
 * Says whether this thread is running inside a process other than its own.
 * Code that touches user memory has to know, because the addresses it is
 * handed belong to whichever process is attached.
 */
BOOLEAN
NTAPI
KeIsAttachedProcess(VOID)
{
    return KeGetCurrentThread()->ApcStateIndex == AttachedApcEnvironment;
}

/*
 * Runs the calling thread in another process's address space, saving what it
 * needs to come back into a block the caller keeps. Nesting is allowed,
 * because each level has its own save block.
 */
VOID
NTAPI
KeStackAttachProcess(
    _Inout_ PKPROCESS Process,
    _Out_ PKAPC_STATE ApcState)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    PKTHREAD Thread = KeGetCurrentThread();

    ASSERT_PROCESS(Process);
    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    /*
     * Already there. The detach has to be told, or it would put back an
     * environment that was never taken away: the marker says so.
     */
    if (Process == Thread->ApcState.Process)
    {
        ApcState->Process = (PKPROCESS)1;
        KiReleaseApcLock(&ApcLock);
        return;
    }

    if (Thread->ApcStateIndex != OriginalApcEnvironment)
    {
        /* Already attached once: this level saves into the caller's block */
        KiAttachProcess(Thread, Process, &ApcLock, ApcState);
        return;
    }

    ApcState->Process = NULL;
    KiAttachProcess(Thread, Process, &ApcLock, &Thread->SavedApcState);
}

/*
 * Comes back from a stack attach. The environment the thread had is restored
 * from wherever the matching attach put it.
 */
VOID
NTAPI
KeUnstackDetachProcess(
    _In_ PKAPC_STATE ApcState)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    PKTHREAD Thread = KeGetCurrentThread();
    PKPROCESS Process;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    /* The attach found the thread already in that process and did nothing */
    if (ApcState->Process == (PKPROCESS)1)
        return;

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    /*
     * Anything queued against the attached environment belongs to a process
     * the thread is about to stop running in, so it can never be delivered.
     * Leaving it queued would strand it; saying so names the driver that did.
     */
    if (!IsListEmpty(&Thread->ApcState.ApcListHead[KernelMode]) ||
        !IsListEmpty(&Thread->ApcState.ApcListHead[UserMode]))
    {
        KeBugCheckEx(INVALID_PROCESS_DETACH_ATTEMPT,
                     (ULONG_PTR)Thread->ApcState.Process,
                     (ULONG_PTR)ApcState,
                     (ULONG_PTR)Thread->ApcStateIndex,
                     (ULONG_PTR)Thread);
    }

    Process = Thread->ApcState.Process;

    if (ApcState->Process == NULL)
    {
        /* The outermost level: the two environments trade back */
        Thread->ApcStatePointer[OriginalApcEnvironment] = &Thread->ApcState;
        Thread->ApcStatePointer[AttachedApcEnvironment] = &Thread->SavedApcState;
        Thread->ApcStateIndex = OriginalApcEnvironment;

        KiMoveApcState(&Thread->SavedApcState, &Thread->ApcState);

        InitializeListHead(&Thread->SavedApcState.ApcListHead[KernelMode]);
        InitializeListHead(&Thread->SavedApcState.ApcListHead[UserMode]);
        Thread->SavedApcState.Process = NULL;
        Thread->SavedApcState.KernelApcInProgress = FALSE;
        Thread->SavedApcState.KernelApcPending = FALSE;
        Thread->SavedApcState.UserApcPending = FALSE;
    }
    else
    {
        KiMoveApcState(ApcState, &Thread->ApcState);
    }

    /* What was held aside may be deliverable the moment it comes back */
    if (!IsListEmpty(&Thread->ApcState.ApcListHead[KernelMode]))
    {
        Thread->ApcState.KernelApcPending = TRUE;
        KiRequestApcInterrupt(TRUE, (UCHAR)Thread->NextProcessor);
    }

    InterlockedDecrement((PLONG)&Process->StackCount);

    KiReleaseApcLockFromSynchLevel(&ApcLock);

    KiSwapProcess(Thread->ApcState.Process, Process);

    KiExitDispatcher(ApcLock.OldIrql);
}

/*
 * The older form of attaching, which has nowhere to save a second level and so
 * refuses to nest.
 */
VOID
NTAPI
KeAttachProcess(
    _Inout_ PKPROCESS Process)
{
    KLOCK_QUEUE_HANDLE ApcLock;
    PKTHREAD Thread = KeGetCurrentThread();

    ASSERT_PROCESS(Process);
    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);

    KiAcquireApcLockRaiseToSynch(Thread, &ApcLock);

    if (Process == Thread->ApcState.Process)
    {
        KiReleaseApcLock(&ApcLock);
        return;
    }

    if (Thread->ApcStateIndex != OriginalApcEnvironment)
    {
        KiReleaseApcLock(&ApcLock);
        KeBugCheckEx(INVALID_PROCESS_ATTACH_ATTEMPT,
                     (ULONG_PTR)Process,
                     (ULONG_PTR)Thread->ApcState.Process,
                     (ULONG_PTR)Thread->ApcStateIndex,
                     (ULONG_PTR)Thread);
    }

    KiAttachProcess(Thread, Process, &ApcLock, &Thread->SavedApcState);
}

VOID
NTAPI
KeDetachProcess(VOID)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KAPC_STATE ApcState;

    if (Thread->ApcStateIndex == OriginalApcEnvironment)
        return;

    ApcState.Process = NULL;
    KeUnstackDetachProcess(&ApcState);
}

/* PUBLIC FUNCTIONS: SYSTEM SERVICE TABLES ************************************/

#define KI_COMPACT_SERVICE_TABLES 4

static PVOID volatile KiCompactServiceTables[KI_COMPACT_SERVICE_TABLES];

VOID
NTAPI
KiRecordCompactServiceTable(
    _In_ PVOID Table)
{
    PVOID Recorded;
    ULONG i;

    ASSERT(Table != NULL);

    for (i = 0; i < KI_COMPACT_SERVICE_TABLES; i++)
    {
        Recorded = InterlockedCompareExchangePointer((PVOID volatile *)&KiCompactServiceTables[i], Table, NULL);
        if (Recorded == NULL || Recorded == Table)
            return;
    }

    ASSERT(FALSE);
}

VOID
NTAPI
KeCompactServiceTable(
    _In_ PVOID ImageBase,
    _Inout_updates_(Limit) PULONG Table,
    _In_ ULONG Limit,
    _In_reads_(Limit) const UCHAR *Arguments)
{
    ULONG TableRva;
    ULONG i;

    ASSERT(ImageBase != NULL);
    ASSERT(Table != NULL);
    ASSERT(Arguments != NULL);
    ASSERT((PUCHAR)Table > (PUCHAR)ImageBase);

    TableRva = (ULONG)((PUCHAR)Table - (PUCHAR)ImageBase);

    for (i = 0; i < Limit; i++)
    {
        ASSERT((Arguments[i] % sizeof(ULONG)) == 0);
        ASSERT((Arguments[i] / sizeof(ULONG)) <= 0xF);
        Table[i] = ((Table[i] - TableRva) << 4) | ((ULONG)Arguments[i] / sizeof(ULONG));
    }

    KiRecordCompactServiceTable(Table);
}

BOOLEAN
NTAPI
KiIsCompactServiceTable(
    _In_opt_ const VOID *Base)
{
    ULONG i;

    if (Base == NULL)
        return FALSE;

    for (i = 0; i < KI_COMPACT_SERVICE_TABLES; i++)
    {
        if (ReadPointerAcquire((PVOID volatile *)&KiCompactServiceTables[i]) == Base)
            return TRUE;
    }

    return FALSE;
}

static
PKSERVICE_TABLE_DESCRIPTOR
KiServiceTableSlot(
    _In_ ULONG Index)
{
    /* The index past the window manager's names its filtered table */
    if (Index == WIN32K_SERVICE_INDEX + 1)
        return &KeServiceDescriptorTableFilter[WIN32K_SERVICE_INDEX];

    if (Index >= SSDT_MAX_ENTRIES)
        return NULL;

    return &KeServiceDescriptorTableShadow[Index];
}

/*
 * Publishes a system service table. Only the window manager's tables are ever
 * added this way, into the shadow descriptor and, one index further, into the
 * filtered one: a thread that has never made such a call keeps the smaller
 * table and cannot reach them at all.
 *
 * Answers FALSE where the slot is taken, which keeps a second caller from
 * replacing a live table under the threads using it.
 */
BOOLEAN
NTAPI
KeAddSystemServiceTable(
    _In_ PULONG_PTR Base,
    _In_opt_ PULONG Count,
    _In_ ULONG Limit,
    _In_ PUCHAR Number,
    _In_ ULONG Index)
{
    PKSERVICE_TABLE_DESCRIPTOR Table = KiServiceTableSlot(Index);

    if (Table == NULL)
        return FALSE;

    /* A table registered again must be the one already in the slot */
    if ((Table->Limit != 0) || (Table->Base != NULL))
    {
        return (BOOLEAN)((Table->Base == Base) &&
                         (Table->Count == Count) &&
                         (Table->Limit == Limit) &&
                         (Table->Number == Number));
    }

    Table->Base = Base;
    Table->Count = Count;
    Table->Limit = Limit;
    Table->Number = Number;

    return TRUE;
}

/*
 * Withdraws a table published above. A thread in the middle of one of its
 * services is not waited for, so the caller has to have stopped them itself.
 */
BOOLEAN
NTAPI
KeRemoveSystemServiceTable(
    _In_ ULONG Index)
{
    PKSERVICE_TABLE_DESCRIPTOR Table = KiServiceTableSlot(Index);

    if (Table == NULL)
        return FALSE;

    if (Table == &KeServiceDescriptorTableFilter[WIN32K_SERVICE_INDEX])
    {
        RtlZeroMemory(Table, sizeof(*Table));
        return TRUE;
    }

    KeServiceDescriptorTable[Index].Base = NULL;
    KeServiceDescriptorTable[Index].Count = NULL;
    KeServiceDescriptorTable[Index].Limit = 0;
    KeServiceDescriptorTable[Index].Number = NULL;

    KeServiceDescriptorTableShadow[Index].Base = NULL;
    KeServiceDescriptorTableShadow[Index].Count = NULL;
    KeServiceDescriptorTableShadow[Index].Limit = 0;
    KeServiceDescriptorTableShadow[Index].Number = NULL;

    return TRUE;
}

/*
 * The status a window manager service call is failed with when the calling
 * thread could not be converted to a GUI thread. A number past the end of the
 * window manager's table names no service at all.
 */
NTSTATUS
NTAPI
KiGetGuiServiceFailureStatus(
    _In_ ULONG ServiceNumber)
{
    PKSERVICE_TABLE_DESCRIPTOR Table = &KeServiceDescriptorTableShadow[WIN32K_SERVICE_INDEX];

    if (ServiceNumber >= Table->Limit || Table->Number == NULL)
        return STATUS_INVALID_SYSTEM_SERVICE;

    /* TODO: what a compact table's services answer when the thread cannot be converted is not known; every one fails as no service */
    if (KiIsCompactServiceTable(Table->Base))
        return STATUS_INVALID_SYSTEM_SERVICE;

    /* The window manager keeps each service's failure code after the argument sizes of all of them */
    switch (Table->Number[Table->Limit + ServiceNumber])
    {
        case SERVICE_FAILURE_ZERO:
            return 0;

        case SERVICE_FAILURE_MINUS_ONE:
            return (NTSTATUS)-1;

        default:
            return STATUS_INVALID_SYSTEM_SERVICE;
    }
}

/*
 * Widens the affinity of the processes that existed before the other
 * processors did. Until they all started, every one of them could only have
 * been told about processor zero.
 */
CODE_SEG("INIT")
VOID
NTAPI
KiExpandInitialProcessAffinities(VOID)
{
    PKPROCESS Process;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    OldIrql = KiEnterDispatcher();
    KiAcquireFlagLock(&KiProcessListLock);

    for (Entry = KiProcessListHead.Flink;
         Entry != &KiProcessListHead;
         Entry = Entry->Flink)
    {
        Process = CONTAINING_RECORD(Entry, KPROCESS, ProcessListEntry);
        KiCopyProcessorSet(KiProcessAffinity(Process), KeActiveProcessors.Bitmap);
    }

    KiReleaseFlagLock(&KiProcessListLock);
    KiExitDispatcher(OldIrql);
}

typedef struct _KI_FLUSH_WRITE_BUFFERS
{
    volatile LONG Pending;
    KDPC Dpc[ANYSIZE_ARRAY];
} KI_FLUSH_WRITE_BUFFERS, *PKI_FLUSH_WRITE_BUFFERS;

static
VOID
NTAPI
KiFlushWriteBuffersDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKI_FLUSH_WRITE_BUFFERS Flush = DeferredContext;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Flush->Pending > 0);

    KeFlushWriteBuffer();
    InterlockedDecrement(&Flush->Pending);
}

static
ULONG_PTR
NTAPI
KiFlushWriteBuffersIpi(
    _In_ ULONG_PTR Argument)
{
    UNREFERENCED_PARAMETER(Argument);
    KeFlushWriteBuffer();
    return 0;
}

VOID
NTAPI
KeFlushProcessWriteBuffers(VOID)
{
    PKPROCESS Process = KeGetCurrentThread()->ApcState.Process;
    PKI_FLUSH_WRITE_BUFFERS Flush;
    PROCESSOR_NUMBER Target;
    ULONG Capacity = KeProcessorCount;
    ULONG Current, Index, First = 0, Queued = 0;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Capacity != 0);

    Flush = ExAllocatePoolWithTag(NonPagedPoolNx,
                                  FIELD_OFFSET(KI_FLUSH_WRITE_BUFFERS, Dpc[Capacity]),
                                  'bwFK');
    if (Flush == NULL)
    {
        KeIpiGenericCall(KiFlushWriteBuffersIpi, 0);
        return;
    }
    Flush->Pending = 0;

    KeFlushWriteBuffer();
    OldIrql = KeRaiseIrqlToDpcLevel();
    Current = KeGetCurrentPrcb()->Number;
    while (KiFindProcessorInSet(KiProcessActiveProcessors(Process), First, &Index))
    {
        First = Index + 1;
        if (Index == Current)
            continue;
        ASSERT(Index < Capacity);
        if ((Index >= Capacity) || !NT_SUCCESS(KeGetProcessorNumberFromIndex(Index, &Target)))
            continue;

        KeInitializeDpc(&Flush->Dpc[Queued], KiFlushWriteBuffersDpc, Flush);
        KeSetImportanceDpc(&Flush->Dpc[Queued], HighImportance);
        if (!NT_SUCCESS(KeSetTargetProcessorDpcEx(&Flush->Dpc[Queued], &Target)))
        {
            ASSERT(FALSE);
            continue;
        }
        InterlockedIncrement(&Flush->Pending);
        if (!KeInsertQueueDpc(&Flush->Dpc[Queued], NULL, NULL))
        {
            ASSERT(FALSE);
            InterlockedDecrement(&Flush->Pending);
            continue;
        }
        Queued++;
    }
    KeLowerIrql(OldIrql);

    while (ReadNoFence(&Flush->Pending) != 0)
        YieldProcessor();
    KeFlushWriteBuffer();

    ASSERT(Queued <= Capacity);
    ExFreePoolWithTag(Flush, 'bwFK');
}

/* EOF */
