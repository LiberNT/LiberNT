/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the owner and the waiters of the TCP/IP core lock beside busy threads on one modelled processor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <string.h>
#include <ucontext.h>
#include <hostcheck.h>

unsigned int HostChecks, HostCheckFailures;

#define VOID void
#define TRUE 1
#define FALSE 0
#define ASSERT(e) HOST_CHECK(e)
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define LOW_REALTIME_PRIORITY 16
#define HIGH_PRIORITY 31
#define IO_NO_INCREMENT 0
#define STATUS_SUCCESS 0
#define CONTAINING_RECORD(p, type, field) ((type *)((char *)(p) - offsetof(type, field)))
#define ReadPointerAcquire(p) (*(p))
#define WritePointerRelease(p, v) (*(p) = (v))
#define UNREFERENCED_PARAMETER(p) ((void)(p))

typedef int BOOLEAN, NTSTATUS, LONG, *PLONG, KPRIORITY, KIRQL, KSPIN_LOCK, *PKSPIN_LOCK;
typedef void *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef enum { NotificationEvent, SynchronizationEvent } EVENT_TYPE;
typedef enum { Executive } KWAIT_REASON;
typedef enum { KernelMode } KPROCESSOR_MODE;
typedef struct { int Signaled; } KEVENT, *PKEVENT;
typedef enum { Unused, Ready, Running, Blocked, Suspended, Ended } STATE;
typedef struct _KTHREAD
{
    ucontext_t Context;
    char Stack[65536];
    void (*Run)(void);
    STATE State;
    KPRIORITY ProcessBase, Base, Priority;
    int Saturation, Critical, SuspendPending;
    unsigned Queued;
    PKEVENT Event;
} KTHREAD, *PKTHREAD;

enum { MaxThreads = 12 };
static KTHREAD Threads[MaxThreads];
static PKTHREAD Current;
static ucontext_t Processor;
static KIRQL Irql;
static unsigned Count, Clock, BusyTurns, PriorityCalls;
static int Finish;

static void Enter(void) { Current->Run(); Current->State = Ended; }

static PKTHREAD Create(void (*Run)(void), KPRIORITY ProcessBase, KPRIORITY Base)
{
    PKTHREAD Thread = &Threads[Count++];
    HOST_CHECK(Count <= MaxThreads);
    memset(Thread, 0, sizeof(*Thread));
    Thread->Run = Run;
    Thread->ProcessBase = ProcessBase;
    Thread->Base = Thread->Priority = Base;
    Thread->State = Ready;
    Thread->Queued = ++Clock;
    getcontext(&Thread->Context);
    Thread->Context.uc_stack.ss_sp = Thread->Stack;
    Thread->Context.uc_stack.ss_size = sizeof(Thread->Stack);
    Thread->Context.uc_link = &Processor;
    makecontext(&Thread->Context, Enter, 0);
    return Thread;
}

static void MakeReady(PKTHREAD Thread, STATE From)
{
    HOST_CHECK(Thread->State == From);
    Thread->State = Ready;
    Thread->Queued = ++Clock;
}

static void Leave(STATE State)
{
    PKTHREAD Thread = Current;
    HOST_CHECK(Irql < DISPATCH_LEVEL);
    Thread->State = State;
    if (State == Ready)
        Thread->Queued = ++Clock;
    swapcontext(&Thread->Context, &Processor);
}

static void TurnEnd(void) { Leave(Ready); }

static int Schedule(void)
{
    PKTHREAD Next = NULL;
    unsigned i;

    for (i = 0; i < Count; i++)
        if (Threads[i].State == Ready &&
            (!Next || Threads[i].Priority > Next->Priority ||
             (Threads[i].Priority == Next->Priority && Threads[i].Queued < Next->Queued)))
            Next = &Threads[i];
    if (!Next)
        return FALSE;
    Next->State = Running;
    Current = Next;
    swapcontext(&Processor, &Next->Context);
    Current = NULL;
    return TRUE;
}

static void Reconsider(void)
{
    unsigned i;
    if (Irql >= DISPATCH_LEVEL)
        return;
    for (i = 0; i < Count; i++)
        if (Threads[i].State == Ready && Threads[i].Priority > Current->Priority)
        {
            Leave(Ready);
            return;
        }
}

static PKTHREAD KeGetCurrentThread(void) { return Current; }
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeInitializeSpinLock(PKSPIN_LOCK Lock) { *Lock = FALSE; }
static void KeAcquireSpinLock(PKSPIN_LOCK Lock, KIRQL *Old)
{
    HOST_CHECK(!*Lock);
    *Lock = TRUE;
    *Old = Irql;
    Irql = DISPATCH_LEVEL;
}
static void KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Old)
{
    HOST_CHECK(*Lock);
    *Lock = FALSE;
    Irql = Old;
    Reconsider();
}
static void KeEnterCriticalRegion(void) { HOST_CHECK(Irql <= APC_LEVEL); Current->Critical++; }
static void KeLeaveCriticalRegion(void)
{
    HOST_CHECK(Irql <= APC_LEVEL);
    HOST_CHECK(Current->Critical > 0);
    if (!--Current->Critical && Current->SuspendPending)
        Leave(Suspended);
}
static void KeInitializeEvent(PKEVENT Event, EVENT_TYPE Type, BOOLEAN State)
{
    HOST_CHECK(Type == SynchronizationEvent);
    Event->Signaled = State;
}
static LONG KeSetEvent(PKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    PKTHREAD First = NULL;
    unsigned i;

    HOST_CHECK(!Wait);
    for (i = 0; i < Count; i++)
        if (Threads[i].State == Blocked && Threads[i].Event == Event &&
            (!First || Threads[i].Queued < First->Queued))
            First = &Threads[i];
    if (!First)
    {
        LONG Old = Event->Signaled;
        Event->Signaled = TRUE;
        return Old;
    }
    if (First->Base < LOW_REALTIME_PRIORITY && First->Base + Increment > First->Priority)
        First->Priority = First->Base + Increment < LOW_REALTIME_PRIORITY ? First->Base + Increment : LOW_REALTIME_PRIORITY - 1;
    MakeReady(First, Blocked);
    Reconsider();
    return FALSE;
}
static NTSTATUS KeWaitForSingleObject(PKEVENT Event, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, void *Timeout)
{
    HOST_CHECK(Reason == Executive && Mode == KernelMode && !Alertable && !Timeout);
    HOST_CHECK(Irql <= APC_LEVEL);
    if (Event->Signaled)
    {
        Event->Signaled = FALSE;
        return STATUS_SUCCESS;
    }
    Current->Event = Event;
    Current->Queued = ++Clock;
    Leave(Blocked);
    return STATUS_SUCCESS;
}
static KPRIORITY KeQueryPriorityThread(PKTHREAD Thread) { return Thread->Priority; }
static LONG KeSetBasePriorityThread(PKTHREAD Thread, LONG Increment)
{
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

#define InsertTailList(h, e) ((e)->Flink = (h), (e)->Blink = (h)->Blink, (h)->Blink->Flink = (e), (h)->Blink = (e))
#define IsListEmpty(h) ((h)->Flink == (h))
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;
    Head->Flink = Entry->Flink;
    Entry->Flink->Blink = Head;
    return Entry;
}

BOOLEAN LibTCPCoreHeld(void);
#include "core-lock.h"

static PKTHREAD Order[MaxThreads];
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
    Irql = PASSIVE_LEVEL;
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
    PKTHREAD Thread;
    Begin();
    Thread = Create(Pass, 8, 8);
    Settle(1);
    End();
    HOST_CHECK(PriorityCalls == 0);
    HOST_CHECK(Thread->Base == 8 && Thread->Priority == 8 && !Thread->Critical);
}

static void TestWaiters(unsigned Waiters, KPRIORITY OwnerBase, KPRIORITY WaiterBase)
{
    PKTHREAD Owner;
    unsigned i;

    Begin();
    Owner = Create(Hold, 8, OwnerBase);
    Schedule();
    HOST_CHECK(Got == 1 && Order[0] == Owner);
    for (i = 0; i < Waiters; i++)
    {
        PKTHREAD Waiter = Create(Pass, 8, WaiterBase);
        PKTHREAD Before = Owner;
        KPRIORITY Kept = Before->Priority;
        Before->Priority = 0;
        Schedule();
        Before->Priority = Kept > Before->Base ? Kept : Before->Base;
        HOST_CHECK(Waiter->State == Blocked);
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
    PKTHREAD Owner, Waiter;
    Begin();
    Owner = Create(Hold, 8, 16);
    Schedule();
    Waiter = Create(Pass, 8, 8);
    Owner->State = Unused;
    Schedule();
    Owner->State = Ready;
    HOST_CHECK(Waiter->State == Blocked);
    HOST_CHECK(Owner->Base == 16 && Owner->Priority == 16);
    Settle(2);
    End();
    HOST_CHECK(Owner->Base == 16 && Owner->Priority == 16);
    HOST_CHECK(Waiter->Base == 8 && Waiter->Priority == 8);
}

static void TestChangedBase(void)
{
    PKTHREAD Owner, Saturated;
    Begin();
    Owner = Create(Hold, 8, 8);
    Schedule();
    Saturated = Create(Pass, 8, 15);
    Saturated->Saturation = 1;
    Schedule();
    HOST_CHECK(Saturated->State == Blocked);
    KeSetBasePriorityThread(Owner, 2);
    Settle(2);
    End();
    HOST_CHECK_MSG(Owner->Base == 10 && Owner->Priority == 10, "base %d", Owner->Base);
    HOST_CHECK(Saturated->Base == 15 && Saturated->Saturation == 1);
}

static void Suspend(PKTHREAD Thread)
{
    Thread->SuspendPending = TRUE;
    if (!Thread->Critical)
        Thread->State = Suspended;
}

static void TestSuspendedOwner(unsigned Waiters)
{
    PKTHREAD Owner;
    unsigned i;

    Begin();
    Owner = Create(Hold, 8, 8);
    Schedule();
    HOST_CHECK(Owner->State == Ready);
    Suspend(Owner);
    for (i = 0; i < Waiters; i++)
        Create(Pass, 8, 8);
    Settle(1 + Waiters);
    End();
    HOST_CHECK(Owner->State == Suspended);
    HOST_CHECK_MSG(!Owner->Critical && Owner->Base == 8, "suspended in the lock");
    Owner->SuspendPending = FALSE;
    if (Owner->State == Suspended)
        MakeReady(Owner, Suspended);
    End();
    HOST_CHECK(Got == 1 + Waiters && !CoreOwner);
}

static void TestSuspendedWaiter(void)
{
    PKTHREAD Waiter;
    Begin();
    Create(Hold, 8, 8);
    Schedule();
    Waiter = Create(Pass, 8, 8);
    Threads[0].Priority = 0;
    Schedule();
    HOST_CHECK(Waiter->State == Blocked);
    if (Threads[0].Priority == 0)
        Threads[0].Priority = 8;
    if (Waiter->Critical)
        Waiter->SuspendPending = TRUE;
    else
        Waiter->State = Suspended;
    Create(Pass, 8, 8);
    Settle(3);
    End();
    HOST_CHECK(Waiter->State == Suspended);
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
