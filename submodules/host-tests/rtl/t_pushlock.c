/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Push lock exclusion, wake-ups and spin hand-off under concurrent load, and the priority of the threads that
 *              hold a resource, a fast mutex or a guarded mutex
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifdef LOCK_OWNER_TEST

#include <stdint.h>
#include <string.h>
#include <ucontext.h>
#include <hostcheck.h>

unsigned HostChecks, HostCheckFailures;

#define ASSERT(e) do { if (!(e)) { HOST_CHECK_MSG(FALSE, "ASSERT(%s)", #e); abort(); } HOST_CHECK(TRUE); } while (0)
#define C_ASSERT(e) _Static_assert((e), #e)
#define ASSERT_IRQL_LESS_OR_EQUAL(i) ASSERT(KeGetCurrentIrql() <= (i))
#define DECLSPEC_NOINLINE
#define FORCEINLINE static inline
#define NTAPI
#define FASTCALL
#define IN
#define OUT
#define _In_
#define _Inout_
#define _Out_
#define _In_opt_
#define TRUE 1
#define FALSE 0
#define VOID void
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define LOW_REALTIME_PRIORITY 16
#define HIGH_PRIORITY 31
#define MAXUCHAR 255
#define PRIORITY_MASK(p) (1u << (p))
#define BitScanReverse(p, m) (*(p) = 31 - __builtin_clz(m))
#define min(x,y) ((x) < (y) ? (x) : (y))
#define max(x,y) ((x) > (y) ? (x) : (y))
#define MM_SYSTEM_RANGE_START ((void *)UINTPTR_MAX)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define RtlCopyMemory memcpy
#define ReadAcquire(p) (*(p))
#define ReadPointerAcquire(p) (*(p))
#define InterlockedExchangePointer(p,v) (BeforePublish(), __atomic_exchange_n(p,v,__ATOMIC_SEQ_CST))
#define ReadNoFence(p) (*(p))
#define ReadNoFence8(p) (*(p))
#define ReadAcquire8(p) (*(p))
#define WritePointerRelease(p,v) (BeforeChange(), *(p) = (v), AfterClear())
#define WriteRelease(p,v) (*(p) = (v))
#define KxSpinLockOwnerValue() 1
#define ReadULongPtrNoFence(p) __atomic_load_n(p, __ATOMIC_RELAXED)
#define InterlockedBitTestAndReset(p,b) (BeforeChange(), __atomic_fetch_and(p, ~(1 << (b)), __ATOMIC_SEQ_CST) & (1 << (b)))
#define InterlockedExchangeAdd(p,v) (BeforeChange(), __atomic_fetch_add(p,v,__ATOMIC_SEQ_CST))
#define InterlockedIncrement(p) __atomic_add_fetch(p,1,__ATOMIC_SEQ_CST)
#define DPRINT1(...) HOST_CHECK(0)
#define KeBugCheckEx(...) abort()
#define ExRaiseStatus(s) abort()
#define ExAllocatePoolZero(t,n,k) calloc(1,n)
#define ExFreePoolWithTag(p,k) free(p)
#define KeIsExecutingDpc() FALSE
#define YieldProcessor() ((void)0)
#define KeNumberProcessors 1
#define ResourceOwnedExclusive 0x80
#define ResourceNeverExclusive 0x10
#define ResourceReleaseByOtherThread 0x20
#define ResourceHasDisabledPriorityBoost 8
#define FLAG_OWNER_POINTER_IS_THREAD 1
#define GM_LOCK_BIT 1
#define GM_LOCK_BIT_V 0
#define GM_LOCK_WAITER_WOKEN 2
#define GM_LOCK_WAITER_INC 4
#define FM_LOCK_BIT 1
#define FM_LOCK_BIT_V 0
#define FM_LOCK_WAITER_WOKEN 2
#define FM_LOCK_WAITER_INC 4
#define MAXLONG INT32_MAX
#define MAXULONG UINT32_MAX
#define IO_NO_INCREMENT 0

typedef int BOOLEAN, LONG, *PLONG, NTSTATUS, KPRIORITY, KIRQL, *PKIRQL, KSPIN_LOCK, *PKSPIN_LOCK;
typedef unsigned ULONG;
typedef unsigned short USHORT;
typedef unsigned char UCHAR;
typedef signed char CHAR, SCHAR, *PCHAR;
typedef uintptr_t ULONG_PTR, ERESOURCE_THREAD;
typedef void *PVOID, *PTEB;
typedef struct { int Tokens; } KEVENT, *PKEVENT, KSEMAPHORE, *PKSEMAPHORE;
typedef struct { ERESOURCE_THREAD OwnerThread; ULONG OwnerReferenced, OwnerCount, TableSize; } OWNER_ENTRY, *POWNER_ENTRY;
typedef struct
{
    KSPIN_LOCK SpinLock;
    union { USHORT Flag; struct { UCHAR Low, WaiterPriority; }; };
    LONG ActiveCount;
    ULONG ActiveEntries, NumberOfExclusiveWaiters, NumberOfSharedWaiters, ContentionCount;
    OWNER_ENTRY OwnerEntry;
    POWNER_ENTRY OwnerTable;
    PKEVENT ExclusiveWaiters;
    PKSEMAPHORE SharedWaiters;
} ERESOURCE, *PERESOURCE;
typedef struct { LONG Count; PVOID Owner; ULONG Contention; KEVENT Event; ULONG OldIrql; } FAST_MUTEX, *PFAST_MUTEX;
enum { PASSIVE_LEVEL, APC_LEVEL, DISPATCH_LEVEL, SYNCH_LEVEL };
enum { Executive, WrGuardedMutex, WrMutex, KernelMode, SynchronizationEvent };
enum { STATUS_SUCCESS, STATUS_TIMEOUT };
enum { Idle, Ready, Blocked, Held, Done, Standby };
typedef struct _KTHREAD
{
    KSPIN_LOCK ThreadLock;
    KPRIORITY Priority, BasePriority;
    unsigned PriorityChanges;
    CHAR DecayBoost;
    LONG SpecialApcDisable;
    LONG PriorityDecrement, CombinedApcDisable, DisableBoost, References;
    ULONG PriorityFloorSummary;
    UCHAR PriorityFloorCounts[32];
    PTEB Teb;
    ucontext_t Context;
    int State, SavedIrql, DisableQuantum, NextProcessor;
    PKEVENT Wait;
    void (*Body)(void);
} KTHREAD, *PKTHREAD;

typedef struct { LONG Count; PKTHREAD Owner; ULONG Contention; KEVENT Gate; LONG SpecialApcDisable; } KGUARDED_MUTEX, *PKGUARDED_MUTEX;
static _Alignas(512) KGUARDED_MUTEX G, H;
static KTHREAD Threads[8];
static _Alignas(16) unsigned char Stacks[RTL_NUMBER_OF(Threads)][65536];
static PKTHREAD Current;
static ucontext_t Cpu;
static KIRQL Irql;
static int Publishing, Clearing;
static int Locks, ExpTimeout, ExResourceStrict, BeforeWait, BeforeSignal, BeforeSpin, AfterSpin;
static ULONG ExpResourceTimeoutCount = 100;
static ERESOURCE Resource;
static _Alignas(512) FAST_MUTEX A;
static _Alignas(512) FAST_MUTEX B;

static LONG InterlockedCompareExchange(volatile LONG *p, LONG value, LONG old)
{
    __atomic_compare_exchange_n(p, &old, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return old;
}

static void Switch(int state)
{
    HOST_CHECK(!Locks && Irql < DISPATCH_LEVEL);
    Current->State = state;
    Current->SavedIrql = Irql;
    swapcontext(&Current->Context, &Cpu);
}

static void Enter(void)
{
    Current->Body();
    HOST_CHECK(!Locks && !Irql);
    Current->State = Done;
}

static PKTHREAD New(int slot, int priority, void (*body)(void))
{
    PKTHREAD t = &Threads[slot];

    HOST_CHECK(t->State == Idle || t->State == Done);
    memset(t, 0, sizeof(*t));
    t->BasePriority = t->Priority = priority;
    t->CombinedApcDisable = -1;
    t->State = Ready;
    t->Body = body;
    getcontext(&t->Context);
    t->Context.uc_link = &Cpu;
    t->Context.uc_stack.ss_sp = Stacks[slot];
    t->Context.uc_stack.ss_size = sizeof(Stacks[slot]);
    makecontext(&t->Context, Enter, 0);
    return t;
}

static PKTHREAD Pick(void)
{
    PKTHREAD best = NULL;
    unsigned i;

    for (i = 0; i < RTL_NUMBER_OF(Threads); ++i)
        if (Threads[i].State == Ready && (!best || Threads[i].Priority > best->Priority))
            best = &Threads[i];
    return best;
}

static void Run(PKTHREAD t)
{
    HOST_CHECK(t->State == Ready || t->State == Held);
    Current = t;
    Irql = t->SavedIrql;
    swapcontext(&Cpu, &t->Context);
    Current = NULL;
    Irql = 0;
}

static PKTHREAD KeGetCurrentThread(void) { return Current; }
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeRaiseIrql(KIRQL next, PKIRQL old) { HOST_CHECK(next >= Irql); *old = Irql; Irql = next; }
static void KeLowerIrql(KIRQL next) { HOST_CHECK(next <= Irql); Irql = next; }
static void BeforeChange(void)
{
    if (BeforeSpin)
    {
        BeforeSpin = 0;
        Switch(Held);
    }
}
static void BeforePublish(void)
{
    if (Publishing)
    {
        Publishing = 0;
        Switch(Held);
    }
}
static void AfterClear(void)
{
    if (Clearing)
    {
        Clearing = 0;
        Switch(Held);
    }
}
static void KeAcquireSpinLock(PKSPIN_LOCK lock, PKIRQL old)
{
    BeforeChange();
    KeRaiseIrql(DISPATCH_LEVEL, old);
    HOST_CHECK(!*lock && !Locks);
    *lock = 1;
    ++Locks;
}
static void KeReleaseSpinLock(PKSPIN_LOCK lock, KIRQL old)
{
    HOST_CHECK(*lock && Locks == 1 && Irql == DISPATCH_LEVEL);
    *lock = 0;
    --Locks;
    KeLowerIrql(old);
    if (AfterSpin)
    {
        AfterSpin = 0;
        Switch(Held);
    }
}

static KIRQL KiEnterDispatcher(void)
{
    KIRQL old;
    KeRaiseIrql(SYNCH_LEVEL, &old);
    return old;
}
static void KiExitDispatcher(KIRQL old) { HOST_CHECK(Irql == SYNCH_LEVEL); KeLowerIrql(old); }
static void KiAcquireThreadLock(PKTHREAD t)
{
    HOST_CHECK(Irql == SYNCH_LEVEL && !t->ThreadLock && t->State != Done);
    t->ThreadLock = 1;
    ++Locks;
}
static void KiReleaseThreadLock(PKTHREAD t)
{
    HOST_CHECK(t->ThreadLock && Irql == SYNCH_LEVEL);
    t->ThreadLock = 0;
    --Locks;
}
static void ObReferenceObject(PKTHREAD t) { ASSERT(t); ++t->References; }
static void ObDereferenceObject(PKTHREAD t) { HOST_CHECK(!Locks && t->References > 0); --t->References; }

#define KeAcquireSpinLockAtDpcLevel(p) do { HOST_CHECK(Locks == 1 && !*(p)); *(p) = 1; ++Locks; } while (0)
#define KeReleaseSpinLockFromDpcLevel(p) do { HOST_CHECK(Locks == 2 && *(p)); *(p) = 0; --Locks; } while (0)
#define KiSetThreadQuantum(t,q) HOST_CHECK((t)->ThreadLock)
#include "floors.h"

static void KiSetPriorityThread(PKTHREAD t, KPRIORITY p)
{
    HOST_CHECK(t->ThreadLock && Irql == SYNCH_LEVEL && p >= 1 && p <= HIGH_PRIORITY);
    t->Priority = KiApplyPriorityFloor(t, p);
    ++t->PriorityChanges;
}
static void KeBoostPriorityThread(PKTHREAD t, int increment) { t->Priority = t->BasePriority + increment; }
static void KeInitializeEvent(PKEVENT e, int type, int state) { e->Tokens = state; }
static void KeInitializeSemaphore(PKSEMAPHORE s, LONG n, LONG limit) { s->Tokens = n; }
static void Wake(PKEVENT e)
{
    unsigned i;
    HOST_CHECK(!Locks && Irql <= APC_LEVEL);
    if (BeforeSignal)
    {
        BeforeSignal = 0;
        Switch(Held);
    }
    for (i = 0; i < RTL_NUMBER_OF(Threads); ++i)
    {
        PKTHREAD t = &Threads[i];
        if (t->State == Blocked && t->Wait == e)
        {
            t->Wait = NULL;
            t->State = Ready;
            return;
        }
    }
    ++e->Tokens;
}
static void KeSetEventBoostPriority(PKEVENT e, void *thread) { Wake(e); }
static void KeReleaseSemaphore(PKEVENT s, int inc, ULONG n, int wait) { while (n--) Wake(s); }
static NTSTATUS KeWaitForSingleObject(PVOID object, int reason, int mode, int alert, void *timeout)
{
    PKEVENT e = object;
    HOST_CHECK(!Locks && Irql <= APC_LEVEL && mode == KernelMode && !alert);
    if (BeforeWait)
    {
        BeforeWait = 0;
        Switch(Held);
    }
    if (e->Tokens)
        --e->Tokens;
    else
    {
        Current->Wait = e;
        Switch(Blocked);
        HOST_CHECK(Current->Wait == NULL);
    }
    return STATUS_SUCCESS;
}

typedef struct { PKTHREAD CurrentThread, NextThread; ULONG Number; } KPRCB, *PKPRCB;
static KPRCB Prcb;
static int Expired;
static PKPRCB KeGetCurrentPrcb(void) { return &Prcb; }
#define WAIT_QUANTUM_DECREMENT 1
static BOOLEAN KiDecrementThreadQuantum(PKTHREAD t, int adjustment)
{
    HOST_CHECK(t->ThreadLock);
    return Expired;
}
static void KiAcquirePrcbLock(PKPRCB p) { HOST_CHECK(Irql == SYNCH_LEVEL); ++Locks; }
static void KiReleasePrcbLock(PKPRCB p) { HOST_CHECK(Locks); --Locks; }
static PKTHREAD KiSelectReadyThread(KPRIORITY priority, PKPRCB p)
{
    HOST_CHECK(p->CurrentThread->Priority == priority);
    return NULL;
}
#include "quantum.h"
#define KeWaitForGate(g,r,m) KeWaitForSingleObject(g,r,m,FALSE,NULL)
static void KeSignalGateBoostPriority(PKEVENT g) { Wake(g); }
#define KiEnterGuardedRegionThread(t) (--(t)->SpecialApcDisable)
#define KiLeaveGuardedRegionThread(t) (++(t)->SpecialApcDisable)
#include "fast.h"
#include "guarded.h"
#include "inline.h"
#include "resources.h"

enum { Fast, Unsafe, Try, Guarded, GuardedUnsafe, GuardedTry, Exclusive, Shared, Reader, Pointer, Storage, Disabled };
static int Kind, Nested;

static void Acquire(int second)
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

static void Release(int second)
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
        ExReleaseResourceForThreadLite(&Resource, (uintptr_t)Current);
}

static void Owner(void)
{
    ERESOURCE_THREAD name = (uintptr_t)Current;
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
        name = (Kind == Storage ? (uintptr_t)&A : (uintptr_t)Current) | 3;
        ExSetResourceOwnerPointerEx(&Resource, (PVOID)name, Kind == Pointer ? FLAG_OWNER_POINTER_IS_THREAD : 0);
    }
    if (Nested)
        Acquire(1);
    Switch(Ready);
    if (Nested)
    {
        Release(1);
        Switch(Ready);
    }
    if (Kind == Storage || Kind == Pointer)
        ExReleaseResourceForThreadLite(&Resource, name);
    else
        Release(0);
}

static void Waiter(void)
{
    int second = Nested && Current == &Threads[2];

    Acquire(second);
    Switch(Ready);
    Release(second);
}

static void TryOnly(void)
{
    if (Kind <= Try)
        HOST_CHECK(!_ExTryToAcquireFastMutex(&A));
    else if (Kind <= GuardedTry)
        HOST_CHECK(!_KeTryToAcquireGuardedMutex(&G));
    else
        HOST_CHECK(!ExAcquireResourceExclusiveLite(&Resource, FALSE));
}

static void Busy(void) { HOST_CHECK(0); }

static PKTHREAD Begin(int kind, int nested)
{
    PKTHREAD owner;

    Kind = kind;
    Nested = nested;
    memset(&Resource, 0, sizeof(Resource));
    memset(&A, 0, sizeof(A));
    memset(&B, 0, sizeof(B));
    memset(&G, 0, sizeof(G));
    memset(&H, 0, sizeof(H));
    A.Count = B.Count = G.Count = H.Count = 1;
    if (kind == Disabled)
        ExDisableResourceBoostLite(&Resource);
    owner = New(0, 8, Owner);
    Run(owner);
    return owner;
}

static void Finish(void)
{
    unsigned i;
    for (i = 0; i < RTL_NUMBER_OF(Threads); ++i)
    {
        PKTHREAD t = &Threads[i];
        HOST_CHECK(t->State == Done || t->State == Idle);
        HOST_CHECK(!t->SpecialApcDisable);
        HOST_CHECK(!t->References && !t->ThreadLock && !t->PriorityFloorSummary);
        HOST_CHECK(t->Priority == t->BasePriority && !t->PriorityDecrement);
    }
    HOST_CHECK(!Publishing && !Clearing);
    HOST_CHECK(!Locks && !BeforeSignal && !BeforeWait && !BeforeSpin && !AfterSpin);
    HOST_CHECK(!G.Owner && G.Count == 1 && !G.Gate.Tokens);
    HOST_CHECK(!H.Owner && H.Count == 1 && !H.Gate.Tokens);
    HOST_CHECK(!A.Owner && A.Count == 1 && !A.Event.Tokens);
    HOST_CHECK(!B.Owner && B.Count == 1 && !B.Event.Tokens);
    HOST_CHECK(!Resource.ActiveCount && !Resource.ActiveEntries);
    HOST_CHECK(!Resource.NumberOfExclusiveWaiters && !Resource.NumberOfSharedWaiters);
    HOST_CHECK(!Resource.WaiterPriority && !Resource.OwnerEntry.OwnerThread);
    ExpFreeOwnerTables(Resource.OwnerTable);
    free(Resource.ExclusiveWaiters);
    free(Resource.SharedWaiters);
}

static void Contend(int kind, int nested, int equal)
{
    int boost = kind != Disabled && kind != Storage;
    int high = equal ? 12 : 20;
    PKTHREAD owner = Begin(kind, nested);
    PKTHREAD peer = kind == Shared ? New(4, 8, Owner) : NULL;
    PKTHREAD low, top, busy;
    if (peer)
        Run(peer);
    low = New(1, 12, Waiter);
    Run(low);
    HOST_CHECK(low->State == Blocked);
    HOST_CHECK(owner->Priority == (boost ? 12 : 8));
    Run(New(3, 20, TryOnly));
    HOST_CHECK(owner->Priority == (boost ? 12 : 8));
    top = New(2, high, Waiter);
    Run(top);
    HOST_CHECK(top->State == Blocked);
    HOST_CHECK(owner->Priority == (!boost ? 8 : kind <= GuardedTry ? high : min(high, 15)));
    busy = New(5, 11, Busy);
    HOST_CHECK(Pick() == (boost ? owner : busy));
    busy->State = Done;
    if (peer)
    {
        HOST_CHECK(peer->Priority == 15);
        Run(peer);
        HOST_CHECK(peer->Priority == 8 && owner->Priority == 15 && low->State == Blocked);
    }
    Run(owner);
    if (nested)
    {
        HOST_CHECK(owner->Priority == 12 && top->State == Ready);
        Run(top);
        Run(top);
        Run(owner);
    }
    HOST_CHECK(owner->Priority == 8 && low->State == Ready);
    Run(low);
    if (kind <= GuardedTry && !nested && !equal)
        HOST_CHECK(low->Priority == 20);
    Run(low);
    if (!nested)
    {
        HOST_CHECK(top->State == Ready);
        Run(top);
        Run(top);
    }
    Finish();
}

static void Race(int kind, int cut)
{
    PKTHREAD owner = Begin(kind, 0);
    PKTHREAD first = New(1, 12, Waiter), next;

    if (cut == 0)
    {
        Run(owner);
        Run(first);
        HOST_CHECK(first->State == Ready && first->Priority == 12);
        Run(first);
        Finish();
        return;
    }
    BeforeWait = cut == 1;
    Run(first);
    HOST_CHECK(owner->Priority == 12);
    BeforeSignal = cut == 2;
    Run(owner);
    HOST_CHECK(owner->Priority == 8);
    if (cut >= 4)
    {
        BeforeSpin = cut == 4;
        AfterSpin = cut == 5;
        Run(first);
        HOST_CHECK(first->State == Held);
    }
    if (cut > 1)
    {
        next = New(2, 20, Waiter);
        Run(next);
        if (kind <= GuardedTry)
        {
            HOST_CHECK((kind == Fast ? A.Owner : G.Owner) == next);
            Run(next);
        }
        else
            HOST_CHECK(next->State == Blocked);
        if (cut == 2)
            Run(owner);
    }
    Run(first);
    HOST_CHECK(first->State == Ready);
    if (kind == Exclusive && cut > 1)
        HOST_CHECK(first->Priority == 15);
    Run(first);
    if (kind == Exclusive && cut > 1)
    {
        Run(next);
        Run(next);
    }
    Finish();
}

static void Arrival(int kind, int cut)
{
    PKTHREAD owner = Begin(kind, 0), waiter = New(1, 20, Waiter);
    BeforeSpin = cut != 2;
    AfterSpin = cut == 2;
    if (!cut)
    {
        Run(owner);
        HOST_CHECK(owner->State == Held);
        Run(waiter);
        HOST_CHECK(owner->Priority == (kind <= GuardedTry ? 20 : 15) && waiter->State == Blocked);
        Run(owner);
    }
    else
    {
        Run(waiter);
        HOST_CHECK(waiter->State == Held);
        Run(owner);
    }
    HOST_CHECK(owner->Priority == 8);
    Run(waiter);
    HOST_CHECK(waiter->State == Ready && waiter->Priority == 20);
    Run(waiter);
    Finish();
}

static void Underlying(void)
{
    PKTHREAD owner = Begin(Exclusive, 0), waiter = New(1, 20, Waiter);

    owner->Priority = 11;
    owner->PriorityDecrement = 3;
    Run(waiter);
    HOST_CHECK(owner->Priority == 15);
    Run(owner);
    HOST_CHECK(owner->Priority == 11 && owner->PriorityDecrement == 3);
    owner->Priority = 8;
    owner->PriorityDecrement = 0;
    Run(waiter);
    Run(waiter);
    Finish();
}

static void Saturated(void)
{
    PKTHREAD owner = Begin(Fast, 0), waiter = New(1, 20, Waiter);

    owner->PriorityFloorSummary = PRIORITY_MASK(20);
    owner->PriorityFloorCounts[19] = MAXUCHAR;
    owner->Priority = 20;
    Run(waiter);
    HOST_CHECK(owner->Priority == 20 && owner->PriorityFloorCounts[19] == MAXUCHAR);
    Run(owner);
    HOST_CHECK(owner->Priority == 20 && owner->PriorityFloorCounts[19] == MAXUCHAR);
    owner->PriorityFloorSummary = 0;
    owner->PriorityFloorCounts[19] = 0;
    owner->Priority = 8;
    Run(waiter);
    Run(waiter);
    Finish();
}

static void Turn(void)
{
    Prcb.CurrentThread = Current;
    Irql = SYNCH_LEVEL;
    KiAdjustQuantumThread(Current);
    HOST_CHECK(!Locks && !Current->ThreadLock);
    Irql = APC_LEVEL;
}

static void Expire(void)
{
    PKTHREAD owner = Begin(Fast, 0), waiter = New(1, 20, Waiter);
    Run(waiter);
    Current = owner;
    Expired = FALSE;
    Turn();
    Expired = TRUE;
    Turn();
    HOST_CHECK(owner->Priority == 20);
    Current = NULL;
    Run(owner);
    Run(waiter);
    Run(waiter);
    Finish();

    owner = Begin(Exclusive, 0);
    waiter = New(1, 12, Waiter);
    Run(waiter);
    Current = owner;
    Turn();
    HOST_CHECK(owner->Priority == 8 && !owner->PriorityDecrement);
    Current = NULL;
    Run(owner);
    Run(waiter);
    Run(waiter);
    Finish();
}

static void LostWake(int kind, int cut)
{
    PKTHREAD owner = Begin(kind, 0), first = New(1, 20, Waiter), next;
    Run(first);
    BeforeSignal = cut == 0;
    Run(owner);
    next = New(2, 8, Waiter);
    Run(next);
    HOST_CHECK((kind == Fast ? A.Owner : G.Owner) == next && next->Priority == 20);
    if (!cut)
        Run(owner);
    Run(first);
    HOST_CHECK(first->State == Blocked && next->Priority == 20);
    Run(next);
    HOST_CHECK(next->Priority == 8 && first->State == Ready);
    Run(first);
    Run(first);
    Finish();
}

static void Convert(void)
{
    PKTHREAD owner = Begin(Reader, 0), reader = New(1, 20, Waiter), writer;
    Run(reader);
    Kind = Exclusive;
    writer = New(2, 12, Waiter);
    Run(writer);
    HOST_CHECK(owner->Priority == 15);
    Current = owner;
    ExConvertExclusiveToSharedLite(&Resource);
    Current = NULL;
    HOST_CHECK(owner->Priority == 12 && reader->State == Ready);
    Run(reader);
    HOST_CHECK(owner->Priority == 12 && writer->State == Blocked);
    Run(reader);
    Run(owner);
    Run(writer);
    Run(writer);
    Finish();
}

static void Publication(int kind)
{
    PKTHREAD owner, waiter;

    Publishing = 1;
    owner = Begin(kind, 0);
    HOST_CHECK(owner->State == Held);
    waiter = New(1, 20, Waiter);
    Run(waiter);
    HOST_CHECK(owner->Priority == 8 && waiter->State == Blocked);
    Run(owner);
    HOST_CHECK(owner->Priority == 20);
    Run(owner);
    HOST_CHECK(owner->Priority == 8);
    Run(waiter);
    Run(waiter);
    Finish();
}

static void ClearingOwner(int kind)
{
    PKTHREAD owner = Begin(kind, 0), waiter = New(1, 20, Waiter);

    Clearing = 1;
    Run(owner);
    HOST_CHECK(owner->State == Held);
    Run(waiter);
    HOST_CHECK(owner->Priority == 8 && waiter->State == Blocked);
    Run(owner);
    HOST_CHECK(owner->Priority == 8);
    Run(waiter);
    Run(waiter);
    Finish();
}

static void MutexRaces(int kind)
{
    int cut;

    Contend(kind, 1, 0);
    Contend(kind, 1, 1);
    for (cut = 0; cut != 5; ++cut)
        Race(kind, cut);
    for (cut = 0; cut != 3; ++cut)
        Arrival(kind, cut);
    LostWake(kind, 0);
    LostWake(kind, 1);
    Publication(kind);
    ClearingOwner(kind);
}

int main(void)
{
    int kind, cut;

    for (kind = Fast; kind <= Disabled; ++kind)
        Contend(kind, 0, 0);
    for (cut = 0; cut != 6; ++cut)
        Race(Exclusive, cut);
    for (cut = 0; cut != 3; ++cut)
        Arrival(Exclusive, cut);
    Underlying();
    Saturated();
    Expire();
    Convert();
    MutexRaces(Fast);
    MutexRaces(Guarded);
    return HOST_CHECK_DONE();
}

#else

#include <errno.h>
#include <sched.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "pushlock/ntoskrnl.h"

#define PL_MAX_THREADS 16

unsigned long PushLockAsserts;
unsigned long GateWaits;
ULONG KeNumberProcessors;
extern ULONG ExPushLockSpinCount;
void (*HostYieldHook)(void);
static unsigned long Checks, Failures;
static ULONG Yields, ReleaseAt;
static EX_PUSH_LOCK Held;

#define CHECK(c) do { __atomic_fetch_add(&Checks, 1, __ATOMIC_RELAXED); if (!(c)) { __atomic_fetch_add(&Failures, 1, __ATOMIC_RELAXED); fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint64_t NowNs(void)
{
    struct timespec Time;

    clock_gettime(CLOCK_MONOTONIC, &Time);
    return (uint64_t)Time.tv_sec * 1000000000ull + (uint64_t)Time.tv_nsec;
}

static void WaitSignaled(HOST_WAITABLE *Waitable)
{
    pthread_mutex_lock(&Waitable->Mutex);
    while (!Waitable->Signaled)
        pthread_cond_wait(&Waitable->Cond, &Waitable->Mutex);
    Waitable->Signaled = 0;
    pthread_mutex_unlock(&Waitable->Mutex);
}

static void Signal(HOST_WAITABLE *Waitable)
{
    pthread_mutex_lock(&Waitable->Mutex);
    Waitable->Signaled = 1;
    pthread_cond_signal(&Waitable->Cond);
    pthread_mutex_unlock(&Waitable->Mutex);
}

void KeWaitForGate(PKGATE Gate, int WaitReason, int WaitMode)
{
    (void)WaitReason;
    (void)WaitMode;
    __atomic_fetch_add(&GateWaits, 1, __ATOMIC_RELAXED);
    if (HostYieldHook != NULL)
        ExfReleasePushLock(&Held);
    WaitSignaled(Gate);
}

void KeSignalGateBoostPriority(PKGATE Gate)
{
    Signal(Gate);
}

void KeSetEventBoostPriority(PKEVENT Event, PVOID Thread)
{
    (void)Thread;
    Signal(Event);
}

NTSTATUS KeWaitForSingleObject(PVOID Object, int WaitReason, int WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_WAITABLE *Waitable = Object;
    NTSTATUS Status = STATUS_SUCCESS;

    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    pthread_mutex_lock(&Waitable->Mutex);
    if (Timeout == NULL)
    {
        while (!Waitable->Signaled)
            pthread_cond_wait(&Waitable->Cond, &Waitable->Mutex);
    }
    else
    {
        struct timespec Deadline;
        int64_t Hundreds = Timeout->QuadPart < 0 ? -Timeout->QuadPart : 0;

        clock_gettime(CLOCK_REALTIME, &Deadline);
        Deadline.tv_sec += (time_t)(Hundreds / 10000000);
        Deadline.tv_nsec += (long)((Hundreds % 10000000) * 100);
        if (Deadline.tv_nsec >= 1000000000)
        {
            Deadline.tv_sec++;
            Deadline.tv_nsec -= 1000000000;
        }
        while (!Waitable->Signaled)
        {
            if (pthread_cond_timedwait(&Waitable->Cond, &Waitable->Mutex, &Deadline) == ETIMEDOUT)
            {
                Status = STATUS_TIMEOUT;
                break;
            }
        }
    }
    if (Status == STATUS_SUCCESS)
        Waitable->Signaled = 0;
    pthread_mutex_unlock(&Waitable->Mutex);
    return Status;
}

enum
{
    RoleExclusive,
    RoleShared,
    RoleTryShared,
};

typedef struct _PL_SHARED
{
    __attribute__((aligned(128))) EX_PUSH_LOCK Lock;
    __attribute__((aligned(128))) volatile LONG ReadersInside;
    volatile LONG WritersInside;
    volatile uint64_t A;
    volatile uint64_t B;
    volatile int Stop;
    volatile int Go;
} PL_SHARED;

typedef struct __attribute__((aligned(128))) _PL_WORKER
{
    PL_SHARED *Shared;
    int Role;
    uint64_t Ops;
} PL_WORKER;

static void ReaderSection(PL_SHARED *Shared)
{
    uint64_t A, B;

    __atomic_fetch_add(&Shared->ReadersInside, 1, __ATOMIC_SEQ_CST);
    CHECK(__atomic_load_n(&Shared->WritersInside, __ATOMIC_SEQ_CST) == 0);
    A = Shared->A;
    B = Shared->B;
    CHECK(A == B);
    __atomic_fetch_sub(&Shared->ReadersInside, 1, __ATOMIC_SEQ_CST);
}

static void WriterSection(PL_SHARED *Shared)
{
    CHECK(__atomic_fetch_add(&Shared->WritersInside, 1, __ATOMIC_SEQ_CST) == 0);
    CHECK(__atomic_load_n(&Shared->ReadersInside, __ATOMIC_SEQ_CST) == 0);
    Shared->A = Shared->A + 1;
    Shared->B = Shared->B + 1;
    __atomic_fetch_sub(&Shared->WritersInside, 1, __ATOMIC_SEQ_CST);
}

static void *Worker(void *Argument)
{
    PL_WORKER *Worker = Argument;
    PL_SHARED *Shared = Worker->Shared;

    while (!__atomic_load_n(&Shared->Go, __ATOMIC_ACQUIRE))
        sched_yield();

    while (!__atomic_load_n(&Shared->Stop, __ATOMIC_ACQUIRE))
    {
        switch (Worker->Role)
        {
            case RoleExclusive:
                ExAcquirePushLockExclusive(&Shared->Lock);
                WriterSection(Shared);
                ExReleasePushLockExclusive(&Shared->Lock);
                break;
            case RoleShared:
                ExAcquirePushLockShared(&Shared->Lock);
                ReaderSection(Shared);
                ExReleasePushLockShared(&Shared->Lock);
                break;
            case RoleTryShared:
                if (ExfTryAcquirePushLockShared(&Shared->Lock))
                {
                    ReaderSection(Shared);
                    ExfReleasePushLock(&Shared->Lock);
                }
                break;
        }
        Worker->Ops++;
    }
    return NULL;
}

static void RunMix(const char *Name, const int *Roles, int Count, double Seconds)
{
    static PL_SHARED Shared;
    PL_WORKER Workers[PL_MAX_THREADS];
    pthread_t Threads[PL_MAX_THREADS];
    unsigned long Waits = __atomic_load_n(&GateWaits, __ATOMIC_RELAXED);
    uint64_t Total = 0;
    int i;

    memset(&Shared, 0, sizeof(Shared));
    ExInitializePushLock((PULONG_PTR)&Shared.Lock);
    for (i = 0; i < Count; i++)
    {
        Workers[i] = (PL_WORKER){ &Shared, Roles[i], 0 };
        if (pthread_create(&Threads[i], NULL, Worker, &Workers[i]) != 0)
            abort();
    }
    __atomic_store_n(&Shared.Go, 1, __ATOMIC_RELEASE);
    usleep((useconds_t)(Seconds * 1e6));
    __atomic_store_n(&Shared.Stop, 1, __ATOMIC_RELEASE);
    for (i = 0; i < Count; i++)
    {
        pthread_join(Threads[i], NULL);
        Total += Workers[i].Ops;
        CHECK(Workers[i].Ops != 0 || Roles[i] == RoleTryShared);
    }

    CHECK(Shared.ReadersInside == 0 && Shared.WritersInside == 0);
    CHECK(Shared.A == Shared.B);
    CHECK(Shared.Lock.Value == 0);
    Waits = __atomic_load_n(&GateWaits, __ATOMIC_RELAXED) - Waits;
    printf("  %-28s %10.1f Mops/s total (%lu sleeps)\n", Name, Total / Seconds / 1e6, Waits);
}

typedef struct _HANDOFF
{
    EX_PUSH_LOCK Lock;
    volatile int Spinning;
    volatile uint64_t ReleasedAt;
    volatile uint64_t AcquiredAt;
} HANDOFF;

static void *HandoffWaiter(void *Argument)
{
    HANDOFF *Handoff = Argument;

    __atomic_store_n(&Handoff->Spinning, 1, __ATOMIC_RELEASE);
    ExAcquirePushLockExclusive(&Handoff->Lock);
    __atomic_store_n(&Handoff->AcquiredAt, NowNs(), __ATOMIC_RELEASE);
    ExReleasePushLockExclusive(&Handoff->Lock);
    return NULL;
}

static void TestSpinSeesRelease(void)
{
    static HANDOFF Handoff;
    unsigned long Waits = __atomic_load_n(&GateWaits, __ATOMIC_RELAXED);
    ULONG SpinCount = ExPushLockSpinCount;
    pthread_t Thread;
    uint64_t Latency;

    memset(&Handoff, 0, sizeof(Handoff));
    ExPushLockSpinCount = 2000000000u;
    ExAcquirePushLockExclusive(&Handoff.Lock);
    if (pthread_create(&Thread, NULL, HandoffWaiter, &Handoff) != 0)
        abort();
    while (!__atomic_load_n(&Handoff.Spinning, __ATOMIC_ACQUIRE))
        sched_yield();
    usleep(20000);
    __atomic_store_n(&Handoff.ReleasedAt, NowNs(), __ATOMIC_RELEASE);
    ExReleasePushLockExclusive(&Handoff.Lock);
    pthread_join(Thread, NULL);
    ExPushLockSpinCount = SpinCount;

    Latency = Handoff.AcquiredAt - Handoff.ReleasedAt;
    CHECK(Handoff.AcquiredAt >= Handoff.ReleasedAt);
    CHECK(Latency < 100000000ull);
    CHECK(__atomic_load_n(&GateWaits, __ATOMIC_RELAXED) == Waits);
    CHECK(Handoff.Lock.Value == 0);
    printf("  spinning waiter took the released lock after %.3f ms\n", Latency / 1e6);
}

static void ReleaseHeld(void)
{
    if (++Yields == ReleaseAt)
        ExfReleasePushLock(&Held);
}

static void TestSpinTransition(int OwnerShared, int WaiterShared, ULONG Release, unsigned long Waits)
{
    unsigned long Before = GateWaits;

    Held.Value = 0;
    if (OwnerShared)
        ExfAcquirePushLockShared(&Held);
    else
        ExfAcquirePushLockExclusive(&Held);
    Yields = 0;
    ReleaseAt = Release;
    HostYieldHook = ReleaseHeld;
    if (WaiterShared)
        ExfAcquirePushLockShared(&Held);
    else
        ExfAcquirePushLockExclusive(&Held);
    HostYieldHook = NULL;
    CHECK(GateWaits - Before == Waits);
    CHECK(Yields == (Waits != 0 ? ExPushLockSpinCount : Release));
    CHECK(Held.Locked);
    CHECK((Held.Shared != 0) == WaiterShared);
    ExfReleasePushLock(&Held);
    CHECK(Held.Value == 0);
}

static void TestSpinTransitions(void)
{
    static const int Cases[][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 } };
    ULONG SpinCount = ExPushLockSpinCount, Index;

    ExPushLockSpinCount = 50;
    for (Index = 0; Index < 3; Index++)
    {
        TestSpinTransition(Cases[Index][0], Cases[Index][1], 1, 0);
        TestSpinTransition(Cases[Index][0], Cases[Index][1], 50, 0);
        TestSpinTransition(Cases[Index][0], Cases[Index][1], 0, 1);
    }
    ExPushLockSpinCount = SpinCount;
}

int main(int argc, char **argv)
{
    static const int Exclusive4[] = { RoleExclusive, RoleExclusive, RoleExclusive, RoleExclusive };
    static const int Shared4[] = { RoleShared, RoleShared, RoleShared, RoleShared };
    static const int Mixed[] = { RoleShared, RoleShared, RoleShared, RoleExclusive };
    static const int MixedHeavy[] = { RoleShared, RoleExclusive, RoleShared, RoleExclusive, RoleShared, RoleShared };
    static const int Tries[] = { RoleShared, RoleTryShared, RoleExclusive, RoleTryShared, RoleShared };
    static const int Mixed8[] = { RoleShared, RoleShared, RoleShared, RoleShared,
                                  RoleShared, RoleExclusive, RoleTryShared, RoleExclusive };
    double Seconds = argc > 1 ? atof(argv[1]) : 0.3;

    KeNumberProcessors = (ULONG)sysconf(_SC_NPROCESSORS_ONLN);
    ExpInitializePushLocks();

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("push lock host test (%u CPUs, spin %u, %.2f s per mix)\n", KeNumberProcessors, ExPushLockSpinCount, Seconds);
    if (KeNumberProcessors > 1)
        TestSpinTransitions();
    TestSpinSeesRelease();
    RunMix("4 exclusive", Exclusive4, 4, Seconds);
    RunMix("4 shared", Shared4, 4, Seconds);
    RunMix("3 shared + exclusive", Mixed, 4, Seconds);
    RunMix("4 shared + 2 exclusive", MixedHeavy, 6, Seconds);
    RunMix("try shared", Tries, 5, Seconds);
    RunMix("5 shared + 2 exclusive + try", Mixed8, 8, Seconds);

    CHECK(PushLockAsserts == 0);
    printf("pushlock: %lu checks, %lu failures\n", Checks, Failures);
    return Failures != 0;
}

#endif
