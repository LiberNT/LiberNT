/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the kernel owns before any of it runs, and how it is started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "internal/napi.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

/* What the boot loader handed the kernel. It stays valid only until the
   initialisation that reads it is over. */
PLOADER_PARAMETER_BLOCK KeLoaderBlock;

/* What the processors in this system can do. Filled in by the architecture
   layer as each one starts, and read by everything that has an alternative. */
ULONG64 KeFeatureBits;

/* What the processors are, as the version reporting interfaces describe them. */
USHORT KeProcessorArchitecture;
USHORT KeProcessorLevel;
USHORT KeProcessorRevision;

/* The processor blocks, indexed by processor number. An entry is written once,
   by the processor it belongs to, before that processor is announced. */
PKPRCB KiProcessorBlock[KE_MAXIMUM_PROCESSORS];

/* The system's memory nodes. A system that reports no topology still has one,
   so that everything which places work by node has somewhere to place it. */
KNODE KiNode0;
PKNODE KeNodeBlock[KI_MAX_NUMA_NODES] = { &KiNode0 };
UCHAR KeNumberNodes = 1;
UCHAR KeProcessNodeSeed;

/* The first thread and process, built into the image because there is nothing
   to allocate them from until they are running. */
ETHREAD KiInitialThread;
static KI_THREAD_AFFINITY KiInitialThreadAffinity;
EPROCESS KiInitialProcess;

/*
 * The timer table lock. One word per group of buckets, so that two processors
 * arming timers whose due times fall in different parts of the table do not
 * contend for the same cache line. KiTimerTableLock is the first of them and
 * keeps the name the rest of the kernel knows.
 */
KSPIN_LOCK KiTimerTableLock;
static KSPIN_LOCK KiTimerTableLocks[LOCK_QUEUE_TIMER_TABLE_LOCKS - 1];

/* Serialises the reverse-stall barrier the broadcast paths use. */
KSPIN_LOCK KiReverseStallIpiLock;

/* How many system services the kernel's own table holds. */
ULONG KiServiceLimit = NUMBER_OF_SYSCALLS;

/*
 * Locks that belong to other components but have to exist before those
 * components initialise, because the paths that take them run first.
 */
KSPIN_LOCK MmPfnLock;
KSPIN_LOCK MmSystemSpaceLock;
KSPIN_LOCK MmNonPagedPoolLock;
KSPIN_LOCK NonPagedPoolLock;
KSPIN_LOCK CcBcbSpinLock;
KSPIN_LOCK CcMasterSpinLock;
KSPIN_LOCK CcVacbSpinLock;
KSPIN_LOCK CcWorkQueueSpinLock;
KSPIN_LOCK IopCancelSpinLock;
KSPIN_LOCK IopCompletionLock;
KSPIN_LOCK IopDatabaseLock;
extern KSPIN_LOCK IopVpbSpinLock;
KSPIN_LOCK NtfsStructLock;
KSPIN_LOCK AfdWorkQueueSpinLock;

/* PRIVATE FUNCTIONS **********************************************************/

typedef struct _KI_STACK_CALLOUT
{
    PEXPAND_STACK_CALLOUT Callout;
    PVOID Parameter;
    SIZE_T Size;
    NTSTATUS Status;
    BOOLEAN InterruptsEnabled;
} KI_STACK_CALLOUT, *PKI_STACK_CALLOUT;

/*
 * Entered on the new stack with interrupts off and the thread's limits already
 * naming that stack, and left the same way, so an interrupt never sees a stack
 * pointer outside the limits.
 */
VOID
FASTCALL
KiRunStackCallout(
    _In_ PVOID Context)
{
    PKI_STACK_CALLOUT Request = Context;
    PKTHREAD Thread = KeGetCurrentThread();

    ASSERT((ULONG_PTR)&Request >= Thread->StackLimit);
    ASSERT((ULONG_PTR)&Request < (ULONG_PTR)Thread->StackBase);

    KeRestoreInterrupts(Request->InterruptsEnabled);

    Request->Status = MmGrowKernelStackEx(&Request, (ULONG)Request->Size);
    if (NT_SUCCESS(Request->Status)) Request->Callout(Request->Parameter);

    (VOID)KeDisableInterrupts();
}

/*
 * Runs a callout on a stack of its own. Only the stack pointer moves: the
 * frames already on the thread's stack stay where they are, so whatever points
 * into them, such as an event or a status block a pending request names, stays
 * valid while the callout runs.
 */
static
NTSTATUS
KiCalloutOnNewStack(
    _In_ PEXPAND_STACK_CALLOUT Callout,
    _In_opt_ PVOID Parameter,
    _In_ SIZE_T Size,
    _In_ BOOLEAN Wait)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KI_STACK_CALLOUT Request;
    PKSTACK_CONTROL Control;
    ULONG_PTR OldStackLimit;
    PVOID OldStackBase;
    PVOID NewStack;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);
    ASSERT(Size <= MAXIMUM_EXPANSION_SIZE);
    ASSERT(!Wait || KeGetCurrentIrql() <= APC_LEVEL);

    if (Wait)
        NewStack = MmCreateKernelStack(TRUE, (UCHAR)Thread->IdealProcessor);
    else
        NewStack = MmCreateKernelStackNoWait(TRUE, (UCHAR)Thread->IdealProcessor);
    if (NewStack == NULL) return STATUS_NO_MEMORY;

    Request.Callout = Callout;
    Request.Parameter = Parameter;
    Request.Size = Size;
    Request.Status = STATUS_SUCCESS;

    OldStackBase = Thread->StackBase;
    OldStackLimit = Thread->StackLimit;

    /* The stack left behind, and whether a callout gave it too, is recorded on the new one, so a thread that ends there can free them all */
    Control = (PKSTACK_CONTROL)NewStack - 1;
    RtlZeroMemory(Control, sizeof(*Control));
    Control->StackBase = (ULONG_PTR)NewStack;
    Control->ActualLimit = (ULONG_PTR)NewStack - KERNEL_LARGE_STACK_SIZE;
    if (Thread->CalloutActive) Control->ActualLimit |= KSTACK_ACTUAL_LIMIT_EXPANDED;
    Control->Previous.StackBase = (ULONG_PTR)OldStackBase;
    Control->Previous.StackLimit = OldStackLimit;
    Control->Previous.InitialStack = (ULONG_PTR)Thread->InitialStack;

    Request.InterruptsEnabled = KeDisableInterrupts();
    Thread->StackBase = NewStack;
    Thread->StackLimit = (ULONG_PTR)NewStack - KERNEL_LARGE_STACK_COMMIT;
    Thread->CalloutActive = TRUE;

    KiCallOnKernelStack(&Request, Control);

    /* FIXME: an exception the callout does not handle cannot unwind past this frame to the old stack */
    ASSERT(Thread->StackBase == NewStack);
    Thread->StackBase = OldStackBase;
    Thread->StackLimit = OldStackLimit;
    Thread->CalloutActive = (Control->ActualLimit & KSTACK_ACTUAL_LIMIT_EXPANDED) ? TRUE : FALSE;
    KeRestoreInterrupts(Request.InterruptsEnabled);

    MmDeleteKernelStack(NewStack, TRUE);
    return Request.Status;
}

/*
 * A thread that ended on a stack a callout gave it leaves that stack, and any
 * it was given before it, to be freed here; the thread's own stack is then the
 * one it names.
 */
VOID
NTAPI
KiDeleteCalloutStacks(
    _Inout_ PKTHREAD Thread)
{
    while (Thread->CalloutActive)
    {
        PKSTACK_CONTROL Control = (PKSTACK_CONTROL)Thread->StackBase - 1;
        PVOID PreviousBase = (PVOID)Control->Previous.StackBase;
        ULONG_PTR PreviousLimit = Control->Previous.StackLimit;
        BOOLEAN PreviousExpanded = (Control->ActualLimit & KSTACK_ACTUAL_LIMIT_EXPANDED) ? TRUE : FALSE;

        MmDeleteKernelStack(Thread->StackBase, TRUE);
        Thread->StackBase = PreviousBase;
        Thread->StackLimit = PreviousLimit;
        Thread->CalloutActive = PreviousExpanded;
    }
}

/* The system calls a callback makes need a stack's worth below the callout frame */
#define KI_USER_CALLOUT_STACK (KERNEL_STACK_SIZE + PAGE_SIZE)
C_ASSERT(KI_USER_CALLOUT_STACK <= MAXIMUM_EXPANSION_SIZE);

typedef struct _KI_USER_CALLOUT
{
    PKTRAP_FRAME Frame;
    PVOID *Result;
    PULONG ResultLength;
    NTSTATUS Status;
} KI_USER_CALLOUT, *PKI_USER_CALLOUT;

static
VOID
NTAPI
KiUserCalloutOnStack(
    _In_opt_ PVOID Parameter)
{
    PKI_USER_CALLOUT Callout = Parameter;

    Callout->Status = KiArchCallUserMode(Callout->Frame, Callout->Result, Callout->ResultLength);
}

/*
 * Callbacks nest as deep as the count allows, not as deep as one stack goes:
 * once the thread's stack cannot give a callout the room it needs, the callout
 * goes on with a stack of its own, which is freed when the callback returns.
 */
NTSTATUS
NTAPI
KiCallUserModeWithStack(
    _In_opt_ PKTRAP_FRAME Frame,
    _Out_ PVOID *Result,
    _Out_ PULONG ResultLength)
{
    KI_USER_CALLOUT Callout;
    NTSTATUS Status;

    if (NT_SUCCESS(MmGrowKernelStackEx(&Callout, KI_USER_CALLOUT_STACK)))
        return KiArchCallUserMode(Frame, Result, ResultLength);

    Callout.Frame = Frame;
    Callout.Result = Result;
    Callout.ResultLength = ResultLength;
    Callout.Status = STATUS_STACK_OVERFLOW;
    Status = KeExpandKernelStackAndCalloutEx(KiUserCalloutOnStack,
                                             &Callout,
                                             KI_USER_CALLOUT_STACK,
                                             TRUE,
                                             NULL);

    return NT_SUCCESS(Status) ? Callout.Status : Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Works out a multiplier and a shift that stand in for a division by Divisor,
 * so that the clock path can turn a time into a tick index without dividing.
 *
 * The answer satisfies
 *     x / Divisor == UnsignedMultiplyHigh(x, Reciprocal) >> Shift
 * for the magnitudes the clock produces. It is found by long division of one
 * by the divisor: the leading zeroes of the quotient are counted into the
 * shift instead of being stored, so all sixty-four bits kept are significant.
 */
CODE_SEG("INIT")
LARGE_INTEGER
NTAPI
KiComputeReciprocal(
    _In_ LONG Divisor,
    _Out_ PUCHAR Shift)
{
    LARGE_INTEGER Reciprocal;
    ULONG64 Fraction = 0;
    ULONG64 Remainder = 1;
    ULONG64 Value;
    ULONG BitCount = 0;
    UCHAR ShiftCount = 0;

    ASSERT(Divisor > 0);
    Value = (ULONG64)(ULONG)Divisor;

    while (BitCount < 64)
    {
        Remainder <<= 1;

        if (Remainder >= Value)
        {
            Remainder -= Value;
            Fraction = (Fraction << 1) | 1;
            BitCount++;
        }
        else if (Fraction != 0)
        {
            Fraction <<= 1;
            BitCount++;
        }
        else
        {
            /* The quotient has not started yet; this is a shift, not a bit */
            ShiftCount++;
        }

        if (Remainder == 0)
        {
            /* The division came out exactly: the rest of the word is zeroes */
            Fraction <<= (64 - BitCount);
            break;
        }
    }

    Reciprocal.QuadPart = (LONGLONG)Fraction;
    *Shift = ShiftCount;

    return Reciprocal;
}

/*
 * Prepares one processor's own locks and queues. Each queued lock the system
 * has is represented on every processor by a node of its own, which is what
 * lets a waiter spin on a word nobody else is writing, and the processor's
 * scheduling queues start out empty.
 */
CODE_SEG("INIT")
/*
 * The clock ticks a watchdog limit of so many seconds comes to. The clock may
 * not be running yet, in which case the default period is what it will be.
 */
static
ULONG
KiWatchdogTicks(
    _In_ ULONG Seconds)
{
    ULONG Increment = (KeMaximumIncrement != 0) ? KeMaximumIncrement
                                                : KeTimeIncrement;

    if (Increment == 0) return 0;

    return (ULONG)(((ULONGLONG)Seconds * 10 * 1000 * 1000) / Increment);
}

/* The lock words that exist once for the whole system, by owner. */
static PKSPIN_LOCK const KiGlobalSpinLocks[] =
{
    /* Kernel */
    &KiReverseStallIpiLock, &KiTimerTableLock,
    /* Memory manager and pool */
    &MmNonPagedPoolLock, &MmPfnLock, &MmSystemSpaceLock, &NonPagedPoolLock,
    /* I/O manager and the drivers that keep their lock here */
    &AfdWorkQueueSpinLock, &IopCancelSpinLock, &IopCompletionLock, &IopDatabaseLock, &NtfsStructLock,
    /* Cache manager */
    &CcMasterSpinLock, &CcVacbSpinLock, &CcBcbSpinLock, &CcWorkQueueSpinLock,
};

CODE_SEG("INIT")
VOID
NTAPI
KiInitSpinLocks(
    _Inout_ PKPRCB Prcb,
    _In_ CCHAR Number)
{
    ULONG Index;

    for (Index = 0; Index < LockQueueMaximumLock; Index++)
    {
        Prcb->LockQueue[Index].Next = NULL;
        Prcb->LockQueue[Index].Lock = NULL;
    }

    /*
     * Processor zero owns the lock words themselves; every other processor's
     * nodes point at the same words. A node whose lock word is this
     * processor's own would be a lock nobody else could ever contend for.
     */
    if (Number == 0)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(KiGlobalSpinLocks); Index++)
            KeInitializeSpinLock(KiGlobalSpinLocks[Index]);
        for (Index = 0; Index < RTL_NUMBER_OF(KiTimerTableLocks); Index++)
            KeInitializeSpinLock(&KiTimerTableLocks[Index]);
    }

    Prcb->LockQueue[LockQueuePfnLock].Lock = &MmPfnLock;
    Prcb->LockQueue[LockQueueSystemSpaceLock].Lock = &MmSystemSpaceLock;
    Prcb->LockQueue[LockQueueNonPagedPoolLock].Lock = &NonPagedPoolLock;
    Prcb->LockQueue[LockQueueMmNonPagedPoolLock].Lock = &MmNonPagedPoolLock;
    Prcb->LockQueue[LockQueueBcbLock].Lock = &CcBcbSpinLock;
    Prcb->LockQueue[LockQueueMasterLock].Lock = &CcMasterSpinLock;
    Prcb->LockQueue[LockQueueVacbLock].Lock = &CcVacbSpinLock;
    Prcb->LockQueue[LockQueueWorkQueueLock].Lock = &CcWorkQueueSpinLock;
    Prcb->LockQueue[LockQueueIoCancelLock].Lock = &IopCancelSpinLock;
    Prcb->LockQueue[LockQueueIoCompletionLock].Lock = &IopCompletionLock;
    Prcb->LockQueue[LockQueueIoDatabaseLock].Lock = &IopDatabaseLock;
    Prcb->LockQueue[LockQueueIoVpbLock].Lock = &IopVpbSpinLock;
    Prcb->LockQueue[LockQueueNtfsStructLock].Lock = &NtfsStructLock;
    Prcb->LockQueue[LockQueueAfdWorkQueueLock].Lock = &AfdWorkQueueSpinLock;
    Prcb->LockQueue[LockQueueExpansionLock].Lock = &KiReverseStallIpiLock;

    /*
     * The timer table is covered by a group of locks rather than one, so that
     * two processors touching different parts of the table do not contend.
     * Which lock covers which buckets is decided by the table index, in
     * KiAcquireTimerLock.
     */
    KiPrcbTimerTableLockQueue(Prcb, 0)->Lock = &KiTimerTableLock;
    for (Index = 1; Index < LOCK_QUEUE_TIMER_TABLE_LOCKS; Index++)
    {
        KiPrcbTimerTableLockQueue(Prcb, Index)->Lock =
            &KiTimerTableLocks[Index - 1];
    }

    /*
     * The queues this processor schedules from: one list per priority, the
     * summary that says which of them hold anything, and the list a thread
     * waits on when it is this processor's turn to run it.
     */
    InitializeListHead(&Prcb->WaitListHead);
    Prcb->DeferredReadyListHead.Next = NULL;
    Prcb->ReadySummary = 0;
    Prcb->QueueIndex = 1;

    for (Index = 0; Index < RTL_NUMBER_OF(Prcb->DispatcherReadyListHead); Index++)
    {
        InitializeListHead(&Prcb->DispatcherReadyListHead[Index]);
    }

    /* The deferred procedure call queues this processor will own */
    for (Index = 0; Index < 2; Index++)
    {
        Prcb->DpcData[Index].DpcList.ListHead.Next = NULL;
        Prcb->DpcData[Index].DpcList.LastEntry =
            &Prcb->DpcData[Index].DpcList.ListHead;
        Prcb->DpcData[Index].DpcLock = 0;
        Prcb->DpcData[Index].DpcQueueDepth = 0;
        Prcb->DpcData[Index].DpcCount = 0;
        Prcb->DpcData[Index].ActiveDpc = NULL;
    }

    Prcb->MaximumDpcQueueDepth = (LONG)KiMaximumDpcQueueDepth;
    Prcb->MinimumDpcRate = KiMinimumDpcRate;
    Prcb->AdjustDpcThreshold = KiAdjustDpcThreshold;

    /*
     * The watchdog limits, counted in clock ticks of whatever length the
     * platform's clock runs at. One routine is given the shorter limit and a
     * whole pass the longer one: a pass made of many short routines is not
     * stuck, but one that never ends is.
     */
    KiPrcbDpcTimeLimit(Prcb) = KiWatchdogTicks(KiDPCTimeoutSeconds);
    KiPrcbDpcWatchdogPeriod(Prcb) = (LONG)KiWatchdogTicks(KiDPCWatchdogSeconds);
    KiPrcbDpcTimeCount(Prcb) = 0;
    KiPrcbDpcWatchdogCount(Prcb) = 0;
    Prcb->DpcRequestRate = 0;
    Prcb->DpcLastCount = 0;
    KiClearDpcInterruptRequested(Prcb);
    KiClearDpcThreadState(Prcb);
    Prcb->DpcRoutineActive = FALSE;
    Prcb->ThreadDpcEnable = FALSE;

    KeInitializeEvent(&Prcb->DpcGate, SynchronizationEvent, FALSE);
}

static PLIST_ENTRY const KiEarlyLists[] =
{
    &KiProcessListHead, &KiProcessInSwapListHead, &KiProcessOutSwapListHead, &KiStackInSwapListHead,
    &KiProfileListHead, &KiProfileSourceListHead,
    &KeBugcheckReasonCallbackListHead, &KeBugcheckCallbackListHead,
};

/*
 * Prepares the data the dispatcher owns in common. Every list here is one that
 * something inserts into before the component that owns it has initialised,
 * which is why they belong to the kernel's own startup and not to theirs.
 *
 * Idempotent on purpose: an architecture whose startup has already done part
 * of this calls it anyway rather than keeping two lists of what is left.
 */
CODE_SEG("INIT")
VOID
NTAPI
KiInitSystem(VOID)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(KiEarlyLists); Index++)
        InitializeListHead(KiEarlyLists[Index]);

    KeInitializeSpinLock(&KiProfileLock);
    KeInitializeSpinLock(&BugCheckCallbackLock);
    KeInitializeEvent(&KiSwapEvent, SynchronizationEvent, FALSE);

    ExInitializeFastMutex(&KiGenericCallDpcMutex);

    for (Index = 0; Index < TIMER_TABLE_SIZE; Index++)
    {
        InitializeListHead(&KiTimerTableListHead[Index].Entry);
        KiTimerTableListHead[Index].Time.HighPart = 0xFFFFFFFF;
        KiTimerTableListHead[Index].Time.LowPart = 0;
    }

    KeInitializeDpc(&KiTimerExpireDpc, KiTimerExpiration, NULL);
    KiSetTargetProcessorDpc(&KiTimerExpireDpc, 0);

    KiArchPrepareServiceTable(MainSSDT, MainSSPT, KiServiceLimit);
    KeServiceDescriptorTable[0].Base = MainSSDT;
    KeServiceDescriptorTable[0].Count = NULL;
    KeServiceDescriptorTable[0].Limit = KiServiceLimit;
    KeServiceDescriptorTable[0].Number = MainSSPT;
    KeServiceDescriptorTableShadow[0] = KeServiceDescriptorTable[0];
    KeServiceDescriptorTableFilter[0] = KeServiceDescriptorTable[0];
}

/*
 * The kernel's share of the second phase of startup, reached once there is a
 * working executive to build on. What is left by then is the work that needs
 * threads, which is why it could not be done earlier.
 */
CODE_SEG("INIT")
BOOLEAN
NTAPI
KeInitSystem(VOID)
{
    KiInitMachineDependent();

    /* Threaded deferred calls need a thread per processor to run on */
    KiStartDpcThreads();

    KiCaptureProcessorTopology();

    return TRUE;
}

/*
 * Runs a callout with at least Size bytes of stack available to it. Where the
 * thread's own stack already has that much left, the callout is simply called:
 * moving to another stack would cost more than it saved.
 */
#define KI_CALLOUT_STACK_SIGNATURE 'katS'
#define TAG_CALLOUT_STACK          'cSeK'
#define KI_CALLOUT_STACK_NORMAL    0
#define KI_CALLOUT_STACK_LARGE     1
#define KI_CALLOUT_STACK_SINGLE    2

typedef struct _KI_CALLOUT_STACK
{
    ULONG Signature;
    BOOLEAN LargeStack;
    UCHAR StackCount;
    UCHAR Spare;
    BOOLEAN Single;
} KI_CALLOUT_STACK, *PKI_CALLOUT_STACK;

NTSTATUS
NTAPI
KeExpandKernelStackAndCalloutEx(
    _In_ PEXPAND_STACK_CALLOUT Callout,
    _In_opt_ PVOID Parameter,
    _In_ SIZE_T Size,
    _In_ BOOLEAN Wait,
    _In_opt_ PVOID Context)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PKI_CALLOUT_STACK CalloutStack = Context;
    ULONG_PTR Available;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);

    if (Size > MAXIMUM_EXPANSION_SIZE)
        return STATUS_INVALID_PARAMETER_3;

    if (Wait && KeGetCurrentIrql() > APC_LEVEL)
        return STATUS_INVALID_PARAMETER_4;

    if (CalloutStack != NULL)
    {
        ASSERT(CalloutStack->Signature == KI_CALLOUT_STACK_SIGNATURE);
        if (CalloutStack->Single)
            return STATUS_INVALID_PARAMETER_5;
    }

    /*
     * How much of this thread's stack is still below it. The current frame
     * address stands for the stack pointer closely enough: what matters is
     * whether the callout's own needs fit under it.
     */
    Available = (ULONG_PTR)&Available - Thread->StackLimit;
    if (Available >= Size)
    {
        Callout(Parameter);
        return STATUS_SUCCESS;
    }

    return KiCalloutOnNewStack(Callout, Parameter, Size, Wait);
}

NTSTATUS
NTAPI
KeAllocateCalloutStackEx(
    _In_ ULONG Type,
    _In_ UCHAR RecursionDepth,
    _Reserved_ PVOID Reserved,
    _Outptr_ PVOID *StackContext)
{
    PKI_CALLOUT_STACK Stack;
    BOOLEAN LargeStack = FALSE, Single = FALSE;

    switch (Type)
    {
        case KI_CALLOUT_STACK_NORMAL:
            break;
        case KI_CALLOUT_STACK_LARGE:
            LargeStack = TRUE;
            break;
        case KI_CALLOUT_STACK_SINGLE:
            if (RecursionDepth != 1)
                return STATUS_INVALID_PARAMETER_2;
            Single = TRUE;
            break;
        default:
            return STATUS_INVALID_PARAMETER_1;
    }
    if (RecursionDepth == 0)
        return STATUS_INVALID_PARAMETER_2;
    if (Reserved != NULL)
        return STATUS_INVALID_PARAMETER_3;

    Stack = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Stack), TAG_CALLOUT_STACK);
    if (Stack == NULL)
        return STATUS_NO_MEMORY;

    /* FIXME: no kernel stack is reserved; KeExpandKernelStackAndCalloutEx creates one when the callout needs it */
    Stack->Signature = KI_CALLOUT_STACK_SIGNATURE;
    Stack->LargeStack = LargeStack;
    Stack->StackCount = RecursionDepth;
    Stack->Spare = 0;
    Stack->Single = Single;
    *StackContext = Stack;
    return STATUS_SUCCESS;
}

PVOID
NTAPI
KeAllocateCalloutStack(
    _In_ BOOLEAN LargeStack)
{
    PVOID StackContext = NULL;

    if (!NT_SUCCESS(KeAllocateCalloutStackEx(LargeStack ? KI_CALLOUT_STACK_LARGE : KI_CALLOUT_STACK_NORMAL,
                                             1,
                                             NULL,
                                             &StackContext)))
    {
        return NULL;
    }
    return StackContext;
}

VOID
NTAPI
KeFreeCalloutStack(
    _In_ PVOID Context)
{
    PKI_CALLOUT_STACK Stack = Context;

    ASSERT(Stack != NULL);
    ASSERT(Stack->Signature == KI_CALLOUT_STACK_SIGNATURE);
    ExFreePoolWithTag(Stack, TAG_CALLOUT_STACK);
}

NTSTATUS
NTAPI
KeExpandKernelStackAndCallout(
    _In_ PEXPAND_STACK_CALLOUT Callout,
    _In_opt_ PVOID Parameter,
    _In_ SIZE_T Size)
{
    return KeExpandKernelStackAndCalloutEx(Callout,
                                           Parameter,
                                           Size,
                                           TRUE,
                                           NULL);
}

VOID
NTAPI
KiInitializeStartupThread(
    _In_ PKPRCB Prcb,
    _Out_ PKTHREAD Thread,
    _Inout_ PKPROCESS Process,
    _In_ PVOID Stack,
    _In_opt_ PKSYSTEM_ROUTINE SystemRoutine,
    _In_opt_ PKSTART_ROUTINE StartRoutine)
{
    PETHREAD EThread = CONTAINING_RECORD(Thread, ETHREAD, Tcb);

    ASSERT(Prcb == KeGetCurrentPrcb());
    ASSERT(Stack != NULL);

    /* Where the affinity is kept beside the thread, a processor's startup thread carries it right after its ETHREAD */
    KiAttachThreadAffinity(Thread,
                           (EThread == &KiInitialThread) ? &KiInitialThreadAffinity
                                                         : (PKI_THREAD_AFFINITY)(EThread + 1));

    KeInitializeThread(Process, Thread, SystemRoutine, StartRoutine, NULL, NULL, NULL, Stack);

    /* The thread runs already, on this processor and nowhere else */
    Thread->State = Running;
    Thread->IdealProcessor = Prcb->Number;
    Thread->NextProcessor = Prcb->Number;
    Thread->Priority = HIGH_PRIORITY;
    if (KI_THREAD_HANDOFF_USES_RUNNING)
        Thread->Running = TRUE;
    KiClearProcessorSet(KiThreadAffinity(Thread));
    KiAddProcessorToSet(KiThreadAffinity(Thread), Prcb->Number);
    Thread->WaitIrql = DISPATCH_LEVEL;
    KiInterlockedAddProcessorToSet(KiProcessActiveProcessors(Process), Prcb->Number);
}

/* EOF */
