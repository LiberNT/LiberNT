/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the owner and the waiters of the TCP/IP core lock beside busy threads on one modelled processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/lwip_glue/corelock.c"
#include <hostrt.h>
#include <ucontext.h>

typedef enum { ThreadUnused, ThreadReady, ThreadRunning, ThreadBlocked, ThreadSuspended, ThreadEnded } MODEL_STATE;
typedef struct _MODEL_THREAD
{
    ULONG64 Processor[0x2000];
    ucontext_t Context;
    char Stack[65536];
    void (*Run)(void);
    MODEL_STATE State;
    KPRIORITY ProcessBase, Base, Priority;
    int Saturation, Critical, SuspendPending;
    unsigned Queued;
    PRKEVENT Event;
} MODEL_THREAD, *PMODEL_THREAD;

enum { MaxThreads = 12 };
static MODEL_THREAD Threads[MaxThreads];
static PMODEL_THREAD Current;
static ucontext_t Processor;
static unsigned Count, Clock, BusyTurns, PriorityCalls;
static int Finish;

static void Enter(void) { Current->Run(); Current->State = ThreadEnded; }

static PMODEL_THREAD Create(void (*Run)(void), KPRIORITY ProcessBase, KPRIORITY Base)
{
    PMODEL_THREAD Thread = &Threads[Count++];
    HOST_CHECK(Count <= MaxThreads);
    memset(Thread, 0, sizeof(*Thread));
    Thread->Run = Run;
    Thread->ProcessBase = ProcessBase;
    Thread->Base = Thread->Priority = Base;
    Thread->State = ThreadReady;
    Thread->Queued = ++Clock;
    getcontext(&Thread->Context);
    Thread->Context.uc_stack.ss_sp = Thread->Stack;
    Thread->Context.uc_stack.ss_size = sizeof(Thread->Stack);
    Thread->Context.uc_link = &Processor;
    HostArchInitializeProcessorBlock((PUCHAR)Thread->Processor, Thread);
    makecontext(&Thread->Context, Enter, 0);
    return Thread;
}

static void MakeReady(PMODEL_THREAD Thread, MODEL_STATE From)
{
    HOST_CHECK(Thread->State == From);
    Thread->State = ThreadReady;
    Thread->Queued = ++Clock;
}

static void Leave(MODEL_STATE State)
{
    PMODEL_THREAD Thread = Current;
    HOST_CHECK(KeGetCurrentIrql() < DISPATCH_LEVEL);
    Thread->State = State;
    if (State == ThreadReady)
        Thread->Queued = ++Clock;
    swapcontext(&Thread->Context, &Processor);
}

static void TurnEnd(void) { Leave(ThreadReady); }

static int Schedule(void)
{
    PMODEL_THREAD Next = NULL;
    unsigned i;

    for (i = 0; i < Count; i++)
        if (Threads[i].State == ThreadReady &&
            (!Next || Threads[i].Priority > Next->Priority ||
             (Threads[i].Priority == Next->Priority && Threads[i].Queued < Next->Queued)))
            Next = &Threads[i];
    if (!Next)
        return FALSE;
    Next->State = ThreadRunning;
    Current = Next;
    HostUseProcessorBlock(Next->Processor);
    swapcontext(&Processor, &Next->Context);
    HostUseProcessorBlock(NULL);
    Current = NULL;
    return TRUE;
}

static void Reconsider(void)
{
    unsigned i;
    if (KeGetCurrentIrql() >= DISPATCH_LEVEL)
        return;
    for (i = 0; i < Count; i++)
        if (Threads[i].State == ThreadReady && Threads[i].Priority > Current->Priority)
        {
            Leave(ThreadReady);
            return;
        }
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Old)
{
    KeReleaseSpinLockFromDpcLevel(Lock);
    KeLowerIrql(Old);
    if (Current)
        Reconsider();
}
VOID NTAPI KeEnterCriticalRegion(VOID) { HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL); Current->Critical++; }
VOID NTAPI KeLeaveCriticalRegion(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    HOST_CHECK(Current->Critical > 0);
    if (!--Current->Critical && Current->SuspendPending)
        Leave(ThreadSuspended);
}
LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    PMODEL_THREAD First = NULL;
    unsigned i;

    HOST_CHECK(!Wait && Event->Header.Type == SynchronizationEvent);
    for (i = 0; i < Count; i++)
        if (Threads[i].State == ThreadBlocked && Threads[i].Event == Event &&
            (!First || Threads[i].Queued < First->Queued))
            First = &Threads[i];
    if (!First)
    {
        LONG Old = Event->Header.SignalState;
        Event->Header.SignalState = TRUE;
        return Old;
    }
    if (First->Base < LOW_REALTIME_PRIORITY && First->Base + Increment > First->Priority)
        First->Priority = First->Base + Increment < LOW_REALTIME_PRIORITY ? First->Base + Increment : LOW_REALTIME_PRIORITY - 1;
    MakeReady(First, ThreadBlocked);
    Reconsider();
    return FALSE;
}
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PRKEVENT Event = Object;

    HOST_CHECK(Reason == Executive && Mode == KernelMode && !Alertable && !Timeout);
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    if (Event->Header.SignalState)
    {
        Event->Header.SignalState = FALSE;
        return STATUS_SUCCESS;
    }
    Current->Event = Event;
    Current->Queued = ++Clock;
    Leave(ThreadBlocked);
    return STATUS_SUCCESS;
}
KPRIORITY NTAPI KeQueryPriorityThread(PKTHREAD Thread) { return ((PMODEL_THREAD)Thread)->Priority; }
LONG NTAPI KeSetBasePriorityThread(PKTHREAD Object, LONG Increment)
{
    PMODEL_THREAD Thread = (PMODEL_THREAD)Object;
    LONG Old = Thread->Saturation ? Thread->Saturation * (HIGH_PRIORITY + 1) / 2 : Thread->Base - Thread->ProcessBase;
    KPRIORITY Low = Thread->ProcessBase >= LOW_REALTIME_PRIORITY ? LOW_REALTIME_PRIORITY : 1;
    KPRIORITY High = Thread->ProcessBase >= LOW_REALTIME_PRIORITY ? HIGH_PRIORITY : LOW_REALTIME_PRIORITY - 1;
    KPRIORITY Base = Thread->ProcessBase + Increment;

    PriorityCalls++;
    Thread->Saturation = Increment >= (HIGH_PRIORITY + 1) / 2 ? 1 : Increment <= -((HIGH_PRIORITY + 1) / 2) ? -1 : 0;
    Thread->Base = Thread->Priority = Base < Low ? Low : Base > High ? High : Base;
    if (Current)
        Reconsider();
    return Old;
}

static PMODEL_THREAD Order[MaxThreads];
static unsigned Got, LastTurn;

static void Busy(void)
{
    while (!Finish)
    {
        BusyTurns++;
        TurnEnd();
    }
}

static void Hold(void)
{
    LibTCPLockCore();
    HOST_CHECK(LibTCPCoreHeld());
    Order[Got++] = Current;
    LastTurn = BusyTurns;
    TurnEnd();
    HOST_CHECK(LibTCPCoreHeld());
    LibTCPUnlockCore();
    HOST_CHECK(!LibTCPCoreHeld());
}

static void Pass(void)
{
    LibTCPLockCore();
    HOST_CHECK(LibTCPCoreHeld());
    Order[Got++] = Current;
    LastTurn = BusyTurns;
    LibTCPUnlockCore();
    HOST_CHECK(!LibTCPCoreHeld());
}

static void Begin(void)
{
    memset(Threads, 0, sizeof(Threads));
    memset(Order, 0, sizeof(Order));
    Count = Clock = Got = LastTurn = BusyTurns = PriorityCalls = 0;
    Finish = FALSE;
    LibTCPInitCore();
}

static void Settle(unsigned Owners)
{
    unsigned Steps;
    for (Steps = 0; Steps < 200 && Got < Owners; Steps++)
        if (!Schedule())
            break;
    HOST_CHECK_MSG(Got == Owners, "only %u of %u threads got the lock", Got, Owners);
}

static void End(void)
{
    Finish = TRUE;
    while (Schedule())
        continue;
}

static void TestFree(void)
{
    PMODEL_THREAD Thread;
    Begin();
    Thread = Create(Pass, 8, 8);
    Settle(1);
    End();
    HOST_CHECK(PriorityCalls == 0);
    HOST_CHECK(Thread->Base == 8 && Thread->Priority == 8 && !Thread->Critical);
}

static void TestWaiters(unsigned Waiters, KPRIORITY OwnerBase, KPRIORITY WaiterBase)
{
    PMODEL_THREAD Owner;
    unsigned i;

    Begin();
    Owner = Create(Hold, 8, OwnerBase);
    Schedule();
    HOST_CHECK(Got == 1 && Order[0] == Owner);
    for (i = 0; i < Waiters; i++)
    {
        PMODEL_THREAD Waiter = Create(Pass, 8, WaiterBase);
        PMODEL_THREAD Before = Owner;
        KPRIORITY Kept = Before->Priority;
        Before->Priority = 0;
        Schedule();
        Before->Priority = Kept > Before->Base ? Kept : Before->Base;
        HOST_CHECK(Waiter->State == ThreadBlocked);
    }
    for (i = 0; i < 3; i++)
        Create(Busy, 8, 8);
    Settle(1 + Waiters);
    HOST_CHECK_MSG(LastTurn == 0, "%u waiters, owner %d, waiter %d: %u turns of busy threads came first", Waiters, OwnerBase, WaiterBase, LastTurn);
    End();
    for (i = 0; i <= Waiters; i++)
    {
        HOST_CHECK(Order[i] == &Threads[i]);
        HOST_CHECK(Threads[i].Base == (i ? WaiterBase : OwnerBase));
        HOST_CHECK(Threads[i].Priority == Threads[i].Base);
        HOST_CHECK(!Threads[i].Saturation && !Threads[i].Critical);
    }
}

static void TestRealTimeOwner(void)
{
    PMODEL_THREAD Owner, Waiter;
    Begin();
    Owner = Create(Hold, 8, 16);
    Schedule();
    Waiter = Create(Pass, 8, 8);
    Owner->State = ThreadUnused;
    Schedule();
    Owner->State = ThreadReady;
    HOST_CHECK(Waiter->State == ThreadBlocked);
    HOST_CHECK(Owner->Base == 16 && Owner->Priority == 16);
    Settle(2);
    End();
    HOST_CHECK(Owner->Base == 16 && Owner->Priority == 16);
    HOST_CHECK(Waiter->Base == 8 && Waiter->Priority == 8);
}

static void TestChangedBase(void)
{
    PMODEL_THREAD Owner, Saturated;
    Begin();
    Owner = Create(Hold, 8, 8);
    Schedule();
    Saturated = Create(Pass, 8, 15);
    Saturated->Saturation = 1;
    Schedule();
    HOST_CHECK(Saturated->State == ThreadBlocked);
    KeSetBasePriorityThread((PKTHREAD)Owner, 2);
    Settle(2);
    End();
    HOST_CHECK_MSG(Owner->Base == 10 && Owner->Priority == 10, "base %d", Owner->Base);
    HOST_CHECK(Saturated->Base == 15 && Saturated->Saturation == 1);
}

static void Suspend(PMODEL_THREAD Thread)
{
    Thread->SuspendPending = TRUE;
    if (!Thread->Critical)
        Thread->State = ThreadSuspended;
}

static void TestSuspendedOwner(unsigned Waiters)
{
    PMODEL_THREAD Owner;
    unsigned i;

    Begin();
    Owner = Create(Hold, 8, 8);
    Schedule();
    HOST_CHECK(Owner->State == ThreadReady);
    Suspend(Owner);
    for (i = 0; i < Waiters; i++)
        Create(Pass, 8, 8);
    Settle(1 + Waiters);
    End();
    HOST_CHECK(Owner->State == ThreadSuspended);
    HOST_CHECK_MSG(!Owner->Critical && Owner->Base == 8, "suspended in the lock");
    Owner->SuspendPending = FALSE;
    if (Owner->State == ThreadSuspended)
        MakeReady(Owner, ThreadSuspended);
    End();
    HOST_CHECK(Got == 1 + Waiters && !CoreOwner);
}

static void TestSuspendedWaiter(void)
{
    PMODEL_THREAD Waiter;
    Begin();
    Create(Hold, 8, 8);
    Schedule();
    Waiter = Create(Pass, 8, 8);
    Threads[0].Priority = 0;
    Schedule();
    HOST_CHECK(Waiter->State == ThreadBlocked);
    if (Threads[0].Priority == 0)
        Threads[0].Priority = 8;
    if (Waiter->Critical)
        Waiter->SuspendPending = TRUE;
    else
        Waiter->State = ThreadSuspended;
    Create(Pass, 8, 8);
    Settle(3);
    End();
    HOST_CHECK(Waiter->State == ThreadSuspended);
    HOST_CHECK(!Waiter->Critical && Waiter->Base == 8);
}

int main(void)
{
    unsigned Waiters;
    static const KPRIORITY Bases[] = {1, 6, 8, 10, 14};
    unsigned i, k;

    TestFree();
    for (Waiters = 1; Waiters <= 4; Waiters++)
        for (i = 0; i < sizeof(Bases) / sizeof(*Bases); i++)
            for (k = 0; k < sizeof(Bases) / sizeof(*Bases); k++)
                TestWaiters(Waiters, Bases[i], Bases[k]);
    TestRealTimeOwner();
    TestChangedBase();
    for (Waiters = 1; Waiters <= 3; Waiters++)
        TestSuspendedOwner(Waiters);
    TestSuspendedWaiter();
    return HOST_CHECK_DONE();
}
