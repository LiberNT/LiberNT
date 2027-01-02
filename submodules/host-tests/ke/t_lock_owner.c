/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Priority of the threads that hold a resource, a fast mutex or a guarded mutex while others wait for it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ucontext.h>
#include "ntos/ke/dispatch.c"
#include "ntos/ke/schedule.c"
#include "ntos/ke/lockprim.c"
#include "ntos/ex/exresource.c"
#include <hostrt.h>

/* The kernel data and the leaves these files use live in other files */
PKPRCB KiProcessorBlock[MAXIMUM_PROCESSORS];
KAFFINITY_EX KeActiveProcessors = { KAFFINITY_EX_STATIC_GROUPS, KAFFINITY_EX_STATIC_GROUPS };
KAFFINITY KiHeteroPerformanceSet[KE_MAXIMUM_GROUPS];
ULONG KiProcessorSetWords = 1;
ULONG KeProcessorCount = 1;
ULONG KiCyclesPerClockQuantum = 1000;
volatile KSYSTEM_TIME KeTickCount;
BOOLEAN SmpDbgEnabled;

VOID FASTCALL KiGetNonParkedProcessorSet(KAFFINITY *NonParkedSet) { KiCopyProcessorSet(NonParkedSet, KeActiveProcessors.Bitmap); }
BOOLEAN NTAPI KeIsExecutingDpc(VOID) { return FALSE; }
BOOLEAN NTAPI MmIsSessionAddress(PVOID Address) { return FALSE; }

/*
 * Each thread is a coroutine: Run gives it the processor until it blocks, ends or reaches the point it was told to stop
 * at, so every order below is forced. No thread is on a ready queue; the test picks who runs.
 */
typedef enum { TaskIdle, TaskReady, TaskBlocked, TaskHeld, TaskDone } TASK_STATE;
typedef struct
{
    KTHREAD Thread;
    ucontext_t Context;
    TASK_STATE State;
    KIRQL Irql;
    PVOID Wait;
    LONG References;
    VOID (*Body)(VOID);
} TASK;

static KIPCR Pcr;
static KTHREAD MainThread;
static TASK Threads[8];
static UCHAR Stacks[RTL_NUMBER_OF(Threads)][128 * 1024] __attribute__((aligned(64)));
static TASK *Current;
static ucontext_t Cpu;
static BOOLEAN Publishing, Clearing, BeforeWait, BeforeSignal, BeforeSpin, AfterSpin;
static ERESOURCE Resource;
static FAST_MUTEX A __attribute__((aligned(512))), B __attribute__((aligned(512)));
static KGUARDED_MUTEX G __attribute__((aligned(512))), H __attribute__((aligned(512)));

static VOID Switch(TASK_STATE State)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL && !Current->Thread.ThreadLock && !Resource.SpinLock);
    Current->State = State;
    Current->Irql = KeGetCurrentIrql();
    swapcontext(&Current->Context, &Cpu);
}

static VOID StopAt(BOOLEAN *Point)
{
    if (*Point && Current && KeGetCurrentIrql() <= APC_LEVEL)
    {
        *Point = FALSE;
        Switch(TaskHeld);
    }
}

static VOID Enter(VOID)
{
    Current->Body();
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !Current->Thread.ThreadLock);
    Current->State = TaskDone;
}

static TASK *New(int Slot, SCHAR Priority, VOID (*Body)(VOID))
{
    TASK *t = &Threads[Slot];

    HOST_CHECK(t->State == TaskIdle || t->State == TaskDone);
    RtlZeroMemory(t, sizeof(*t));
    t->Thread.BasePriority = t->Thread.Priority = Priority;
    t->Thread.KernelApcDisable = -1;
    t->Thread.State = Waiting;
    t->Thread.QuantumReset = 6;
    KiSetThreadQuantum(&t->Thread, t->Thread.QuantumReset);
    t->State = TaskReady;
    t->Body = Body;
    getcontext(&t->Context);
    t->Context.uc_link = &Cpu;
    t->Context.uc_stack.ss_sp = Stacks[Slot];
    t->Context.uc_stack.ss_size = sizeof(Stacks[Slot]);
    makecontext(&t->Context, Enter, 0);
    return t;
}

static TASK *Pick(VOID)
{
    TASK *Best = NULL;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Threads); ++i)
        if (Threads[i].State == TaskReady && (!Best || Threads[i].Thread.Priority > Best->Thread.Priority))
            Best = &Threads[i];
    return Best;
}

static VOID Become(TASK *t)
{
    Current = t;
    Pcr.Prcb.CurrentThread = t ? &t->Thread : &MainThread;
    if (t)
        t->Thread.State = Running;
}

static VOID Leave(VOID)
{
    HOST_CHECK(!Pcr.Prcb.NextThread && !Pcr.Prcb.PrcbLock && !Pcr.Prcb.DeferredReadyListHead.Next);
    Current->Thread.State = Waiting;
    Become(NULL);
    HostIrql = PASSIVE_LEVEL;
}

static VOID Run(TASK *t)
{
    HOST_CHECK(t->State == TaskReady || t->State == TaskHeld);
    Become(t);
    HostIrql = t->Irql;
    swapcontext(&Cpu, &t->Context);
    Leave();
}

KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    KIRQL OldIrql;

    StopAt(&BeforeSpin);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HOST_CHECK(*SpinLock == 0);
    KxAcquireSpinLock(SpinLock);
    return OldIrql;
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL OldIrql)
{
    KxReleaseSpinLock(SpinLock);
    KeLowerIrql(OldIrql);
    StopAt(&AfterSpin);
}

UCHAR _interlockedbittestandreset(LONG volatile *Base, LONG Bit)
{
    StopAt(&BeforeSpin);
    return (UCHAR)((__atomic_fetch_and(Base, ~(1 << Bit), __ATOMIC_SEQ_CST) >> Bit) & 1);
}

PVOID _InterlockedExchangePointer(PVOID volatile *Target, PVOID Value)
{
    StopAt(&Publishing);
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}

/* The one that gives a mutex back comes right after its owner field was cleared */
LONG _InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange, LONG Comperand)
{
    if (Exchange == FM_LOCK_BIT && Comperand == 0)
        StopAt(&Clearing);
    __atomic_compare_exchange_n(Destination, &Comperand, Exchange, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Comperand;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { return ++CONTAINING_RECORD(Object, TASK, Thread)->References; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL && CONTAINING_RECORD(Object, TASK, Thread)->References > 0);
    return --CONTAINING_RECORD(Object, TASK, Thread)->References;
}

static VOID Wake(PDISPATCHER_HEADER Object)
{
    ULONG i;

    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    StopAt(&BeforeSignal);
    for (i = 0; i < RTL_NUMBER_OF(Threads); ++i)
    {
        if (Threads[i].State == TaskBlocked && Threads[i].Wait == Object)
        {
            Threads[i].Wait = NULL;
            Threads[i].State = TaskReady;
            return;
        }
    }
    ++Object->SignalState;
}

static VOID Wait(PDISPATCHER_HEADER Object)
{
    HOST_CHECK(KeGetCurrentIrql() <= APC_LEVEL);
    StopAt(&BeforeWait);
    if (Object->SignalState)
    {
        --Object->SignalState;
        return;
    }
    Current->Wait = Object;
    Switch(TaskBlocked);
    HOST_CHECK(Current->Wait == NULL);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    HOST_CHECK(WaitMode == KernelMode && !Alertable);
    Wait(Object);
    return STATUS_SUCCESS;
}

VOID FASTCALL KeWaitForGate(PKGATE Gate, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode)
{
    HOST_CHECK(WaitMode == KernelMode);
    Wait(&Gate->Header);
}

VOID NTAPI KeSetEventBoostPriority(PKEVENT Event, PKTHREAD *WaitingThread) { Wake(&Event->Header); }
VOID FASTCALL KeSignalGateBoostPriority(PKGATE Gate) { Wake(&Gate->Header); }
LONG NTAPI KeReleaseSemaphore(PKSEMAPHORE Semaphore, KPRIORITY Increment, LONG Adjustment, BOOLEAN InWait)
{
    while (Adjustment--)
        Wake(&Semaphore->Header);
    return 0;
}

enum { Fast, Unsafe, Try, Guarded, GuardedUnsafe, GuardedTry, Exclusive, Shared, Reader, Pointer, Storage, NoBoost };
static int Kind, Nested;

static VOID Acquire(int second)
{
    PFAST_MUTEX m = second ? &B : &A;
    if (Kind == Unsafe)
        _ExAcquireFastMutexUnsafe(m);
    else if (Kind <= Try)
        _ExAcquireFastMutex(m);
    else if (Kind == GuardedUnsafe)
        _KeAcquireGuardedMutexUnsafe(second ? &H : &G);
    else if (Kind <= GuardedTry)
        _KeAcquireGuardedMutex(second ? &H : &G);
    else if (Kind == Reader && Current != Threads)
        HOST_CHECK(ExpAcquireResourceShared(&Resource, TRUE, FALSE));
    else
        HOST_CHECK(ExAcquireResourceExclusiveLite(&Resource, TRUE));
}

static VOID Release(int second)
{
    if (Kind == Unsafe)
        _ExReleaseFastMutexUnsafe(second ? &B : &A);
    else if (Kind <= Try)
        _ExReleaseFastMutex(second ? &B : &A);
    else if (Kind == GuardedUnsafe)
        _KeReleaseGuardedMutexUnsafe(second ? &H : &G);
    else if (Kind <= GuardedTry)
        _KeReleaseGuardedMutex(second ? &H : &G);
    else
        ExReleaseResourceForThreadLite(&Resource, (ERESOURCE_THREAD)&Current->Thread);
}

static VOID Owner(VOID)
{
    ERESOURCE_THREAD name = (ERESOURCE_THREAD)&Current->Thread;
    if (Kind == Shared)
        HOST_CHECK(ExpAcquireResourceShared(&Resource, TRUE, FALSE));
    else if (Kind == Try)
        HOST_CHECK(_ExTryToAcquireFastMutex(&A));
    else if (Kind == GuardedTry)
        HOST_CHECK(_KeTryToAcquireGuardedMutex(&G));
    else
        Acquire(0);
    if (Kind == Storage || Kind == Pointer)
    {
        name = (Kind == Storage ? (ERESOURCE_THREAD)&A : (ERESOURCE_THREAD)&Current->Thread) | 3;
        ExSetResourceOwnerPointerEx(&Resource, (PVOID)name, Kind == Pointer ? FLAG_OWNER_POINTER_IS_THREAD : 0);
    }
    if (Nested)
        Acquire(1);
    Switch(TaskReady);
    if (Nested)
    {
        Release(1);
        Switch(TaskReady);
    }
    if (Kind == Storage || Kind == Pointer)
        ExReleaseResourceForThreadLite(&Resource, name);
    else
        Release(0);
}

static VOID Waiter(VOID)
{
    int second = Nested && Current == &Threads[2];

    Acquire(second);
    Switch(TaskReady);
    Release(second);
}

static VOID TryOnly(VOID)
{
    if (Kind <= Try)
        HOST_CHECK(!_ExTryToAcquireFastMutex(&A));
    else if (Kind <= GuardedTry)
        HOST_CHECK(!_KeTryToAcquireGuardedMutex(&G));
    else
        HOST_CHECK(!ExAcquireResourceExclusiveLite(&Resource, FALSE));
}

static VOID Busy(VOID) { HOST_CHECK(0); }

static TASK *Begin(int kind, int nested)
{
    TASK *owner;

    Kind = kind;
    Nested = nested;
    HOST_CHECK(ExInitializeResourceLite(&Resource) == STATUS_SUCCESS);
    ExInitializeFastMutex(&A);
    ExInitializeFastMutex(&B);
    _KeInitializeGuardedMutex(&G);
    _KeInitializeGuardedMutex(&H);
    if (kind == NoBoost)
        ExDisableResourceBoostLite(&Resource);
    owner = New(0, 8, Owner);
    Run(owner);
    return owner;
}

static VOID Finish(VOID)
{
    ULONG i;
    for (i = 0; i < RTL_NUMBER_OF(Threads); ++i)
    {
        TASK *t = &Threads[i];
        HOST_CHECK(t->State == TaskDone || t->State == TaskIdle);
        HOST_CHECK(!t->Thread.SpecialApcDisable);
        HOST_CHECK(!t->References && !t->Thread.ThreadLock && !t->Thread.PriorityFloorSummary);
        HOST_CHECK(t->Thread.Priority == t->Thread.BasePriority && !t->Thread.PriorityDecrement);
    }
    HOST_CHECK(!Publishing && !Clearing);
    HOST_CHECK(!BeforeSignal && !BeforeWait && !BeforeSpin && !AfterSpin);
    HOST_CHECK(!G.Owner && G.Count == 1 && !G.Gate.Header.SignalState);
    HOST_CHECK(!H.Owner && H.Count == 1 && !H.Gate.Header.SignalState);
    HOST_CHECK(!A.Owner && A.Count == 1 && !A.Event.Header.SignalState);
    HOST_CHECK(!B.Owner && B.Count == 1 && !B.Event.Header.SignalState);
    HOST_CHECK(!Resource.ActiveCount && !Resource.ActiveEntries);
    HOST_CHECK(!Resource.NumberOfExclusiveWaiters && !Resource.NumberOfSharedWaiters);
    HOST_CHECK(!Resource.WaiterPriority && !Resource.OwnerEntry.OwnerThread);
    HOST_CHECK(ExDeleteResourceLite(&Resource) == STATUS_SUCCESS);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees && IsListEmpty(&ExpSystemResourcesList));
}

static VOID Contend(int kind, int nested, int equal)
{
    int boost = kind != NoBoost && kind != Storage;
    int high = equal ? 12 : 20;
    TASK *owner = Begin(kind, nested);
    TASK *peer = kind == Shared ? New(4, 8, Owner) : NULL;
    TASK *low, *top, *busy;
    if (peer)
        Run(peer);
    low = New(1, 12, Waiter);
    Run(low);
    HOST_CHECK(low->State == TaskBlocked);
    HOST_CHECK(owner->Thread.Priority == (boost ? 12 : 8));
    Run(New(3, 20, TryOnly));
    HOST_CHECK(owner->Thread.Priority == (boost ? 12 : 8));
    top = New(2, high, Waiter);
    Run(top);
    HOST_CHECK(top->State == TaskBlocked);
    HOST_CHECK(owner->Thread.Priority == (!boost ? 8 : kind <= GuardedTry ? high : min(high, 15)));
    busy = New(5, 11, Busy);
    HOST_CHECK(Pick() == (boost ? owner : busy));
    busy->State = TaskDone;
    if (peer)
    {
        HOST_CHECK(peer->Thread.Priority == 15);
        Run(peer);
        HOST_CHECK(peer->Thread.Priority == 8 && owner->Thread.Priority == 15 && low->State == TaskBlocked);
    }
    Run(owner);
    if (nested)
    {
        HOST_CHECK(owner->Thread.Priority == 12 && top->State == TaskReady);
        Run(top);
        Run(top);
        Run(owner);
    }
    HOST_CHECK(owner->Thread.Priority == 8 && low->State == TaskReady);
    Run(low);
    if (kind <= GuardedTry && !nested && !equal)
        HOST_CHECK(low->Thread.Priority == 20);
    Run(low);
    if (!nested)
    {
        HOST_CHECK(top->State == TaskReady);
        Run(top);
        Run(top);
    }
    Finish();
}

static VOID Race(int kind, int cut)
{
    TASK *owner = Begin(kind, 0);
    TASK *first = New(1, 12, Waiter), *next;

    if (cut == 0)
    {
        Run(owner);
        Run(first);
        HOST_CHECK(first->State == TaskReady && first->Thread.Priority == 12);
        Run(first);
        Finish();
        return;
    }
    BeforeWait = cut == 1;
    Run(first);
    HOST_CHECK(owner->Thread.Priority == 12);
    BeforeSignal = cut == 2;
    Run(owner);
    HOST_CHECK(owner->Thread.Priority == 8);
    if (cut >= 4)
    {
        BeforeSpin = cut == 4;
        AfterSpin = cut == 5;
        Run(first);
        HOST_CHECK(first->State == TaskHeld);
    }
    if (cut > 1)
    {
        next = New(2, 20, Waiter);
        Run(next);
        if (kind <= GuardedTry)
        {
            HOST_CHECK((PVOID)(kind == Fast ? A.Owner : G.Owner) == &next->Thread);
            Run(next);
        }
        else
            HOST_CHECK(next->State == TaskBlocked);
        if (cut == 2)
            Run(owner);
    }
    Run(first);
    HOST_CHECK(first->State == TaskReady);
    if (kind == Exclusive && cut > 1)
        HOST_CHECK(first->Thread.Priority == 15);
    Run(first);
    if (kind == Exclusive && cut > 1)
    {
        Run(next);
        Run(next);
    }
    Finish();
}

static VOID Arrival(int kind, int cut)
{
    TASK *owner = Begin(kind, 0), *waiter = New(1, 20, Waiter);
    BeforeSpin = cut != 2;
    AfterSpin = cut == 2;
    if (!cut)
    {
        Run(owner);
        HOST_CHECK(owner->State == TaskHeld);
        Run(waiter);
        HOST_CHECK(owner->Thread.Priority == (kind <= GuardedTry ? 20 : 15) && waiter->State == TaskBlocked);
        Run(owner);
    }
    else
    {
        Run(waiter);
        HOST_CHECK(waiter->State == TaskHeld);
        Run(owner);
    }
    HOST_CHECK(owner->Thread.Priority == 8);
    Run(waiter);
    HOST_CHECK(waiter->State == TaskReady && waiter->Thread.Priority == 20);
    Run(waiter);
    Finish();
}

static VOID Underlying(VOID)
{
    TASK *owner = Begin(Exclusive, 0), *waiter = New(1, 20, Waiter);

    owner->Thread.Priority = 11;
    owner->Thread.PriorityDecrement = 3;
    Run(waiter);
    HOST_CHECK(owner->Thread.Priority == 15);
    Run(owner);
    HOST_CHECK(owner->Thread.Priority == 11 && owner->Thread.PriorityDecrement == 3);
    owner->Thread.Priority = 8;
    owner->Thread.PriorityDecrement = 0;
    Run(waiter);
    Run(waiter);
    Finish();
}

static VOID Saturated(VOID)
{
    TASK *owner = Begin(Fast, 0), *waiter = New(1, 20, Waiter);

    owner->Thread.PriorityFloorSummary = PRIORITY_MASK(20);
    owner->Thread.PriorityFloorCounts[19] = MAXUCHAR;
    owner->Thread.Priority = 20;
    Run(waiter);
    HOST_CHECK(owner->Thread.Priority == 20 && owner->Thread.PriorityFloorCounts[19] == MAXUCHAR);
    Run(owner);
    HOST_CHECK(owner->Thread.Priority == 20 && owner->Thread.PriorityFloorCounts[19] == MAXUCHAR);
    owner->Thread.PriorityFloorSummary = 0;
    owner->Thread.PriorityFloorCounts[19] = 0;
    owner->Thread.Priority = 8;
    Run(waiter);
    Run(waiter);
    Finish();
}

static VOID Turn(TASK *t, BOOLEAN Expired)
{
    KIRQL OldIrql;

    Become(t);
    KiSetThreadQuantum(&t->Thread, Expired ? 0 : t->Thread.QuantumReset);
    KeRaiseIrql(SYNCH_LEVEL, &OldIrql);
    KiAdjustQuantumThread(&t->Thread);
    KeLowerIrql(OldIrql);
    HOST_CHECK(!t->Thread.ThreadLock && KiGetThreadQuantum(&t->Thread) > 0);
    Leave();
}

static VOID Expire(VOID)
{
    TASK *owner = Begin(Fast, 0), *waiter = New(1, 20, Waiter);

    Run(waiter);
    Turn(owner, FALSE);
    Turn(owner, TRUE);
    HOST_CHECK(owner->Thread.Priority == 20);
    Run(owner);
    Run(waiter);
    Run(waiter);
    Finish();

    owner = Begin(Exclusive, 0);
    waiter = New(1, 12, Waiter);
    Run(waiter);
    HOST_CHECK(owner->Thread.Priority == 12);
    Turn(owner, TRUE);
    HOST_CHECK(owner->Thread.Priority == 8 && !owner->Thread.PriorityDecrement);
    Run(owner);
    Run(waiter);
    Run(waiter);
    Finish();
}

static VOID LostWake(int kind, int cut)
{
    TASK *owner = Begin(kind, 0), *first = New(1, 20, Waiter), *next;
    Run(first);
    BeforeSignal = cut == 0;
    Run(owner);
    next = New(2, 8, Waiter);
    Run(next);
    HOST_CHECK((PVOID)(kind == Fast ? A.Owner : G.Owner) == &next->Thread && next->Thread.Priority == 20);
    if (!cut)
        Run(owner);
    Run(first);
    HOST_CHECK(first->State == TaskBlocked && next->Thread.Priority == 20);
    Run(next);
    HOST_CHECK(next->Thread.Priority == 8 && first->State == TaskReady);
    Run(first);
    Run(first);
    Finish();
}

static VOID Convert(VOID)
{
    TASK *owner = Begin(Reader, 0), *reader = New(1, 20, Waiter), *writer;
    Run(reader);
    Kind = Exclusive;
    writer = New(2, 12, Waiter);
    Run(writer);
    HOST_CHECK(owner->Thread.Priority == 15);
    Become(owner);
    ExConvertExclusiveToSharedLite(&Resource);
    Leave();
    HOST_CHECK(owner->Thread.Priority == 12 && reader->State == TaskReady);
    Run(reader);
    HOST_CHECK(owner->Thread.Priority == 12 && writer->State == TaskBlocked);
    Run(reader);
    Run(owner);
    Run(writer);
    Run(writer);
    Finish();
}

/* An owner renamed while others wait keeps its priority only when the new name is that of a thread */
static VOID Renamed(BOOLEAN IsThread)
{
    TASK *owner = Begin(Exclusive, 0), *waiter = New(1, 12, Waiter);
    PVOID name = (PVOID)((ERESOURCE_THREAD)(IsThread ? (PVOID)&owner->Thread : (PVOID)&A) | 3);

    Run(waiter);
    HOST_CHECK(owner->Thread.Priority == 12);
    Become(owner);
    ExSetResourceOwnerPointerEx(&Resource, name, IsThread ? FLAG_OWNER_POINTER_IS_THREAD : 0);
    HOST_CHECK(owner->Thread.Priority == (IsThread ? 12 : 8) && owner->References == IsThread);
    ExReleaseResourceForThreadLite(&Resource, (ERESOURCE_THREAD)name);
    HOST_CHECK(owner->Thread.Priority == 8 && !owner->References && waiter->State == TaskReady);
    Leave();
    owner->State = TaskDone;
    Run(waiter);
    Run(waiter);
    Finish();
}

static VOID Publication(int kind)
{
    TASK *owner, *waiter;

    Publishing = 1;
    owner = Begin(kind, 0);
    HOST_CHECK(owner->State == TaskHeld);
    waiter = New(1, 20, Waiter);
    Run(waiter);
    HOST_CHECK(owner->Thread.Priority == 8 && waiter->State == TaskBlocked);
    Run(owner);
    HOST_CHECK(owner->Thread.Priority == 20);
    Run(owner);
    HOST_CHECK(owner->Thread.Priority == 8);
    Run(waiter);
    Run(waiter);
    Finish();
}

static VOID ClearingOwner(int kind)
{
    TASK *owner = Begin(kind, 0), *waiter = New(1, 20, Waiter);

    Clearing = 1;
    Run(owner);
    HOST_CHECK(owner->State == TaskHeld);
    Run(waiter);
    HOST_CHECK(owner->Thread.Priority == 8 && waiter->State == TaskBlocked);
    Run(owner);
    HOST_CHECK(owner->Thread.Priority == 8);
    Run(waiter);
    Run(waiter);
    Finish();
}

static VOID MutexRaces(int kind)
{
    int cut;

    Contend(kind, 1, 0);
    Contend(kind, 1, 1);
    for (cut = 0; cut != 5; ++cut)
        Race(kind, cut);
    for (cut = 1; cut != 3; ++cut)
        Arrival(kind, cut);
    LostWake(kind, 0);
    LostWake(kind, 1);
    Publication(kind);
    ClearingOwner(kind);
}

int main(VOID)
{
    int kind, cut;

    Pcr.Self = (PVOID)&Pcr;
    Pcr.CurrentPrcb = &Pcr.Prcb;
    for (kind = 0; kind < MAXIMUM_PRIORITY; ++kind)
        InitializeListHead(&Pcr.Prcb.DispatcherReadyListHead[kind]);
    KiProcessorBlock[0] = &Pcr.Prcb;
    KiAddProcessorToSet(KeActiveProcessors.Bitmap, 0);
    KeNumberProcessors = 1;
    HostUseProcessorBlock(&Pcr);
    Become(NULL);
    ExpResourceInitialization();

    for (kind = Fast; kind <= NoBoost; ++kind)
        Contend(kind, 0, 0);
    for (cut = 0; cut != 6; ++cut)
        Race(Exclusive, cut);
    for (cut = 0; cut != 3; ++cut)
        Arrival(Exclusive, cut);
    Underlying();
    Saturated();
    Expire();
    Convert();
    Renamed(TRUE);
    Renamed(FALSE);
    MutexRaces(Fast);
    MutexRaces(Guarded);
    return HOST_CHECK_DONE();
}
