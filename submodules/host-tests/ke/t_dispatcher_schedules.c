/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Run the kernel's wait, signal and timer code in every order a few processors can take its locks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ucontext.h>
#include <hostyield.h>
#include <ntoskrnl.h>

static VOID LowerIrql(KIRQL NewIrql);
#undef KeLowerIrql
#define KeLowerIrql(NewIrql) LowerIrql(NewIrql)
#include "ntos/ke/dispatch.c"
#include "ntos/ke/waitobj.c"
#include "ntos/ke/syncobj.c"
#include "ntos/ke/ktimer.c"
#include "ntos/ke/smpreport.h"
#include <hostrt.h>
#undef KiYieldDelayExecution
#undef KeQuerySystemTimePrecise
#undef KiClockTimerInserted

/*
 * Each processor is a coroutine that gives way before every operation on a lock and every time it lowers its IRQL.
 * A run follows one list of choices; the next run changes the last choice that still has another answer, until every
 * order with at most the given number of preemptions has been taken. A processor that spins or blocks always gives way.
 */
#define CPUS 4
#define IDLE_CPU (CPUS - 1)
#define MAX_CHOICES 4096
#define MAX_FREE_SPINS 2
#define STACK_SIZE (128 * 1024)

typedef struct
{
    KIPCR Pcr;
    KTHREAD Thread;
    ucontext_t Context;
    VOID (*Body)(VOID);
    KIRQL Irql;
    BOOLEAN Done;
    BOOLEAN Spinning;
    BOOLEAN Parked;
    ULONG Spins;
    ULONG LastRun;
    NTSTATUS Status;
    ULONG Returned;
} CPU;

typedef struct
{
    PCSTR Name;
    ULONG Preemptions;
    VOID (*Setup)(VOID);
    VOID (*Body[CPUS - 1])(VOID);
    VOID (*Idle)(VOID);
    VOID (*Check)(VOID);
    VOID (*Apc)(VOID);
} SCENARIO;

static CPU Cpus[CPUS];
static UCHAR Stacks[CPUS][STACK_SIZE] __attribute__((aligned(64)));
static ucontext_t Main, Recover;
static const SCENARIO *Scenario;
static ULONG Current;
static BOOLEAN Exploring, Progress, ApcRan;
static volatile BOOLEAN Broke;
static UCHAR Path[MAX_CHOICES], Options[MAX_CHOICES];
static ULONG PathLength, Step, Stalls;
static ULONG64 Now;

/* The kernel data these files read lives in other files */
BOOLEAN SmpDbgEnabled = TRUE;
ULONG KeMaximumIncrement = 156250, KeTimeIncrement = 156250;
volatile ULONG KiTickPhase;
volatile KSYSTEM_TIME KeTickCount;
volatile LONG EtwpKernelLoggerId;
static KSPIN_LOCK TimerLocks[LOCK_QUEUE_TIMER_TABLE_LOCKS];
#ifdef _M_ARM64
VOID NTAPI KiArm64ClockTimerInserted(ULONGLONG DueTime) { }
#endif

static __attribute__((noreturn)) VOID Broken(PCSTR What)
{
    ULONG Index;

    printf("%s: %s, processor %u, choices", Scenario->Name, What, Current);
    for (Index = 0; Index < Step && Index < 200; Index++)
        if (Path[Index])
            printf(" %u:%u", Index, Path[Index]);
    printf("\n");
    for (Index = 0; Index < CPUS; Index++)
        printf("  processor %u: %s, thread state %u, wait register %u, IRQL %u\n", Index,
               Cpus[Index].Done ? "done" : Cpus[Index].Parked ? "blocked" : "running", Cpus[Index].Thread.State,
               Cpus[Index].Thread.WaitRegister.State, Cpus[Index].Irql);
    HOST_CHECK(!"the scenario holds in every order");
    Broke = TRUE;
    setcontext(&Recover);
    __builtin_unreachable();
}

#define CHECK(Condition) do { BOOLEAN Holds = (Condition) != 0; if (!Holds) Broken(#Condition); HOST_CHECK(Holds); } while (0)

VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    printf("%s:%u: ", (PCSTR)FileName, LineNumber);
    Broken(FailedAssertion);
}

ULONG DbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vprintf(Format, Arguments);
    va_end(Arguments);
    Broken("the lock checker reported a problem");
}

static VOID GiveWay(BOOLEAN Spinning)
{
    CPU *Self = &Cpus[Current];

    if (!Exploring)
        return;
    Self->Spinning = Spinning;
    Self->Spins += Spinning;
    Self->Irql = (KIRQL)HostIrql;
    swapcontext(&Self->Context, &Main);
}

LONG _InterlockedOr(LONG volatile *Target, LONG Value)
{
    LONG Old;

    GiveWay(FALSE);
    Old = __atomic_fetch_or(Target, Value, __ATOMIC_SEQ_CST);
    Progress |= (Old | Value) != Old;
    return Old;
}

LONG _InterlockedAnd(LONG volatile *Target, LONG Value)
{
    LONG Old;

    GiveWay(FALSE);
    Old = __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
    Progress |= (Old & Value) != Old;
    return Old;
}

LONG _InterlockedExchange(LONG volatile *Target, LONG Value)
{
    LONG Old;

    GiveWay(FALSE);
    Old = __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
    Progress |= Old != Value;
    return Old;
}

void _mm_pause(void)
{
    GiveWay(TRUE);
}

VOID FASTCALL KeAcquireQueuedSpinLockAtDpcLevel(PKSPIN_LOCK_QUEUE LockQueue)
{
    while (_InterlockedExchange((PLONG)LockQueue->Lock, 1) != 0)
        _mm_pause();
}

VOID FASTCALL KeReleaseQueuedSpinLockFromDpcLevel(PKSPIN_LOCK_QUEUE LockQueue)
{
    _InterlockedAnd((PLONG)LockQueue->Lock, 0);
}

/* A pending kernel APC runs as soon as the IRQL lets it, on the thread that lowered it */
static VOID LowerIrql(KIRQL NewIrql)
{
    PKTHREAD Thread = KeGetCurrentThread();

    HostIrql = NewIrql;
    GiveWay(FALSE);
    while (NewIrql == PASSIVE_LEVEL && Thread->ApcState.KernelApcPending && Scenario->Apc)
    {
        Thread->ApcState.KernelApcPending = FALSE;
        ApcRan = TRUE;
        Scenario->Apc();
    }
}

VOID FASTCALL KiReadyThread(PKTHREAD Thread)
{
    CHECK(Thread->State == Waiting || Thread->State == GateWait);
    Thread->State = DeferredReady;
}

/* The processor has nothing to run until the thread is made ready; then the thread ends its wait as the kernel's switch does */
LONG_PTR FASTCALL KiSwapThread(PKTHREAD Thread, PKPRCB Prcb, BOOLEAN NormalWait)
{
    CPU *Self = &Cpus[Current];
    KIRQL WaitIrql = Thread->WaitIrql;
    LONG_PTR WaitStatus;

    CHECK(Prcb->CurrentThread == Thread);
    Self->Parked = TRUE;
    GiveWay(FALSE);
    Self->Parked = FALSE;
    CHECK(Thread->State == DeferredReady);
    Thread->State = Running;
    if (NormalWait)
        KiEndThreadWait(Thread);
    WaitStatus = Thread->WaitStatus;
    LowerIrql(WaitIrql);
    return WaitStatus;
}

VOID FASTCALL KiProcessDeferredReadyList(PKPRCB Prcb) { Broken("a deferred thread"); }
VOID FASTCALL HalRequestSoftwareInterrupt(KIRQL Irql) { }
VOID NTAPI KiYieldDelayExecution(VOID) { }
ULONG FASTCALL KiLegacyProcessorNumber(ULONG Number) { return Number; }
ULONGLONG NTAPI KiQueryInterruptTimePrecise(PULONG64 Counter, BOOLEAN Unbiased) { return Now; }
VOID NTAPI KeQuerySystemTimePrecise(PLARGE_INTEGER Time) { Time->QuadPart = Now; }
VOID FASTCALL KiClockTimerInserted(ULONGLONG DueTime) { }
VOID FASTCALL IopSignalWaitCompletionPacket(PKWAIT_BLOCK WaitBlock) { Broken("a completion packet"); }

BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID Argument1, PVOID Argument2)
{
    Dpc->DeferredRoutine(Dpc, Dpc->DeferredContext, Argument1, Argument2);
    return TRUE;
}

static VOID Enter(VOID)
{
    CPU *Self = &Cpus[Current];

    Self->Body();
    CHECK(HostIrql == PASSIVE_LEVEL);
    while (Self == &Cpus[0] && Scenario->Apc && !ApcRan)
    {
        GiveWay(TRUE);
        LowerIrql(PASSIVE_LEVEL);
    }
    Self->Done = TRUE;
    GiveWay(FALSE);
}

static VOID StartCpu(ULONG Index, VOID (*Body)(VOID))
{
    CPU *Cpu = &Cpus[Index];

    Cpu->Body = Body;
    Cpu->Done = (BOOLEAN)(Body == NULL);
    Cpu->Irql = PASSIVE_LEVEL;
    getcontext(&Cpu->Context);
    Cpu->Context.uc_stack.ss_sp = Stacks[Index];
    Cpu->Context.uc_stack.ss_size = STACK_SIZE;
    Cpu->Context.uc_link = &Main;
    makecontext(&Cpu->Context, Enter, 0);
}

static BOOLEAN IsRunnable(ULONG Index)
{
    CPU *Cpu = &Cpus[Index];

    return !Cpu->Done && !(Cpu->Parked && Cpu->Thread.State != DeferredReady);
}

/* Answers the processor that goes on, or CPUS when none can */
static ULONG Choose(PULONG Budget)
{
    ULONG Order[CPUS], Count = 0, Index, Choice;
    BOOLEAN MayStay = IsRunnable(Current) && !Cpus[Current].Spinning;

    if (MayStay)
        Order[Count++] = Current;
    if (!MayStay || *Budget)
        for (Index = 0; Index < CPUS; Index++)
            if (Index != Current && IsRunnable(Index) && !Cpus[Index].Spinning)
                Order[Count++] = Index;
    if (Count == 0)
    {
        /* What they spin on may have come free after they looked: each looks once more */
        for (Index = 0; Index < CPUS; Index++)
        {
            Cpus[Index].Spinning = FALSE;
            if (IsRunnable(Index))
                Order[Count++] = Index;
        }
        if (Count == 0)
            return CPUS;
        if (++Stalls > CPUS)
            Broken("every processor spins");
    }

    /* A processor that keeps spinning hands over to the one that has not run for longest, or the holder might never run */
    if (Cpus[Current].Spinning && Cpus[Current].Spins > MAX_FREE_SPINS)
    {
        for (Index = 1; Index < Count; Index++)
            if (Cpus[Order[Index]].LastRun < Cpus[Order[0]].LastRun)
                Order[0] = Order[Index];
        Count = 1;
    }

    if (Step == MAX_CHOICES)
        Broken("the run does not end");
    if (Step == PathLength)
        Path[PathLength++] = 0;
    Options[Step] = (UCHAR)Count;
    Choice = Path[Step++];
    CHECK(Choice < Count);
    if (MayStay && Choice != 0)
        --*Budget;
    return Order[Choice];
}

static VOID ResetCpus(VOID)
{
    ULONG Index, Lock;

    RtlZeroMemory(TimerLocks, sizeof(TimerLocks));
    for (Index = 0; Index < TIMER_TABLE_SIZE; Index++)
    {
        InitializeListHead(&KiTimerTableListHead[Index].Entry);
        KiTimerTableListHead[Index].Time.QuadPart = MAXULONGLONG;
    }
    Now = 1000000;
    ApcRan = FALSE;
    for (Index = 0; Index < CPUS; Index++)
    {
        CPU *Cpu = &Cpus[Index];
        PKPRCB Prcb = &Cpu->Pcr.Prcb;
        PKTHREAD Thread = &Cpu->Thread;

        Cpu->Pcr.Self = (PVOID)&Cpu->Pcr;
        Cpu->Pcr.CurrentPrcb = Prcb;
        Prcb->Number = Index;
        Prcb->CurrentThread = Thread;
        for (Lock = 0; Lock < LOCK_QUEUE_TIMER_TABLE_LOCKS; Lock++)
            KiPrcbTimerTableLockQueue(Prcb, Lock)->Lock = &TimerLocks[Lock];

        RtlZeroMemory(Thread, sizeof(*Thread));
        Thread->Header.Type = ThreadObject;
        InitializeListHead(&Thread->Header.WaitListHead);
        InitializeListHead(&Thread->MutantListHead);
        InitializeListHead(&Thread->ApcState.ApcListHead[KernelMode]);
        InitializeListHead(&Thread->ApcState.ApcListHead[UserMode]);
        KeInitializeTimer(&Thread->Timer);
        Thread->WaitRegister.State = KI_WAIT_ABORTED;
        Thread->State = Running;
        Cpu->Spinning = Cpu->Parked = FALSE;
        Cpu->Spins = Cpu->LastRun = 0;
        Cpu->Status = STATUS_UNSUCCESSFUL;
        Cpu->Returned = 0;
    }
}

static VOID CheckIdleState(VOID)
{
    ULONG Index, Class;

    for (Index = 0; Index < CPUS; Index++)
    {
        PKTHREAD Thread = &Cpus[Index].Thread;

        CHECK(Thread->ThreadLock == 0);
        CHECK(Thread->State == Running);
        CHECK(Thread->WaitRegister.State != KI_WAIT_COMMITTED);
        CHECK(!Thread->Timer.Header.Inserted);
        CHECK(IsListEmpty(&Thread->Timer.Header.WaitListHead));
        CHECK(IsListEmpty(&Thread->MutantListHead));
        for (Class = 0; Class < KiLockCount && KiHeldLocks[Index].Depth[Class] == 0; Class++);
        CHECK(Class == KiLockCount);
    }
    for (Index = 0; Index < TIMER_TABLE_SIZE && IsListEmpty(&KiTimerTableListHead[Index].Entry); Index++);
    CHECK(Index == TIMER_TABLE_SIZE);
}

static VOID RunOnce(VOID)
{
    ULONG Budget = Scenario->Preemptions;
    ULONG Next, Index, IdleRuns = 0;

    ResetCpus();
    Current = 0;
    HostUseProcessorBlock(&Cpus[0].Pcr);
    HostIrql = PASSIVE_LEVEL;
    Scenario->Setup();
    for (Index = 0; Index < CPUS; Index++)
        StartCpu(Index, Index == IDLE_CPU ? NULL : Scenario->Body[Index]);
    Step = Stalls = 0;
    Exploring = TRUE;
    for (;;)
    {
        Next = Choose(&Budget);
        if (Next == CPUS)
        {
            for (Index = 0; Index < IDLE_CPU && Cpus[Index].Done; Index++);
            if (Index == IDLE_CPU)
                break;
            if (!Scenario->Idle || ++IdleRuns > 4)
            {
                Current = Index;
                Broken("a thread is left waiting");
            }
            StartCpu(IDLE_CPU, Scenario->Idle);
            continue;
        }
        Current = Next;
        Cpus[Next].LastRun = Step;
        HostUseProcessorBlock(&Cpus[Next].Pcr);
        HostIrql = Cpus[Next].Irql;
        Progress = FALSE;
        swapcontext(&Main, &Cpus[Next].Context);
        if (Progress)
            Stalls = 0;
        if (Progress || !Cpus[Next].Spinning)
            for (Index = 0; Index < CPUS; Index++)
                Cpus[Index].Spinning &= (BOOLEAN)(Index == Next);
    }
    Exploring = FALSE;
    Current = 0;
    HostUseProcessorBlock(&Cpus[0].Pcr);
    HostIrql = PASSIVE_LEVEL;
    Scenario->Check();
    CheckIdleState();
}

static VOID Explore(const SCENARIO *Which)
{
    volatile ULONG Runs = 0;

    Scenario = Which;
    PathLength = 0;
    Broke = FALSE;
    getcontext(&Recover);
    if (Broke)
    {
        Exploring = FALSE;
        RtlZeroMemory(KiHeldLocks, sizeof(KiHeldLocks));
        return;
    }
    do
    {
        RunOnce();
        Runs++;
        PathLength = Step;
        while (PathLength && Path[PathLength - 1] + 1 == Options[PathLength - 1])
            PathLength--;
        if (PathLength)
            Path[PathLength - 1]++;
    } while (PathLength);
    KiReportSmpChecks();
    printf("%s: %u orders\n", Which->Name, Runs);
    HOST_CHECK(Runs > 1);
}

/* Objects the scenarios share */
static KEVENT Event[3];
static KSEMAPHORE Semaphore[2];
static KMUTANT Mutant;
static KTIMER Timer[2];
static KGATE Gate;
static KDPC TimerDpc;
static LONG Inside, Fired;
static ULONG Cancelled;
static BOOLEAN WasSet;

static NTSTATUS Wait(PVOID Object, PLARGE_INTEGER Timeout)
{
    return KeWaitForSingleObject(Object, Executive, KernelMode, FALSE, Timeout);
}

static NTSTATUS WaitForTwo(PVOID First, PVOID Second, WAIT_TYPE Type)
{
    PVOID Objects[2] = { First, Second };

    return KeWaitForMultipleObjects(2, Objects, Type, Executive, KernelMode, FALSE, NULL, NULL);
}

static VOID Finish(NTSTATUS Status)
{
    Cpus[Current].Status = Status;
    Cpus[Current].Returned++;
}

static VOID CountExpiry(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2) { Fired++; }

/* The clock: some milliseconds went by, and the expiry routine looks at the whole table */
static VOID Tick(VOID)
{
    Now += 200000;
    HostIrql = DISPATCH_LEVEL;
    KiTimerExpiration(NULL, NULL, UlongToPtr(0), UlongToPtr(TIMER_TABLE_SIZE - 1));
    LowerIrql(PASSIVE_LEVEL);
}

static LARGE_INTEGER Milliseconds(LONG Count)
{
    LARGE_INTEGER Interval;

    Interval.QuadPart = Count * -10000LL;
    return Interval;
}

static VOID SetupObjects(VOID)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Event); Index++)
        KeInitializeEvent(&Event[Index], SynchronizationEvent, FALSE);
    for (Index = 0; Index < RTL_NUMBER_OF(Semaphore); Index++)
        KeInitializeSemaphore(&Semaphore[Index], 0, 4);
    for (Index = 0; Index < RTL_NUMBER_OF(Timer); Index++)
        KeInitializeTimerEx(&Timer[Index], NotificationTimer);
    KeInitializeMutant(&Mutant, FALSE);
    KeInitializeGate(&Gate);
    RtlZeroMemory(&TimerDpc, sizeof(TimerDpc));
    TimerDpc.Type = DpcObject;
    TimerDpc.DeferredRoutine = CountExpiry;
    Inside = Fired = 0;
    Cancelled = 0;
    WasSet = FALSE;
}

static VOID CheckNobodyWaits(VOID)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Event); Index++)
        CHECK(IsListEmpty(&Event[Index].Header.WaitListHead) && !(Event[Index].Header.Lock & KOBJECT_LOCK_BIT));
    for (Index = 0; Index < RTL_NUMBER_OF(Semaphore); Index++)
        CHECK(IsListEmpty(&Semaphore[Index].Header.WaitListHead) && !(Semaphore[Index].Header.Lock & KOBJECT_LOCK_BIT));
    for (Index = 0; Index < RTL_NUMBER_OF(Timer); Index++)
        CHECK(IsListEmpty(&Timer[Index].Header.WaitListHead) && !Timer[Index].Header.Inserted);
    CHECK(IsListEmpty(&Mutant.Header.WaitListHead) && Mutant.OwnerThread == NULL && Mutant.Header.SignalState == 1);
    CHECK(IsListEmpty(&Gate.Header.WaitListHead));
}

/* Two threads hand an event back and forth: every wake is the only one there is */
static VOID PingBody(VOID)
{
    KeSetEvent(&Event[0], 0, FALSE);
    CHECK(Wait(&Event[1], NULL) == STATUS_SUCCESS);
    KeSetEvent(&Event[0], 0, TRUE);
    CHECK(Wait(&Event[1], NULL) == STATUS_SUCCESS);
}

static VOID PongBody(VOID)
{
    CHECK(Wait(&Event[0], NULL) == STATUS_SUCCESS);
    KeSetEventBoostPriority(&Event[1], NULL);
    CHECK(Wait(&Event[0], NULL) == STATUS_SUCCESS);
    KeSetEvent(&Event[1], 0, FALSE);
}

static VOID CheckPing(VOID)
{
    CHECK(Event[0].Header.SignalState == 0 && Event[1].Header.SignalState == 0);
    CheckNobodyWaits();
}

static VOID GateWaitBody(VOID) { KeWaitForGate(&Gate, WrGuardedMutex, KernelMode); }
static VOID GateSignalBody(VOID) { KeSignalGateBoostPriority(&Gate); }

static VOID CheckGate(VOID)
{
    CHECK(Gate.Header.SignalState == 0);
    CheckNobodyWaits();
}

static VOID TakeBody(VOID) { Finish(Wait(&Semaphore[0], NULL)); }

static VOID GiveTwoBody(VOID)
{
    KeReleaseSemaphore(&Semaphore[0], 0, 1, FALSE);
    KeReleaseSemaphore(&Semaphore[0], 0, 1, FALSE);
}

static VOID CheckTwoTaken(VOID)
{
    CHECK(Cpus[0].Status == STATUS_SUCCESS && Cpus[1].Status == STATUS_SUCCESS);
    CHECK(Semaphore[0].Header.SignalState == 0);
    CheckNobodyWaits();
}

static VOID MutantBody(VOID)
{
    CHECK(Wait(&Mutant, NULL) == STATUS_SUCCESS);
    CHECK(++Inside == 1);
    CHECK(Wait(&Mutant, NULL) == STATUS_SUCCESS);
    KeReleaseMutant(&Mutant, 0, FALSE, FALSE);
    CHECK(--Inside == 0);
    KeReleaseMutant(&Mutant, 0, FALSE, FALSE);
}

/* The same two objects, named in opposite orders */
static VOID SetupWaitAll(VOID)
{
    SetupObjects();
    KeInitializeSemaphore(&Semaphore[0], 1, 4);
}

static VOID WaitAllBody(VOID)
{
    BOOLEAN Swap = (BOOLEAN)(Current & 1);

    CHECK(WaitForTwo(Swap ? (PVOID)&Semaphore[0] : &Mutant, Swap ? (PVOID)&Mutant : &Semaphore[0], WaitAll) == STATUS_SUCCESS);
    CHECK(++Inside == 1);
    CHECK(Semaphore[0].Header.SignalState == 0);
    CHECK(--Inside == 0);
    KeReleaseSemaphore(&Semaphore[0], 0, 1, FALSE);
    KeReleaseMutant(&Mutant, 0, FALSE, FALSE);
}

static VOID CheckWaitAll(VOID)
{
    CHECK(Semaphore[0].Header.SignalState == 1);
    CheckNobodyWaits();
}

/* A wait for all takes nothing until it can take everything: what a third thread takes and gives back is never lost */
static VOID WaitAllGivenBody(VOID) { Finish(WaitForTwo(&Semaphore[1], &Semaphore[0], WaitAll)); }

static VOID GiveBothBody(VOID)
{
    KeReleaseSemaphore(&Semaphore[0], 0, 1, FALSE);
    KeReleaseSemaphore(&Semaphore[1], 0, 1, FALSE);
}

static VOID BorrowBody(VOID)
{
    LARGE_INTEGER Poll = { .QuadPart = 0 };

    if (Wait(&Semaphore[0], &Poll) == STATUS_SUCCESS)
        KeReleaseSemaphore(&Semaphore[0], 0, 1, FALSE);
}

static VOID CheckBothTaken(VOID)
{
    CHECK(Cpus[0].Status == STATUS_SUCCESS);
    CHECK(Semaphore[0].Header.SignalState == 0 && Semaphore[1].Header.SignalState == 0);
    CheckNobodyWaits();
}

/* A wait for any takes one object and leaves the others alone */
static VOID WaitAnyBody(VOID) { Finish(WaitForTwo(&Event[0], &Event[1], WaitAny)); }
static VOID SetFirstBody(VOID) { KeSetEvent(&Event[0], 0, FALSE); }
static VOID SetSecondBody(VOID) { KeSetEvent(&Event[1], 0, FALSE); }

static VOID CheckOneTaken(VOID)
{
    NTSTATUS Status = Cpus[0].Status;

    CHECK(Status == STATUS_WAIT_0 || Status == STATUS_WAIT_0 + 1);
    CHECK(Event[Status - STATUS_WAIT_0].Header.SignalState == 0);
    CHECK(Event[1 - (Status - STATUS_WAIT_0)].Header.SignalState == 1);
    CheckNobodyWaits();
}

/* A pulse releases a thread that waits for the event; the event is set only when the pulse found nobody */
static VOID PulseOrSet(PKEVENT Object)
{
    KIRQL OldIrql = KeRaiseIrqlToSynchLevel();
    BOOLEAN Taken;

    KiAcquireDispatcherObject(&Object->Header);
    Object->Header.SignalState = 1;
    KiPulseWaitTest(Object, 0);
    Taken = (BOOLEAN)(Object->Header.SignalState == 0);
    Object->Header.SignalState = 0;
    KiReleaseDispatcherObject(&Object->Header);
    KiExitDispatcher(OldIrql);
    if (!Taken)
        KeSetEvent(Object, 0, FALSE);
}

static VOID PulseBody(VOID) { PulseOrSet(&Event[0]); }
static VOID WaitEventBody(VOID) { Finish(Wait(&Event[0], NULL)); }

static VOID CheckFirstTaken(VOID)
{
    CHECK(Cpus[0].Status == STATUS_SUCCESS);
    CHECK(Event[0].Header.SignalState == 0);
    CheckNobodyWaits();
}

/* A kernel APC, queued the way the kernel queues one, waits for an event of its own in the middle of the thread's wait */
static VOID InsertApc(VOID)
{
    PKTHREAD Thread = &Cpus[0].Thread;
    KIRQL OldIrql = KeRaiseIrqlToSynchLevel();

    KiAcquireThreadLock(Thread);
    Thread->ApcState.KernelApcPending = TRUE;
    if (Thread->State == Waiting && Thread->WaitIrql == PASSIVE_LEVEL)
        KiUnwaitThread(Thread, STATUS_KERNEL_APC, 0);
    KiReleaseThreadLock(Thread);
    KiExitDispatcher(OldIrql);
}

static VOID ApcWaitsForSignalled(VOID)
{
    KEVENT Signalled;

    KeInitializeEvent(&Signalled, NotificationEvent, TRUE);
    CHECK(Wait(&Signalled, NULL) == STATUS_SUCCESS);
}

static VOID ApcWaitsForPulse(VOID) { CHECK(Wait(&Event[2], NULL) == STATUS_SUCCESS); }

static VOID PulseApcBody(VOID)
{
    InsertApc();
    PulseOrSet(&Event[2]);
    KeSetEvent(&Event[0], 0, FALSE);
}

static VOID CheckApcPulsed(VOID)
{
    CHECK(Event[2].Header.SignalState == 0);
    CheckFirstTaken();
}

static VOID WaitEitherBody(VOID)
{
    CHECK(WaitForTwo(&Event[1], &Event[0], WaitAny) == STATUS_WAIT_0 + 1);
    Finish(STATUS_SUCCESS);
}

/* A wait with a deadline, a release and the clock: the release is either taken or still there */
static VOID TimedTakeBody(VOID)
{
    LARGE_INTEGER Interval = Milliseconds(10);

    Finish(Wait(&Semaphore[0], &Interval));
}

static VOID GiveBody(VOID) { KeReleaseSemaphore(&Semaphore[0], 0, 1, FALSE); }

static VOID CheckTimedTake(VOID)
{
    NTSTATUS Status = Cpus[0].Status;

    CHECK(Status == STATUS_SUCCESS || Status == STATUS_TIMEOUT);
    CHECK(Semaphore[0].Header.SignalState == (Status == STATUS_TIMEOUT));
    CheckNobodyWaits();
}

static VOID DelayBody(VOID)
{
    LARGE_INTEGER Interval = Milliseconds(10);
    ULONG64 Start = Now;

    CHECK(KeDelayExecutionThread(KernelMode, FALSE, &Interval) == STATUS_SUCCESS);
    CHECK(Now >= Start + 100000);
}

/* A timer is cancelled or it fires, never both and never neither */
static VOID SetAndCancelBody(VOID)
{
    CHECK(!KeSetTimer(&Timer[0], Milliseconds(10), &TimerDpc));
    Cancelled = KeCancelTimer(&Timer[0]);
}

static VOID CheckCancelled(VOID)
{
    CHECK(Fired + Cancelled == 1);
    CHECK(Timer[0].Header.SignalState == !Cancelled);
    CheckNobodyWaits();
}

static VOID SetupTimer(VOID)
{
    SetupObjects();
    KeSetTimer(&Timer[0], Milliseconds(10), &TimerDpc);
}

static VOID SetupTwoTimers(VOID)
{
    SetupTimer();
    KeSetTimer(&Timer[1], Milliseconds(10), NULL);
}

static VOID SetAgainBody(VOID) { WasSet = KeSetTimer(&Timer[0], Milliseconds(25), &TimerDpc); }

static VOID WaitForTimerBody(VOID)
{
    CHECK(Wait(&Timer[0], NULL) == STATUS_SUCCESS);
    Finish(STATUS_SUCCESS);
}

static VOID CheckSetAgain(VOID)
{
    if (Timer[0].Header.Inserted)
    {
        CHECK(Timer[0].Header.SignalState == 0);
        CHECK(KeCancelTimer(&Timer[0]));
        Cancelled++;
    }
    CHECK(Fired + Cancelled == (WasSet ? 1 : 2));
    CheckNobodyWaits();
}

/* A periodic timer that was cancelled is not armed again by the expiry that ran at the same time */
static VOID SetupPeriodic(VOID)
{
    SetupObjects();
    KeInitializeTimerEx(&Timer[0], SynchronizationTimer);
    KeSetTimerEx(&Timer[0], Milliseconds(10), 10, &TimerDpc);
}

static VOID CancelBody(VOID) { Cancelled += KeCancelTimer(&Timer[0]); }

static VOID CheckPeriodic(VOID)
{
    CHECK(Cancelled);
    CHECK(Fired <= 1);
    CheckNobodyWaits();
}

/* Every period releases one of the threads that wait for the timer */
static VOID CheckShared(VOID)
{
    CHECK(Cpus[0].Status == STATUS_SUCCESS && Cpus[1].Status == STATUS_SUCCESS);
    CHECK(KeCancelTimer(&Timer[0]));
    CHECK(Fired == 2 + Timer[0].Header.SignalState);
    CheckNobodyWaits();
}

static const SCENARIO Scenarios[] =
{
    { "ping-pong", 2, SetupObjects, { PingBody, PongBody }, NULL, CheckPing },
    { "gate", 3, SetupObjects, { GateWaitBody, GateSignalBody }, NULL, CheckGate },
    { "semaphore, two waiters", 2, SetupObjects, { TakeBody, TakeBody, GiveTwoBody }, NULL, CheckTwoTaken },
    { "mutant", 3, SetupObjects, { MutantBody, MutantBody }, NULL, CheckNobodyWaits },
    { "wait for all, opposite orders", 3, SetupWaitAll, { WaitAllBody, WaitAllBody }, NULL, CheckWaitAll },
    { "wait for all, borrowed object", 2, SetupObjects, { WaitAllGivenBody, GiveBothBody, BorrowBody }, NULL, CheckBothTaken },
    { "wait for any, both signalled", 2, SetupObjects, { WaitAnyBody, SetFirstBody, SetSecondBody }, NULL, CheckOneTaken },
    { "pulse", 3, SetupObjects, { WaitEventBody, PulseBody }, NULL, CheckFirstTaken },
    { "timed wait", 2, SetupObjects, { TimedTakeBody, GiveBody, Tick }, NULL, CheckTimedTake },
    { "delay", 3, SetupObjects, { DelayBody, Tick }, Tick, CheckNobodyWaits },
    { "timer set and cancelled", 3, SetupObjects, { SetAndCancelBody, Tick }, NULL, CheckCancelled },
    { "timer set again", 3, SetupTimer, { SetAgainBody, Tick }, NULL, CheckSetAgain },
    { "timer set again and cancelled", 2, SetupTimer, { SetAgainBody, Tick, CancelBody }, NULL, CheckSetAgain },
    { "two timers, two clocks", 1, SetupTwoTimers, { SetAgainBody, Tick, Tick }, NULL, CheckSetAgain },
    { "periodic timer cancelled", 3, SetupPeriodic, { CancelBody, Tick }, NULL, CheckPeriodic },
    { "periodic timer shared", 2, SetupPeriodic, { WaitForTimerBody, WaitForTimerBody, Tick }, Tick, CheckShared },
    { "pulsed wait, APC that waits", 3, SetupObjects, { WaitEventBody, PulseBody, InsertApc }, NULL, CheckFirstTaken, ApcWaitsForSignalled },
    { "pulsed wait for any, APC that waits", 3, SetupObjects, { WaitEitherBody, PulseBody, InsertApc }, NULL, CheckFirstTaken, ApcWaitsForSignalled },
    { "wait, pulsed APC", 3, SetupObjects, { WaitEventBody, PulseApcBody }, NULL, CheckApcPulsed, ApcWaitsForPulse },
    { "wait for any, pulsed APC", 3, SetupObjects, { WaitEitherBody, PulseApcBody }, NULL, CheckApcPulsed, ApcWaitsForPulse },
};

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Scenarios); Index++)
        Explore(&Scenarios[Index]);
    return HOST_CHECK_DONE();
}
