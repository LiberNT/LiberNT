/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Locks that spin, and the ones that stop spinning and wait
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/*
 * Some targets reach the plain spin lock entry points through the fastcall
 * ones. Both forms are provided here, so the aliases have to be out of the
 * way before either is defined.
 */
#undef KeAcquireSpinLockAtDpcLevel
#undef KeReleaseSpinLockFromDpcLevel

#undef KeInitializeGuardedMutex
#undef KeAcquireGuardedMutex
#undef KeReleaseGuardedMutex
#undef KeAcquireGuardedMutexUnsafe
#undef KeReleaseGuardedMutexUnsafe
#undef KeTryToAcquireGuardedMutex

/* PUBLIC FUNCTIONS: SPIN LOCKS ***********************************************/

/*
 * A spin lock holds no state beyond "taken" or "free", so starting one is
 * writing a zero. The out-of-line form exists because the export table has
 * always had it; kernel code uses the inline one.
 */
VOID
NTAPI
_KeInitializeSpinLock(
    _Out_ PKSPIN_LOCK SpinLock)
{
    *SpinLock = 0;
}

/*
 * Takes a spin lock at an IRQL that already excludes the thread dispatcher.
 * Nothing is raised here: a caller below DISPATCH_LEVEL that used this would
 * be preempted holding the lock, and every other processor would spin on it
 * until this one was scheduled again.
 */
VOID
NTAPI
KeAcquireSpinLockAtDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxAcquireSpinLock(SpinLock);
}

VOID
NTAPI
KeReleaseSpinLockFromDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxReleaseSpinLock(SpinLock);
}

VOID
FASTCALL
KefAcquireSpinLockAtDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxAcquireSpinLock(SpinLock);
}

VOID
FASTCALL
KefReleaseSpinLockFromDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxReleaseSpinLock(SpinLock);
}

/*
 * The raw acquire and release the architecture layer and the HAL reach for
 * when they already know the IRQL is right.
 */
VOID
FASTCALL
KiAcquireSpinLock(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    KxAcquireSpinLock(SpinLock);
}

VOID
FASTCALL
KiReleaseSpinLock(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    KxReleaseSpinLock(SpinLock);
}

/*
 * Takes a spin lock from code that may or may not already be at
 * DISPATCH_LEVEL, which is what a routine shared between a DPC and a thread
 * needs. Answers the IRQL to give back.
 */
KIRQL
FASTCALL
KeAcquireSpinLockForDpc(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    KIRQL OldIrql = KeGetCurrentIrql();

    if (OldIrql < DISPATCH_LEVEL)
        OldIrql = KfRaiseIrql(DISPATCH_LEVEL);

    KxAcquireSpinLock(SpinLock);
    return OldIrql;
}

VOID
FASTCALL
KeReleaseSpinLockForDpc(
    _Inout_ PKSPIN_LOCK SpinLock,
    _In_ KIRQL OldIrql)
{
    KxReleaseSpinLock(SpinLock);

    if (OldIrql < DISPATCH_LEVEL)
        KeLowerIrql(OldIrql);
}

/*
 * Says whether the lock is free. The answer is out of date the moment it is
 * given, so it is only good for a diagnostic or for deciding whether a
 * contended path is worth taking.
 */
BOOLEAN
FASTCALL
KeTestSpinLock(
    _In_ PKSPIN_LOCK SpinLock)
{
    return (BOOLEAN)(*(volatile KSPIN_LOCK *)SpinLock == 0);
}

/*
 * Takes the lock if it is free and answers whether it did. A caller that gets
 * FALSE has not got the lock and must not release it.
 */
BOOLEAN
FASTCALL
KeTryToAcquireSpinLockAtDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

#ifdef CONFIG_SMP
    if (InterlockedBitTestAndSet((PLONG)SpinLock, 0))
        return FALSE;
#endif

    KeMemoryBarrierWithoutFence();

#if DBG
    *SpinLock = (KSPIN_LOCK)KeGetCurrentThread() | 1;
#endif

    return TRUE;
}

/* PUBLIC FUNCTIONS: QUEUED SPIN LOCKS ****************************************/

/*
 * A queued spin lock makes each waiter spin on a word of its own, so a lock
 * held across a long operation does not cost every waiting processor the cache
 * line the lock itself lives in. The node the waiter spins on is the caller's
 * to supply, which is why there is no plain acquire for one.
 */
VOID
FASTCALL
KeAcquireQueuedSpinLockAtDpcLevel(
    _Inout_ PKSPIN_LOCK_QUEUE LockQueue)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxAcquireQueuedSpinLock(LockQueue);
}

VOID
FASTCALL
KeReleaseQueuedSpinLockFromDpcLevel(
    _Inout_ PKSPIN_LOCK_QUEUE LockQueue)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxReleaseQueuedSpinLock(LockQueue);
}

/*
 * The in-stack form: the queue node lives in the caller's frame, so any spin
 * lock can be used as a queued one without finding a node for it first.
 */
VOID
FASTCALL
KeAcquireInStackQueuedSpinLockAtDpcLevel(
    _Inout_ PKSPIN_LOCK SpinLock,
    _Out_ PKLOCK_QUEUE_HANDLE LockHandle)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    LockHandle->LockQueue.Next = NULL;
    LockHandle->LockQueue.Lock = SpinLock;
    LockHandle->OldIrql = KeGetCurrentIrql();

    KxAcquireQueuedSpinLock(&LockHandle->LockQueue);
}

VOID
FASTCALL
KeReleaseInStackQueuedSpinLockFromDpcLevel(
    _Inout_ PKLOCK_QUEUE_HANDLE LockHandle)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    KxReleaseQueuedSpinLock(&LockHandle->LockQueue);
}

/*
 * As above, for code that may be below DISPATCH_LEVEL. The handle carries the
 * IRQL to give back, so the release does not need to be told.
 */
VOID
FASTCALL
KeAcquireInStackQueuedSpinLockForDpc(
    _Inout_ PKSPIN_LOCK SpinLock,
    _Out_ PKLOCK_QUEUE_HANDLE LockHandle)
{
    KIRQL OldIrql = KeGetCurrentIrql();

    if (OldIrql < DISPATCH_LEVEL)
        OldIrql = KfRaiseIrql(DISPATCH_LEVEL);

    LockHandle->LockQueue.Next = NULL;
    LockHandle->LockQueue.Lock = SpinLock;
    LockHandle->OldIrql = OldIrql;

    KxAcquireQueuedSpinLock(&LockHandle->LockQueue);
}

VOID
FASTCALL
KeReleaseInStackQueuedSpinLockForDpc(
    _Inout_ PKLOCK_QUEUE_HANDLE LockHandle)
{
    KIRQL OldIrql = LockHandle->OldIrql;

    KxReleaseQueuedSpinLock(&LockHandle->LockQueue);

    if (OldIrql < DISPATCH_LEVEL)
        KeLowerIrql(OldIrql);
}

/* PUBLIC FUNCTIONS: INTERRUPT SPIN LOCKS *************************************/

/*
 * Takes the lock an interrupt object's service routine runs under, at the IRQL
 * that routine runs at. That is how a driver reaches state its own interrupt
 * handler also touches without using KeSynchronizeExecution for it.
 */
KIRQL
NTAPI
KeAcquireInterruptSpinLock(
    _Inout_ PKINTERRUPT Interrupt)
{
    KIRQL OldIrql;

    OldIrql = KfRaiseIrql(Interrupt->SynchronizeIrql);
    KxAcquireSpinLock(Interrupt->ActualLock);

    return OldIrql;
}

VOID
NTAPI
KeReleaseInterruptSpinLock(
    _Inout_ PKINTERRUPT Interrupt,
    _In_ KIRQL OldIrql)
{
    KxReleaseSpinLock(Interrupt->ActualLock);
    KeLowerIrql(OldIrql);
}

/* PUBLIC FUNCTIONS: GUARDED MUTEXES ******************************************/

VOID
FASTCALL
KeInitializeGuardedMutex(
    _Out_ PKGUARDED_MUTEX GuardedMutex)
{
    _KeInitializeGuardedMutex(GuardedMutex);
}

VOID
FASTCALL
KeAcquireGuardedMutex(
    _Inout_ PKGUARDED_MUTEX GuardedMutex)
{
    _KeAcquireGuardedMutex(GuardedMutex);
}

VOID
FASTCALL
KeReleaseGuardedMutex(
    _Inout_ PKGUARDED_MUTEX GuardedMutex)
{
    _KeReleaseGuardedMutex(GuardedMutex);
}

/*
 * The unsafe forms leave the APC exclusion to the caller, which has already
 * taken it out for a longer stretch than the lock itself.
 */
VOID
FASTCALL
KeAcquireGuardedMutexUnsafe(
    _Inout_ PKGUARDED_MUTEX GuardedMutex)
{
    _KeAcquireGuardedMutexUnsafe(GuardedMutex);
}

VOID
FASTCALL
KeReleaseGuardedMutexUnsafe(
    _Inout_ PKGUARDED_MUTEX GuardedMutex)
{
    _KeReleaseGuardedMutexUnsafe(GuardedMutex);
}

BOOLEAN
FASTCALL
KeTryToAcquireGuardedMutex(
    _Inout_ PKGUARDED_MUTEX GuardedMutex)
{
    return _KeTryToAcquireGuardedMutex(GuardedMutex);
}

/* PUBLIC FUNCTIONS: FAST MUTEXES *********************************************/

#define KI_FAST_MUTEX_SPIN_COUNT 1024

typedef struct _KI_MUTEX_WAITER
{
    struct _KI_MUTEX_WAITER *Next;
    PVOID Mutex;
    KPRIORITY Priority;
    KPRIORITY Floor;
} KI_MUTEX_WAITER, *PKI_MUTEX_WAITER;

typedef struct _KI_MUTEX_BUCKET
{
    KSPIN_LOCK Lock;
    PKI_MUTEX_WAITER Waiters;
} KI_MUTEX_BUCKET, *PKI_MUTEX_BUCKET;

static KI_MUTEX_BUCKET KiMutexBuckets[64];

static PKI_MUTEX_BUCKET
KiMutexBucket(PVOID Mutex)
{
    return &KiMutexBuckets[((ULONG_PTR)Mutex / sizeof(PVOID)) % RTL_NUMBER_OF(KiMutexBuckets)];
}

static KPRIORITY
KiChangeLockFloor(PKTHREAD Owner, KPRIORITY Old, KPRIORITY Floor)
{
    KPRIORITY Priority;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Owner != NULL);
    ASSERT((ULONG)Floor <= HIGH_PRIORITY);
    ASSERT((ULONG)Old <= RTL_NUMBER_OF(Owner->PriorityFloorCounts));
    if (Old == Floor)
        return Old;

    Irql = KiEnterDispatcher();
    KiAcquireThreadLock(Owner);
    Priority = KiGetUnflooredPriority(Owner);
    if (Floor && ((ULONG)Floor > RTL_NUMBER_OF(Owner->PriorityFloorCounts) ||
                  Owner->PriorityFloorCounts[Floor - 1] == MAXUCHAR))
        Floor = Old;
    ASSERT(!Old || Owner->PriorityFloorCounts[Old - 1] != 0);
    KiUpdatePriorityFloor(Owner, Old, Floor);
    KiSetPriorityThread(Owner, Priority);
    ASSERT(Owner->Priority >= Floor);
    KiReleaseThreadLock(Owner);
    KiExitDispatcher(Irql);
    return Floor;
}

static VOID
KiMutexFloorLocked(PKI_MUTEX_BUCKET Bucket, PVOID Mutex, PKTHREAD Owner, BOOLEAN Release)
{
    PKI_MUTEX_WAITER Waiter, Oldest = NULL;
    KPRIORITY Floor = 0;

    ASSERT(ReadULongPtrNoFence(&Bucket->Lock) == KxSpinLockOwnerValue());
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Owner != NULL);
    ASSERT(!Release || Owner == KeGetCurrentThread());
    for (Waiter = Bucket->Waiters; Waiter; Waiter = Waiter->Next)
    {
        if (Waiter->Mutex != Mutex)
            continue;
        ASSERT((ULONG)Waiter->Priority <= HIGH_PRIORITY);
        ASSERT(!Oldest || Oldest->Floor == 0);
        Oldest = Waiter;
        if (!Release && Waiter->Priority > Floor)
            Floor = Waiter->Priority;
    }
    ASSERT(Oldest != NULL);
    if (!Oldest)
        return;

    Oldest->Floor = KiChangeLockFloor(Owner, Oldest->Floor, Floor);
}

DECLSPEC_NOINLINE
VOID
FASTCALL
KiInheritMutexPriority(PVOID Mutex)
{
    PKI_MUTEX_BUCKET Bucket = KiMutexBucket(Mutex);
    KIRQL Irql;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);
    KeAcquireSpinLock(&Bucket->Lock, &Irql);
    KiMutexFloorLocked(Bucket, Mutex, KeGetCurrentThread(), FALSE);
    KeReleaseSpinLock(&Bucket->Lock, Irql);
}

VOID
FASTCALL
KiWaitForMutex(PVOID Mutex, BOOLEAN Guarded)
{
    PFAST_MUTEX Fast = Mutex;
    PKGUARDED_MUTEX Guard = Mutex;
    volatile LONG *State = Guarded ? &Guard->Count : &Fast->Count;
    PVOID volatile *Owner = Guarded ? (PVOID volatile *)&Guard->Owner : (PVOID volatile *)&Fast->Owner;
    PKI_MUTEX_BUCKET Bucket = KiMutexBucket(Mutex);
    KI_MUTEX_WAITER Waiter;
    PKI_MUTEX_WAITER *Link;
    PKTHREAD Thread = KeGetCurrentThread(), Holder;
    KIRQL OldIrql;
    ULONG Count, NewCount, Spin;
    BOOLEAN Woken = FALSE;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);
    InterlockedIncrement((volatile LONG *)(Guarded ? &Guard->Contention : &Fast->Contention));
    if (!Guarded && KeNumberProcessors > 1)
    {
        for (Spin = KI_FAST_MUTEX_SPIN_COUNT; Spin && !(ReadNoFence(State) & FM_LOCK_BIT); --Spin)
            YieldProcessor();
    }

    KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
    for (;;)
    {
        Count = ReadAcquire(State);
        ASSERT(!Woken || (Count & FM_LOCK_WAITER_WOKEN));
        NewCount = Woken ? Count - FM_LOCK_WAITER_WOKEN : Count;
        if (Count & FM_LOCK_BIT)
        {
            NewCount -= FM_LOCK_BIT;
            if ((ULONG)InterlockedCompareExchange(State, NewCount, Count) == Count)
                break;
            continue;
        }

        ASSERT(NewCount <= MAXULONG - FM_LOCK_WAITER_INC);
        if ((ULONG)InterlockedCompareExchange(State, NewCount + FM_LOCK_WAITER_INC, Count) != Count)
            continue;

        if (!Woken)
        {
            Waiter.Next = Bucket->Waiters;
            Waiter.Mutex = Mutex;
            Waiter.Priority = (UCHAR)ReadNoFence8((volatile CHAR *)&Thread->Priority);
            Waiter.Floor = 0;
            Bucket->Waiters = &Waiter;
        }
        Holder = ReadPointerAcquire(Owner);
        ASSERT(Holder != Thread);
        if (Holder)
            KiMutexFloorLocked(Bucket, Mutex, Holder, FALSE);
        KeReleaseSpinLock(&Bucket->Lock, OldIrql);
        if (Guarded)
            KeWaitForGate(&Guard->Gate, WrGuardedMutex, KernelMode);
        else
        {
            NTSTATUS Status = KeWaitForSingleObject(&Fast->Event, WrMutex, KernelMode, FALSE, NULL);
            ASSERT(Status == STATUS_SUCCESS);
            UNREFERENCED_PARAMETER(Status);
        }
        KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
        Woken = TRUE;
    }

    if (Woken)
    {
        ASSERT(Waiter.Mutex == Mutex);
        ASSERT(Waiter.Floor == 0);
        Link = &Bucket->Waiters;
        while (*Link != &Waiter)
        {
            ASSERT(*Link != NULL);
            Link = &(*Link)->Next;
        }
        *Link = Waiter.Next;
    }

    ASSERT(!(NewCount & FM_LOCK_BIT));
    ASSERT(ReadPointerAcquire(Owner) == NULL);
    WritePointerRelease(Owner, Thread);
    if (NewCount)
        KiMutexFloorLocked(Bucket, Mutex, Thread, FALSE);
    KeReleaseSpinLock(&Bucket->Lock, OldIrql);
}

DECLSPEC_NOINLINE
VOID
FASTCALL
KiReleaseContendedMutex(PVOID Mutex, BOOLEAN Guarded)
{
    PFAST_MUTEX Fast = Mutex;
    PKGUARDED_MUTEX Guard = Mutex;
    volatile LONG *State = Guarded ? &Guard->Count : &Fast->Count;
    PKI_MUTEX_BUCKET Bucket = KiMutexBucket(Mutex);
    KIRQL OldIrql;
    BOOLEAN Wake;
    ULONG Count;

    ASSERT_IRQL_LESS_OR_EQUAL(APC_LEVEL);
    KeAcquireSpinLock(&Bucket->Lock, &OldIrql);
    Count = ReadAcquire(State);
    ASSERT(Count != 0);
    ASSERT(!(Count & FM_LOCK_BIT));
    KiMutexFloorLocked(Bucket, Mutex, KeGetCurrentThread(), TRUE);
    Wake = !(Count & FM_LOCK_WAITER_WOKEN);
    if (Wake)
    {
        ASSERT(Count >= FM_LOCK_WAITER_INC);
        Count = Count - FM_LOCK_WAITER_INC + FM_LOCK_WAITER_WOKEN;
    }
    WriteRelease(State, Count + FM_LOCK_BIT);
    KeReleaseSpinLock(&Bucket->Lock, OldIrql);
    if (Wake)
    {
        if (Guarded)
            KeSignalGateBoostPriority(&Guard->Gate);
        else
            KeSetEventBoostPriority(&Fast->Event, NULL);
    }
}

/* EOF */
