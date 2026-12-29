/*
 * PROJECT:         LiberNT kernel-mode tests
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Kernel-Mode Test Suite IPI and generic DPC call API
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static volatile LONG IpiCalls;
static volatile LONG64 IpiMask;

static
ULONG_PTR
NTAPI
IpiBroadcastWorker(
    _In_ ULONG_PTR Argument)
{
    PROCESSOR_NUMBER Processor;

    KeGetCurrentProcessorNumberEx(&Processor);
    ok_eq_ulongptr(Argument, (ULONG_PTR)0x1BADD00D);
    InterlockedIncrement(&IpiCalls);
    if (Processor.Group == 0)
        InterlockedOr64(&IpiMask, (LONG64)(1ULL << Processor.Number));
    return 0x77;
}

static
VOID
TestIpiGenericCall(VOID)
{
    ULONG_PTR Result;
    ULONG Round;
    ULONG Delivered = 0;
    LONG Total = (LONG)KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);

    for (Round = 0; Round < 4; Round++)
    {
        IpiCalls = 0;
        IpiMask = 0;
        Result = KeIpiGenericCall(IpiBroadcastWorker, (ULONG_PTR)0x1BADD00D);
        ok_eq_ulongptr(Result, (ULONG_PTR)0x77);
        ok_eq_long(IpiCalls, Total);
        ok_eq_ulonglong((ULONGLONG)IpiMask, (ULONGLONG)KeQueryActiveProcessors());
    }

    /* One send following another is the case the local APIC has to be let
     * finish, so run them with nothing in between. */
    for (Round = 0; Round < 256; Round++)
    {
        IpiCalls = 0;
        IpiMask = 0;
        Result = KeIpiGenericCall(IpiBroadcastWorker, (ULONG_PTR)0x1BADD00D);
        if (Result == (ULONG_PTR)0x77 &&
            IpiCalls == Total &&
            (ULONGLONG)IpiMask == (ULONGLONG)KeQueryActiveProcessors())
        {
            Delivered++;
        }
    }
    ok_eq_ulong(Delivered, 256ul);
}

typedef PKPRCB (NTAPI *PQUERY_PRCB)(ULONG);

START_TEST(KePrcbAddress)
{
    PQUERY_PRCB Query = (PQUERY_PRCB)KmtGetSystemRoutineAddress(L"KeQueryPrcbAddress");
    ULONG Count = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    ULONG Index;
    PROCESSOR_NUMBER Number;
    GROUP_AFFINITY Affinity = {0}, Previous;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (!ok(Query != NULL, "KeQueryPrcbAddress missing\n"))
        return;

    for (Index = 0; Index < Count; Index++)
    {
        Status = KeGetProcessorNumberFromIndex(Index, &Number);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            continue;

        Affinity.Group = Number.Group;
        Affinity.Mask = (KAFFINITY)1 << Number.Number;
        KeSetSystemGroupAffinityThread(&Affinity, &Previous);
        ok_eq_ulong(KeGetProcessorIndexFromNumber(&Number), Index);
        ok_eq_ulong(KeGetCurrentProcessorNumberEx(NULL), Index);
        ok_eq_pointer(Query(Index), KeGetCurrentPrcb());
        OldIrql = KeRaiseIrqlToDpcLevel();
        ok_eq_pointer(Query(KeGetProcessorIndexFromNumber(&Number)), KeGetCurrentPrcb());
        ok_irql(DISPATCH_LEVEL);
        KeLowerIrql(OldIrql);
        KeRevertToUserGroupAffinityThread(&Previous);
    }
    ok_eq_pointer(Query(Count), NULL);
    ok_eq_pointer(Query(Count + 1), NULL);
    Number.Group = KeQueryActiveGroupCount();
    Number.Number = 0;
    Number.Reserved = 0;
    ok_eq_ulong(KeGetProcessorIndexFromNumber(&Number), INVALID_PROCESSOR_INDEX);
    ok_irql(PASSIVE_LEVEL);
}

typedef struct _DPC_VISIT
{
    LONG Visits;
    PVOID Done;
    PVOID Sync;
    BOOLEAN First;
    BOOLEAN Second;
} DPC_VISIT;

typedef struct _DPC_CALL
{
    KEVENT Ready;
    PKEVENT Start;
    ULONG Count;
    LONG Arrived;
    KIRQL Level;
    DPC_VISIT *Visit;
} DPC_CALL;

static
VOID
NTAPI
CaptureCall(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Done,
    _In_opt_ PVOID Sync)
{
    DPC_CALL *Call = Context;
    ULONG Cpu = KeGetCurrentProcessorNumberEx(NULL);
    DPC_VISIT *Visit;
    BOOLEAN First, Second;

    ok_eq_pointer(Dpc, &KeGetCurrentPrcb()->CallDpc);
    ok_irql(DISPATCH_LEVEL);
    if (Dpc)
    {
        ok_eq_pointer(Dpc->DeferredRoutine, CaptureCall);
        ok_eq_pointer(Dpc->DeferredContext, Context);
    }
    ok(Done && Sync && Done != Sync, "Invalid generic call arguments\n");
    InterlockedIncrement(&Call->Arrived);
    First = KeSignalCallDpcSynchronize(Sync);
    ok_eq_long(InterlockedCompareExchange(&Call->Arrived, 0, 0), (LONG)Call->Count);
    Second = KeSignalCallDpcSynchronize(Sync);
    ok_irql(DISPATCH_LEVEL);
    if (ok(Cpu < Call->Count, "Unexpected processor %lu\n", Cpu))
    {
        Visit = &Call->Visit[Cpu];
        InterlockedIncrement(&Visit->Visits);
        Visit->Done = Done;
        Visit->Sync = Sync;
        Visit->First = First;
        Visit->Second = Second;
    }
    KeSignalCallDpcDone(Done);
}

static
VOID
NTAPI
CallFromThread(
    _In_ PVOID Context)
{
    DPC_CALL *Call = Context;
    KIRQL OldIrql, Returned;

    KeSetEvent(&Call->Ready, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(Call->Start, Executive, KernelMode, FALSE, NULL);
    KeRaiseIrql(Call->Level, &OldIrql);
    KeGenericCallDpc(CaptureCall, Call);
    Returned = KeGetCurrentIrql();
    KeLowerIrql(OldIrql);
    ok_eq_uint(Returned, Call->Level);
}

START_TEST(KeBroadcastDpc)
{
    DPC_CALL Calls[2] = {0};
    PKTHREAD Threads[2];
    ULONG Count = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    ULONG Index, Cpu, First, Second;
    KEVENT Start;
    DPC_VISIT *Visits, *Visit;

    Visits = ExAllocatePoolZero(NonPagedPool, 2 * Count * sizeof(*Visits), 'vDpK');
    if (!ok(Visits != NULL, "No storage for DPC results\n"))
        return;

    KeInitializeEvent(&Start, NotificationEvent, FALSE);
    for (Index = 0; Index < 2; Index++)
    {
        Calls[Index].Count = Count;
        Calls[Index].Visit = &Visits[Count * Index];
        Calls[Index].Level = Index ? APC_LEVEL : PASSIVE_LEVEL;
        Calls[Index].Start = &Start;
        KeInitializeEvent(&Calls[Index].Ready, NotificationEvent, FALSE);
        Threads[Index] = KmtStartThread(CallFromThread, &Calls[Index]);
        if (Threads[Index])
            KeWaitForSingleObject(&Calls[Index].Ready, Executive, KernelMode, FALSE, NULL);
    }

    KeSetEvent(&Start, IO_NO_INCREMENT, FALSE);
    for (Index = 0; Index < 2; Index++)
    {
        if (!Threads[Index])
            continue;
        KmtFinishThread(Threads[Index], NULL);
        First = Second = 0;
        for (Cpu = 0; Cpu < Count; Cpu++)
        {
            Visit = &Calls[Index].Visit[Cpu];
            ok_eq_long(Visit->Visits, 1);
            ok_eq_pointer(Visit->Done, Calls[Index].Visit[0].Done);
            ok_eq_pointer(Visit->Sync, Calls[Index].Visit[0].Sync);
            ok(Visit->First <= TRUE && Visit->Second <= TRUE, "Bad boolean on processor %lu\n", Cpu);
            First += Visit->First;
            Second += Visit->Second;
        }
        ok_eq_ulong(First, 1);
        ok_eq_ulong(Second, 1);
    }
    KeFlushQueuedDpcs();
    ExFreePoolWithTag(Visits, 'vDpK');
}

static volatile LONG *DpcVisits;
static ULONG DpcProcessorCount;
static volatile LONG DpcCalls;
static volatile LONG DpcSyncObserved;

static
VOID
NTAPI
GenericDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    ULONG Cpu = KeGetCurrentProcessorNumberEx(NULL);

    UNREFERENCED_PARAMETER(Dpc);
    ok(Cpu < DpcProcessorCount, "unexpected processor %lu\n", Cpu);
    if (Cpu < DpcProcessorCount)
        InterlockedIncrement(&DpcVisits[Cpu]);
    ok_eq_pointer(DeferredContext, (PVOID)(ULONG_PTR)0xD00DFEED);
    ok_eq_uint(KeGetCurrentIrql(), DISPATCH_LEVEL);

    InterlockedIncrement(&DpcCalls);
    if (KeSignalCallDpcSynchronize(SystemArgument2))
        InterlockedIncrement(&DpcSyncObserved);
    KeSignalCallDpcDone(SystemArgument1);
}

static
VOID
TestGenericCallDpc(VOID)
{
    ULONG Round;
    ULONG Reached = 0, Cpu;

    DpcProcessorCount = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    DpcVisits = ExAllocatePoolZero(NonPagedPool, DpcProcessorCount * sizeof(*DpcVisits), 'vDpK');
    if (skip(DpcVisits != NULL, "No memory\n")) return;

    DpcCalls = 0;
    DpcSyncObserved = 0;

    KeGenericCallDpc(GenericDpcRoutine, (PVOID)(ULONG_PTR)0xD00DFEED);

    ok_eq_long(DpcCalls, (LONG)DpcProcessorCount);
    ok_eq_long(DpcSyncObserved, 1L);

    KeFlushQueuedDpcs();

    /* A processor that stops ending its interrupts answers the first round
     * and no other, so run them back to back. */
    for (Round = 0; Round < 64; Round++)
    {
        DpcCalls = 0;
        DpcSyncObserved = 0;
        KeGenericCallDpc(GenericDpcRoutine, (PVOID)(ULONG_PTR)0xD00DFEED);
        if (DpcCalls == (LONG)DpcProcessorCount && DpcSyncObserved == 1L)
            Reached++;
        KeFlushQueuedDpcs();
    }
    ok_eq_ulong(Reached, 64ul);
    for (Cpu = 0; Cpu < DpcProcessorCount; Cpu++)
        ok_eq_long(DpcVisits[Cpu], (LONG)Round + 1);
    ExFreePoolWithTag((PVOID)DpcVisits, 'vDpK');
}

#define IDLE_LOCK_ROUNDS 8

static volatile LONG IdleLockDpcRuns;
static volatile LONG IdleLockCalls;

static
VOID
NTAPI
IdleLockDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    InterlockedIncrement(&IdleLockDpcRuns);
}

static
ULONG_PTR
NTAPI
IdleLockWorker(
    _In_ ULONG_PTR Argument)
{
    UNREFERENCED_PARAMETER(Argument);

    InterlockedIncrement(&IdleLockCalls);
    return 0;
}

/* Whoever holds a processor's lock can be interrupted by a call that waits for every processor, so that processor answers the call while it waits for its lock */
static
VOID
TestIpiReachesProcessorWaitingForItsLock(VOID)
{
    KAFFINITY Active = KeQueryActiveProcessors();
    KAFFINITY Self, Other, PreviousAffinity;
    LONG Total = (LONG)KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    ULONG OtherNumber = 0, Round, Spin, Idle = 0, Answered = 0;
    PKPRCB Prcb;
    KIRQL OldIrql;
    LONG Expected;
    KDPC Dpc;

    Self = Active & (0 - Active);
    Other = Active & ~Self;
    Other &= (0 - Other);
    if (!Other)
    {
        skip(FALSE, "Two processors are required to hold the lock of another one\n");
        return;
    }
    while (((KAFFINITY)1 << OtherNumber) != Other)
        OtherNumber++;

    PreviousAffinity = KeSetSystemAffinityThreadEx(Other);
    Prcb = KeGetCurrentPrcb();
    KeSetSystemAffinityThreadEx(Self);

    KeInitializeDpc(&Dpc, IdleLockDpcRoutine, NULL);
    KeSetTargetProcessorDpc(&Dpc, (CCHAR)OtherNumber);
    KeSetImportanceDpc(&Dpc, HighImportance);

    for (Round = 0; Round < IDLE_LOCK_ROUNDS; Round++)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

        while (InterlockedExchange((PLONG)&Prcb->PrcbLock, 1) != 0)
            YieldProcessor();

        /* The deferred routine sends a sleeping processor through its idle loop, which then meets the held lock; one already waiting for the lock cannot run it */
        Expected = IdleLockDpcRuns + 1;
        KeInsertQueueDpc(&Dpc, NULL, NULL);
        for (Spin = 0; (Spin < 200) && (IdleLockDpcRuns != Expected); Spin++)
            KeStallExecutionProcessor(10);
        KeStallExecutionProcessor(500);
        if (Prcb->CurrentThread == Prcb->IdleThread)
            Idle++;

        IdleLockCalls = 0;
        KeIpiGenericCall(IdleLockWorker, 0);
        if (IdleLockCalls == Total)
            Answered++;

        InterlockedAnd((PLONG)&Prcb->PrcbLock, 0);
        KeLowerIrql(OldIrql);
        KeRemoveQueueDpc(&Dpc);
    }

    KeRevertToUserAffinityThreadEx(PreviousAffinity);
    KeFlushQueuedDpcs();

    ok_eq_ulong(Answered, (ULONG)IDLE_LOCK_ROUNDS);
    if (!Idle)
        skip(FALSE, "Processor %lu was never idle while its lock was held\n", OtherNumber);
}

#define HANDLER_LOCK_ROUNDS 4

typedef BOOLEAN (NTAPI *PKMT_CONNECT_INTERRUPT)(PKINTERRUPT);
typedef BOOLEAN (NTAPI *PKMT_PEND_INTERRUPT)(ULONG);
typedef VOID (NTAPI *PKMT_INTERRUPT_STATE)(ULONG, PULONG, PULONG, PULONG, PULONG);

typedef struct _HANDLER_LOCK_CONTEXT
{
    KAFFINITY Initiator;
    volatile LONG Ready;
    volatile LONG Go;
    volatile LONG Done;
    volatile LONG Calls;
    volatile LONG Handled;
    volatile LONG HandledOn;
} HANDLER_LOCK_CONTEXT, *PHANDLER_LOCK_CONTEXT;

static HANDLER_LOCK_CONTEXT HandlerLockContext;

static
BOOLEAN
NTAPI
HandlerLockServiceRoutine(
    _In_ PKINTERRUPT Interrupt,
    _In_opt_ PVOID ServiceContext)
{
    PHANDLER_LOCK_CONTEXT Context = ServiceContext;

    UNREFERENCED_PARAMETER(Interrupt);

    InterlockedExchange(&Context->HandledOn, (LONG)KeGetCurrentProcessorNumberEx(NULL));
    InterlockedIncrement(&Context->Handled);
    return TRUE;
}

static
ULONG_PTR
NTAPI
HandlerLockWorker(
    _In_ ULONG_PTR Argument)
{
    PHANDLER_LOCK_CONTEXT Context = (PHANDLER_LOCK_CONTEXT)Argument;

    InterlockedIncrement(&Context->Calls);
    return 0;
}

static
VOID
NTAPI
HandlerLockInitiator(
    _In_ PVOID Parameter)
{
    PHANDLER_LOCK_CONTEXT Context = Parameter;
    KAFFINITY PreviousAffinity;
    LONG Round = 0, Go;

    PreviousAffinity = KeSetSystemAffinityThreadEx(Context->Initiator);
    InterlockedExchange(&Context->Ready, 1);

    for (;;)
    {
        while ((Go = Context->Go) == Round)
            YieldProcessor();
        if (Go < 0)
            break;

        Round = Go;
        KeIpiGenericCall(HandlerLockWorker, (ULONG_PTR)Context);
        InterlockedExchange(&Context->Done, Round);
    }

    KeRevertToUserAffinityThreadEx(PreviousAffinity);
}

static
BOOLEAN
HandlerLockWaitFor(
    _In_ volatile LONG *Value,
    _In_ LONG Expected)
{
    ULONG Spin;

    for (Spin = 0; (Spin < 10000) && (*Value != Expected); Spin++)
        KeStallExecutionProcessor(10);
    return *Value == Expected;
}

/* A call that waits for every processor reaches the holder of an interrupt's lock, so the processor whose handler waits for that lock answers it too */
static
VOID
TestIpiReachesHandlerWaitingForItsLock(VOID)
{
    PHANDLER_LOCK_CONTEXT Context = &HandlerLockContext;
    PKMT_CONNECT_INTERRUPT Connect, Disconnect;
    PKMT_INTERRUPT_STATE State;
    PKMT_PEND_INTERRUPT Pend;
    KAFFINITY Active = KeQueryActiveProcessors();
    KAFFINITY Target, Holder, Remaining, PreviousAffinity;
    LONG Total = (LONG)KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    ULONG Vector, Priority, Enable, Pending, InService, TargetNumber = 0, Good = 0;
    PKTHREAD Initiator = NULL;
    KINTERRUPT Interrupt;
    KIRQL OldIrql;
    LONG Round, Before, Calls;
    BOOLEAN Waited;

    Connect = (PKMT_CONNECT_INTERRUPT)KmtGetSystemRoutineAddress(L"KeConnectInterrupt");
    Disconnect = (PKMT_CONNECT_INTERRUPT)KmtGetSystemRoutineAddress(L"KeDisconnectInterrupt");
    Pend = (PKMT_PEND_INTERRUPT)KmtGetSystemRoutineAddress(L"HalArm64DbgPendInterrupt");
    State = (PKMT_INTERRUPT_STATE)KmtGetSystemRoutineAddress(L"HalArm64DbgGicState");
    if (!Connect || !Disconnect || !Pend || !State)
    {
        skip(FALSE, "No way to raise a device interrupt on demand\n");
        return;
    }
    if (Total < 3)
    {
        skip(FALSE, "Three processors are required: one holds the lock, one handles, one calls\n");
        return;
    }

    RtlZeroMemory(Context, sizeof(*Context));
    RtlZeroMemory(&Interrupt, sizeof(Interrupt));

    Target = Active & ~(Active & (0 - Active));
    Target &= (0 - Target);
    while (((KAFFINITY)1 << TargetNumber) != Target)
        TargetNumber++;

    PreviousAffinity = KeSetSystemAffinityThreadEx(Active & (0 - Active));

    for (Vector = 990; Vector >= 62; Vector -= 32)
    {
        State(Vector, &Priority, &Enable, &Pending, &InService);
        if (Enable != 0)
            continue;

        KeInitializeInterrupt(&Interrupt, HandlerLockServiceRoutine, Context, NULL, Vector,
                              DISPATCH_LEVEL + 1, DISPATCH_LEVEL + 1, Latched, FALSE, (CCHAR)TargetNumber, FALSE);
        if (!Connect(&Interrupt))
            continue;

        State(Vector, &Priority, &Enable, &Pending, &InService);
        if (Enable == 1)
            break;
        Disconnect(&Interrupt);
    }
    if (!Interrupt.Connected)
    {
        skip(FALSE, "No free interrupt line to test with\n");
        goto Cleanup;
    }

    /* Where the line is delivered is the interrupt controller's choice, so ask it once */
    ok_eq_bool(Pend(Vector), TRUE);
    if (!HandlerLockWaitFor(&Context->Handled, 1))
    {
        skip(FALSE, "Interrupt line %lu was not delivered\n", Vector);
        goto Cleanup;
    }

    Remaining = Active & ~((KAFFINITY)1 << Context->HandledOn);
    Holder = Remaining & (0 - Remaining);
    Remaining &= ~Holder;
    Context->Initiator = Remaining & (0 - Remaining);
    KeSetSystemAffinityThreadEx(Holder);

    Initiator = KmtStartThread(HandlerLockInitiator, Context);
    if (!Initiator || !HandlerLockWaitFor(&Context->Ready, 1))
    {
        ok(FALSE, "The calling thread did not start\n");
        goto Cleanup;
    }

    for (Round = 1; Round <= HANDLER_LOCK_ROUNDS; Round++)
    {
        OldIrql = KeAcquireInterruptSpinLock(&Interrupt);

        Before = Context->Handled;
        Pend(Vector);
        KeStallExecutionProcessor(500);
        Waited = (Context->Handled == Before);

        Context->Calls = 0;
        InterlockedExchange(&Context->Go, Round);
        while (Context->Done != Round)
            YieldProcessor();
        Calls = Context->Calls;

        KeReleaseInterruptSpinLock(&Interrupt, OldIrql);

        if (Waited && (Calls == Total) && HandlerLockWaitFor(&Context->Handled, Before + 1))
            Good++;
    }
    ok_eq_ulong(Good, (ULONG)HANDLER_LOCK_ROUNDS);

Cleanup:
    InterlockedExchange(&Context->Go, -1);
    if (Initiator)
        KmtFinishThread(Initiator, NULL);
    if (Interrupt.Connected)
        Disconnect(&Interrupt);
    KeRevertToUserAffinityThreadEx(PreviousAffinity);
}

START_TEST(KeIpiKM)
{
    TestIpiGenericCall();
    TestGenericCallDpc();
    TestIpiReachesProcessorWaitingForItsLock();
    TestIpiReachesHandlerWaitingForItsLock();
}
