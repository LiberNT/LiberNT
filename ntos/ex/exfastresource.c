/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The fast resource, a reader/writer lock whose shared owners bring their own owner entry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

/* Layouts from the Windows 11 public symbols: _FAST_ERESOURCE_INTERNAL, _FAST_OWNER_ENTRY_INTERNAL, FAST_ERESOURCE_LOCK_STATE */
typedef union _FAST_ERESOURCE_LOCK_STATE
{
    LONG64 Value;
    struct
    {
        ULONG64 Exclusive : 1;
        ULONG64 Conflict : 1;
        ULONG64 ShareCount : 62;
    };
} FAST_ERESOURCE_LOCK_STATE;

typedef struct _FAST_OWNER_ENTRY_INTERNAL
{
    LIST_ENTRY ListEntry;
    PVOID ThreadAddressAndDisowned;
    PVOID LockAddress;
    LONG RecursiveReferenceCount;
    UCHAR AbLockHandle;
    UCHAR DynamicallyAllocated : 1;
    UCHAR CallerExclusive : 1;
    UCHAR CurrentlyWaitingShared : 1;
    UCHAR Reserved[2];
} FAST_OWNER_ENTRY_INTERNAL, *PFAST_OWNER_ENTRY_INTERNAL;

typedef struct _FAST_ERESOURCE_INTERNAL
{
    volatile FAST_ERESOURCE_LOCK_STATE LockWord;
    KWAIT_CHAIN SharedWaiters;
    KWAIT_CHAIN ExclusiveWaiters;
    UCHAR Reserved;
    UCHAR MiscFlags;
    USHORT Flag;
    ULONG ResourceTimeoutCount;
    ULONG Reserved1;
    ULONG64 CreatorBackTraceIndex;
    KSPIN_LOCK SpinLock;
    ULONG NumberOfSharedWaiters;
    ULONG ContentionCount;
    FAST_OWNER_ENTRY_INTERNAL ExclusiveOwnerEntry;
} FAST_ERESOURCE_INTERNAL, *PFAST_ERESOURCE_INTERNAL;

#ifdef _WIN64
C_ASSERT(sizeof(FAST_OWNER_ENTRY_INTERNAL) == 0x28);
C_ASSERT(FIELD_OFFSET(FAST_OWNER_ENTRY_INTERNAL, ThreadAddressAndDisowned) == 0x10);
C_ASSERT(FIELD_OFFSET(FAST_OWNER_ENTRY_INTERNAL, LockAddress) == 0x18);
C_ASSERT(FIELD_OFFSET(FAST_OWNER_ENTRY_INTERNAL, RecursiveReferenceCount) == 0x20);
C_ASSERT(sizeof(FAST_ERESOURCE_INTERNAL) == 0x68);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, Flag) == 0x1A);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, ResourceTimeoutCount) == 0x1C);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, CreatorBackTraceIndex) == 0x28);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, SpinLock) == 0x30);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, NumberOfSharedWaiters) == 0x38);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, ContentionCount) == 0x3C);
C_ASSERT(FIELD_OFFSET(FAST_ERESOURCE_INTERNAL, ExclusiveOwnerEntry) == 0x40);
#endif

/* Flag bits and the flags callers pass, as Windows 11 uses them */
#define EXP_FAST_FLAG_INITIALIZED      0x0001
#define EXP_FAST_FLAG_INIT_8           0x0008
#define EXP_FAST_FLAG_INIT_1           0x0040

#define EXP_FAST_INIT_VALID_FLAGS      0x00000009
#define EXP_FAST_INIT_ACQUIRE_EXCLUSIVE 0x00000002
#define EXP_FAST_INIT_ACQUIRE_SHARED   0x00000004

#define EXP_FAST_ACQUIRE_EXCLUSIVE     0x00000001
#define EXP_FAST_ACQUIRE_SHARED        0x00000002
#define EXP_FAST_ACQUIRE_STARVE        0x00000004
#define EXP_FAST_ACQUIRE_WAIT          0x00000008

#define EXP_FAST_MOVE_DISOWN           0x00000001

#define EXP_FAST_DISOWNED              ((ULONG_PTR)1)

/* What FAST_ERESOURCE_PRECONDITION_VIOLATION says went wrong */
#define EXP_FAST_VIOLATION_IRQL          0
#define EXP_FAST_VIOLATION_UNINITIALIZED 3
#define EXP_FAST_VIOLATION_HELD          4
#define EXP_FAST_VIOLATION_FLAGS         0x10

typedef struct _EXP_FAST_WAITER
{
    struct _EXP_FAST_WAITER *Next;
    KEVENT Event;
    PKTHREAD Thread;
    PFAST_OWNER_ENTRY_INTERNAL OwnerEntry;
} EXP_FAST_WAITER, *PEXP_FAST_WAITER;

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
ExpCheckFastResource(
    _In_ PFAST_ERESOURCE_INTERNAL Resource,
    _In_ KIRQL MaximumIrql)
{
    if (!(Resource->Flag & EXP_FAST_FLAG_INITIALIZED))
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_UNINITIALIZED, (ULONG_PTR)Resource, 0, 0);

    if (KeGetCurrentIrql() > MaximumIrql)
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_IRQL, KeGetCurrentIrql(), MaximumIrql, 0);
}

static
PLIST_ENTRY
ExpFastOwnerList(VOID)
{
    PETHREAD Thread = PsGetCurrentThread();

    /* Threads the kernel sets up by hand at boot never had the list made */
    if (Thread->OwnerEntryListHead.Flink == NULL)
        InitializeListHead(&Thread->OwnerEntryListHead);

    return &Thread->OwnerEntryListHead;
}

#if DBG
static
PVOID
ExpFastEntryThread(
    _In_ PFAST_OWNER_ENTRY_INTERNAL Entry)
{
    return (PVOID)((ULONG_PTR)Entry->ThreadAddressAndDisowned & ~EXP_FAST_DISOWNED);
}
#endif

static
BOOLEAN
ExpFastEntryDisowned(
    _In_ PFAST_OWNER_ENTRY_INTERNAL Entry)
{
    return ((ULONG_PTR)Entry->ThreadAddressAndDisowned & EXP_FAST_DISOWNED) != 0;
}

/* The spin lock is held, so no APC of this thread can touch its list meanwhile */
static
VOID
ExpFastOwn(
    _Inout_ PFAST_ERESOURCE_INTERNAL Resource,
    _Inout_ PFAST_OWNER_ENTRY_INTERNAL Entry)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    Entry->ThreadAddressAndDisowned = KeGetCurrentThread();
    Entry->LockAddress = Resource;
    Entry->RecursiveReferenceCount = 1;
    Entry->CurrentlyWaitingShared = FALSE;
    InsertTailList(ExpFastOwnerList(), &Entry->ListEntry);
}

static
VOID
ExpFastDisown(
    _Inout_ PFAST_OWNER_ENTRY_INTERNAL Entry)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    ASSERT(!ExpFastEntryDisowned(Entry));
    ASSERT(ExpFastEntryThread(Entry) == KeGetCurrentThread());

    /* TODO: a disowned entry is not kept on the thread's disowned list */
    RemoveEntryList(&Entry->ListEntry);
    InitializeListHead(&Entry->ListEntry);
    Entry->ThreadAddressAndDisowned = (PVOID)((ULONG_PTR)Entry->ThreadAddressAndDisowned | EXP_FAST_DISOWNED);
}

static
VOID
ExpFastUnlink(
    _Inout_ PFAST_OWNER_ENTRY_INTERNAL Entry)
{
    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    if (!ExpFastEntryDisowned(Entry))
    {
        ASSERT(ExpFastEntryThread(Entry) == KeGetCurrentThread());
        RemoveEntryList(&Entry->ListEntry);
    }

    InitializeListHead(&Entry->ListEntry);
    Entry->LockAddress = NULL;
    Entry->RecursiveReferenceCount = 0;
}

static
VOID
ExpFastEnqueue(
    _Inout_ PKWAIT_CHAIN Chain,
    _Inout_ PEXP_FAST_WAITER Waiter)
{
    PEXP_FAST_WAITER *Link = (PEXP_FAST_WAITER *)&Chain->Head;

    while (*Link != NULL) Link = &(*Link)->Next;

    Waiter->Next = NULL;
    *Link = Waiter;
}

/*
 * Hands a free resource to whoever waits for it: a writer first, otherwise
 * every reader. The woken threads are chained for the caller to signal once
 * the spin lock is dropped.
 */
static
PEXP_FAST_WAITER
ExpFastGrant(
    _Inout_ PFAST_ERESOURCE_INTERNAL Resource,
    _In_ BOOLEAN ReadersFirst)
{
    FAST_ERESOURCE_LOCK_STATE State;
    PEXP_FAST_WAITER Woken = NULL;
    PEXP_FAST_WAITER Waiter;

    State.Value = Resource->LockWord.Value;
    ASSERT(!State.Exclusive);

    Waiter = Resource->ExclusiveWaiters.Head;
    if (Waiter != NULL && State.ShareCount == 0 && !(ReadersFirst && Resource->SharedWaiters.Head != NULL))
    {
        Resource->ExclusiveWaiters.Head = Waiter->Next;
        Waiter->Next = NULL;

        State.Exclusive = 1;
        Resource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = Waiter->Thread;
        Resource->ExclusiveOwnerEntry.RecursiveReferenceCount = 1;
        Woken = Waiter;
    }
    else if (Waiter == NULL || ReadersFirst)
    {
        Woken = Resource->SharedWaiters.Head;
        Resource->SharedWaiters.Head = NULL;

        for (Waiter = Woken; Waiter != NULL; Waiter = Waiter->Next)
        {
            State.ShareCount++;
            Resource->NumberOfSharedWaiters--;
        }
    }

    State.Conflict = (Resource->ExclusiveWaiters.Head != NULL || Resource->SharedWaiters.Head != NULL);
    Resource->LockWord.Value = State.Value;
    return Woken;
}

static
VOID
ExpFastWake(
    _In_opt_ PEXP_FAST_WAITER Woken)
{
    PEXP_FAST_WAITER Next;

    for (; Woken != NULL; Woken = Next)
    {
        Next = Woken->Next;
        KeSetEvent(&Woken->Event, IO_NO_INCREMENT, FALSE);
    }
}

static
BOOLEAN
ExpFastOwnsExclusive(
    _In_ PFAST_ERESOURCE_INTERNAL Resource)
{
    return Resource->LockWord.Exclusive &&
           Resource->ExclusiveOwnerEntry.ThreadAddressAndDisowned == KeGetCurrentThread();
}

static
BOOLEAN
ExpFastAcquire(
    _Inout_ PFAST_ERESOURCE_INTERNAL Resource,
    _Inout_opt_ PFAST_OWNER_ENTRY_INTERNAL Entry,
    _In_ ULONG Flags)
{
    BOOLEAN Exclusive = (Flags & EXP_FAST_ACQUIRE_EXCLUSIVE) != 0;
    FAST_ERESOURCE_LOCK_STATE State;
    EXP_FAST_WAITER Waiter;
    KIRQL OldIrql;

    ExpCheckFastResource(Resource, (Flags & EXP_FAST_ACQUIRE_WAIT) ? APC_LEVEL : DISPATCH_LEVEL);
    ASSERT(Exclusive || Entry != NULL);

    KeAcquireSpinLock(&Resource->SpinLock, &OldIrql);

    /* Whoever holds the resource exclusively may take it again, whichever way is asked */
    if (ExpFastOwnsExclusive(Resource))
    {
        Resource->ExclusiveOwnerEntry.RecursiveReferenceCount++;
        KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
        return TRUE;
    }

    State.Value = Resource->LockWord.Value;

    if (Exclusive)
    {
        if (State.Value == 0)
        {
            State.Exclusive = 1;
            Resource->LockWord.Value = State.Value;
            Resource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = KeGetCurrentThread();
            Resource->ExclusiveOwnerEntry.RecursiveReferenceCount = 1;
            KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
            return TRUE;
        }
    }
    else
    {
        if (Entry->LockAddress == Resource && Entry->RecursiveReferenceCount != 0)
        {
            ASSERT(ExpFastEntryThread(Entry) == KeGetCurrentThread());
            Entry->RecursiveReferenceCount++;
            KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
            return TRUE;
        }

        if (!State.Exclusive &&
            ((Flags & EXP_FAST_ACQUIRE_STARVE) || Resource->ExclusiveWaiters.Head == NULL))
        {
            State.ShareCount++;
            Resource->LockWord.Value = State.Value;
            ExpFastOwn(Resource, Entry);
            KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
            return TRUE;
        }
    }

    if (!(Flags & EXP_FAST_ACQUIRE_WAIT))
    {
        KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
        return FALSE;
    }

    KeInitializeEvent(&Waiter.Event, NotificationEvent, FALSE);
    Waiter.Thread = KeGetCurrentThread();
    Waiter.OwnerEntry = Entry;

    if (Exclusive)
    {
        ExpFastEnqueue(&Resource->ExclusiveWaiters, &Waiter);
    }
    else
    {
        ExpFastEnqueue(&Resource->SharedWaiters, &Waiter);
        Resource->NumberOfSharedWaiters++;
        Entry->CurrentlyWaitingShared = TRUE;
    }

    State.Conflict = 1;
    Resource->LockWord.Value = State.Value;
    Resource->ContentionCount++;
    KeReleaseSpinLock(&Resource->SpinLock, OldIrql);

    KeWaitForSingleObject(&Waiter.Event, Executive, KernelMode, FALSE, NULL);

    /* The resource was handed over before the event was set; a reader still has its entry to put on its list */
    if (!Exclusive)
    {
        KeAcquireSpinLock(&Resource->SpinLock, &OldIrql);
        ExpFastOwn(Resource, Entry);
        KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
    }

    return TRUE;
}

static
VOID
ExpFastReleaseExclusive(
    _Inout_ PFAST_ERESOURCE_INTERNAL Resource,
    _In_ BOOLEAN Disowned)
{
    FAST_ERESOURCE_LOCK_STATE State;
    PEXP_FAST_WAITER Woken = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Resource->SpinLock, &OldIrql);

    ASSERT(Resource->LockWord.Exclusive);
    ASSERT(Disowned == ExpFastEntryDisowned(&Resource->ExclusiveOwnerEntry));
    ASSERT(Disowned || ExpFastEntryThread(&Resource->ExclusiveOwnerEntry) == KeGetCurrentThread());
    ASSERT(Resource->ExclusiveOwnerEntry.RecursiveReferenceCount > 0);
    UNREFERENCED_PARAMETER(Disowned);

    if (--Resource->ExclusiveOwnerEntry.RecursiveReferenceCount == 0)
    {
        Resource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = NULL;

        State.Value = Resource->LockWord.Value;
        State.Exclusive = 0;
        Resource->LockWord.Value = State.Value;

        Woken = ExpFastGrant(Resource, TRUE);
    }

    KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
    ExpFastWake(Woken);
}

static
VOID
ExpFastReleaseShared(
    _Inout_ PFAST_ERESOURCE_INTERNAL Resource,
    _Inout_ PFAST_OWNER_ENTRY_INTERNAL Entry)
{
    FAST_ERESOURCE_LOCK_STATE State;
    PEXP_FAST_WAITER Woken = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Resource->SpinLock, &OldIrql);

    ASSERT(!Resource->LockWord.Exclusive);
    ASSERT(Entry->LockAddress == Resource);
    ASSERT(Entry->RecursiveReferenceCount > 0);

    if (--Entry->RecursiveReferenceCount == 0)
    {
        ExpFastUnlink(Entry);

        State.Value = Resource->LockWord.Value;
        ASSERT(State.ShareCount != 0);
        State.ShareCount--;
        Resource->LockWord.Value = State.Value;

        if (State.ShareCount == 0)
            Woken = ExpFastGrant(Resource, FALSE);
    }

    KeReleaseSpinLock(&Resource->SpinLock, OldIrql);
    ExpFastWake(Woken);
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
ExInitializeFastResource2(
    _Out_ PVOID Resource,
    _In_ ULONG Flags,
    _In_ ULONG Timeout)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    if (KeGetCurrentIrql() > APC_LEVEL)
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_IRQL, KeGetCurrentIrql(), APC_LEVEL, 0);

    if (Flags & ~EXP_FAST_INIT_VALID_FLAGS)
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_FLAGS, (ULONG_PTR)Resource, Flags, 0);

    RtlZeroMemory(FastResource, sizeof(*FastResource));
    FastResource->ExclusiveOwnerEntry.CallerExclusive = TRUE;
    InitializeListHead(&FastResource->ExclusiveOwnerEntry.ListEntry);
    KeInitializeSpinLock(&FastResource->SpinLock);

    FastResource->Flag = EXP_FAST_FLAG_INITIALIZED;
    if (Flags & 0x1) FastResource->Flag |= EXP_FAST_FLAG_INIT_1;
    if (Flags & 0x8) FastResource->Flag |= EXP_FAST_FLAG_INIT_8;

    /* TODO: what the two flags ask for is not known, and a long wait is not reported after the timeout */
    FastResource->ResourceTimeoutCount = (Timeout == MAXULONG) ? MAXULONG : (Timeout + 3999) / 4000;
}

VOID
NTAPI
ExpInitializeFastResource(
    _Out_ PVOID Resource,
    _In_ ULONG Flags)
{
    ExInitializeFastResource2(Resource, Flags, MAXULONG);
}

VOID
NTAPI
ExpInitializeFastOwnerEntry(
    _Out_ PVOID OwnerEntry)
{
    PFAST_OWNER_ENTRY_INTERNAL Entry = OwnerEntry;

    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_IRQL, KeGetCurrentIrql(), DISPATCH_LEVEL, 0);

    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->ThreadAddressAndDisowned = KeGetCurrentThread();
}

VOID
NTAPI
ExInitializeFastResourceAcquired(
    _Out_ PVOID Resource,
    _In_ ULONG Flags,
    _Inout_opt_ PVOID OwnerEntry)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;
    FAST_ERESOURCE_LOCK_STATE State;
    KIRQL OldIrql;

    ExInitializeFastResource2(Resource, Flags & ~(EXP_FAST_INIT_ACQUIRE_EXCLUSIVE | EXP_FAST_INIT_ACQUIRE_SHARED), MAXULONG);

    State.Value = 0;
    KeAcquireSpinLock(&FastResource->SpinLock, &OldIrql);

    if (Flags & EXP_FAST_INIT_ACQUIRE_EXCLUSIVE)
    {
        State.Exclusive = 1;
        FastResource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = KeGetCurrentThread();
        FastResource->ExclusiveOwnerEntry.RecursiveReferenceCount = 1;
    }
    else if (Flags & EXP_FAST_INIT_ACQUIRE_SHARED)
    {
        ASSERT(OwnerEntry != NULL);
        State.ShareCount = 1;
        ExpFastOwn(FastResource, OwnerEntry);
    }

    FastResource->LockWord.Value = State.Value;
    KeReleaseSpinLock(&FastResource->SpinLock, OldIrql);
}

VOID
NTAPI
ExReinitializeFastResource(
    _Inout_ PVOID Resource)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    ExpCheckFastResource(FastResource, APC_LEVEL);

    if (FastResource->LockWord.Value != 0)
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_HELD, (ULONG_PTR)Resource, 0, 0);

    FastResource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = NULL;
    FastResource->ExclusiveOwnerEntry.RecursiveReferenceCount = 0;
    FastResource->Flag &= EXP_FAST_FLAG_INITIALIZED | EXP_FAST_FLAG_INIT_1 | EXP_FAST_FLAG_INIT_8;
    FastResource->NumberOfSharedWaiters = 0;
    FastResource->ContentionCount = 0;
}

VOID
NTAPI
ExpDeleteFastResource(
    _Inout_ PVOID Resource)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    ExpCheckFastResource(FastResource, APC_LEVEL);

    if (FastResource->LockWord.Value != 0)
        KeBugCheckEx(FAST_ERESOURCE_PRECONDITION_VIOLATION, EXP_FAST_VIOLATION_HELD, (ULONG_PTR)Resource, 0, 0);

    FastResource->Flag &= ~EXP_FAST_FLAG_INITIALIZED;
}

BOOLEAN
NTAPI
ExAcquireFastResourceWithFlags(
    _Inout_ PVOID Resource,
    _Inout_opt_ PVOID OwnerEntry,
    _In_ ULONG Flags)
{
    return ExpFastAcquire(Resource, OwnerEntry, Flags);
}

BOOLEAN
NTAPI
ExpAcquireFastResourceExclusive(
    _Inout_ PVOID Resource,
    _Inout_opt_ PVOID OwnerEntry,
    _In_ BOOLEAN Wait)
{
    return ExpFastAcquire(Resource, OwnerEntry, EXP_FAST_ACQUIRE_EXCLUSIVE | (Wait ? EXP_FAST_ACQUIRE_WAIT : 0));
}

BOOLEAN
NTAPI
ExpAcquireFastResourceShared(
    _Inout_ PVOID Resource,
    _Inout_ PVOID OwnerEntry,
    _In_ BOOLEAN Wait)
{
    return ExpFastAcquire(Resource, OwnerEntry, EXP_FAST_ACQUIRE_SHARED | (Wait ? EXP_FAST_ACQUIRE_WAIT : 0));
}

BOOLEAN
NTAPI
ExAcquireFastResourceSharedStarveExclusive(
    _Inout_ PVOID Resource,
    _Inout_ PVOID OwnerEntry,
    _In_ BOOLEAN Wait)
{
    return ExpFastAcquire(Resource, OwnerEntry, EXP_FAST_ACQUIRE_STARVE | (Wait ? EXP_FAST_ACQUIRE_WAIT : 0));
}

VOID
NTAPI
ExReleaseFastResourceExclusive(
    _Inout_ PVOID Resource)
{
    ExpCheckFastResource(Resource, DISPATCH_LEVEL);
    ExpFastReleaseExclusive(Resource, FALSE);
}

VOID
NTAPI
ExReleaseFastResourceShared(
    _Inout_ PVOID Resource,
    _Inout_ PVOID OwnerEntry)
{
    ExpCheckFastResource(Resource, DISPATCH_LEVEL);
    ExpFastReleaseShared(Resource, OwnerEntry);
}

VOID
NTAPI
ExpReleaseFastResource(
    _Inout_ PVOID Resource,
    _Inout_opt_ PVOID OwnerEntry)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    ExpCheckFastResource(FastResource, DISPATCH_LEVEL);

    if (FastResource->LockWord.Exclusive)
        ExpFastReleaseExclusive(FastResource, FALSE);
    else
        ExpFastReleaseShared(FastResource, OwnerEntry);
}

VOID
NTAPI
ExConvertFastResourceExclusiveToShared(
    _Inout_ PVOID Resource,
    _Inout_ PVOID OwnerEntry)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;
    FAST_ERESOURCE_LOCK_STATE State;
    PEXP_FAST_WAITER Woken;
    KIRQL OldIrql;

    ExpCheckFastResource(FastResource, DISPATCH_LEVEL);

    KeAcquireSpinLock(&FastResource->SpinLock, &OldIrql);

    ASSERT(ExpFastOwnsExclusive(FastResource));
    ASSERT(FastResource->ExclusiveOwnerEntry.RecursiveReferenceCount == 1);

    FastResource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = NULL;
    FastResource->ExclusiveOwnerEntry.RecursiveReferenceCount = 0;

    State.Value = FastResource->LockWord.Value;
    State.Exclusive = 0;
    State.ShareCount = 1;
    FastResource->LockWord.Value = State.Value;
    ExpFastOwn(FastResource, OwnerEntry);

    Woken = ExpFastGrant(FastResource, TRUE);

    KeReleaseSpinLock(&FastResource->SpinLock, OldIrql);
    ExpFastWake(Woken);
}

BOOLEAN
NTAPI
ExTryToConvertFastResourceSharedToExclusive(
    _Inout_ PVOID Resource,
    _Inout_ PVOID OwnerEntry)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;
    PFAST_OWNER_ENTRY_INTERNAL Entry = OwnerEntry;
    FAST_ERESOURCE_LOCK_STATE State;
    BOOLEAN Converted = FALSE;
    KIRQL OldIrql;

    ExpCheckFastResource(FastResource, DISPATCH_LEVEL);

    KeAcquireSpinLock(&FastResource->SpinLock, &OldIrql);

    State.Value = FastResource->LockWord.Value;
    ASSERT(Entry->LockAddress == FastResource);

    if (!State.Exclusive && State.ShareCount == 1 && Entry->RecursiveReferenceCount == 1)
    {
        ExpFastUnlink(Entry);

        State.ShareCount = 0;
        State.Exclusive = 1;
        FastResource->LockWord.Value = State.Value;
        FastResource->ExclusiveOwnerEntry.ThreadAddressAndDisowned = KeGetCurrentThread();
        FastResource->ExclusiveOwnerEntry.RecursiveReferenceCount = 1;
        Converted = TRUE;
    }

    KeReleaseSpinLock(&FastResource->SpinLock, OldIrql);
    return Converted;
}

VOID
NTAPI
ExDisownFastResource(
    _Inout_ PVOID Resource,
    _Inout_opt_ PVOID OwnerEntry)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;
    KIRQL OldIrql;

    ExpCheckFastResource(FastResource, DISPATCH_LEVEL);

    KeAcquireSpinLock(&FastResource->SpinLock, &OldIrql);

    if (FastResource->LockWord.Exclusive)
    {
        ASSERT(ExpFastOwnsExclusive(FastResource));
        FastResource->ExclusiveOwnerEntry.ThreadAddressAndDisowned =
            (PVOID)((ULONG_PTR)FastResource->ExclusiveOwnerEntry.ThreadAddressAndDisowned | EXP_FAST_DISOWNED);
    }
    else
    {
        ASSERT(((PFAST_OWNER_ENTRY_INTERNAL)OwnerEntry)->LockAddress == FastResource);
        ExpFastDisown(OwnerEntry);
    }

    KeReleaseSpinLock(&FastResource->SpinLock, OldIrql);
}

VOID
NTAPI
ExReleaseDisownedFastResourceExclusive(
    _Inout_ PVOID Resource)
{
    ExpCheckFastResource(Resource, DISPATCH_LEVEL);
    ExpFastReleaseExclusive(Resource, TRUE);
}

VOID
NTAPI
ExReleaseDisownedFastResourceShared(
    _Inout_ PVOID Resource,
    _Inout_ PVOID OwnerEntry)
{
    ExpCheckFastResource(Resource, DISPATCH_LEVEL);
    ASSERT(ExpFastEntryDisowned(OwnerEntry));
    ExpFastReleaseShared(Resource, OwnerEntry);
}

VOID
NTAPI
ExReleaseDisownedFastResource(
    _Inout_ PVOID Resource,
    _Inout_opt_ PVOID OwnerEntry)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    if (FastResource->LockWord.Exclusive)
        ExReleaseDisownedFastResourceExclusive(Resource);
    else
        ExReleaseDisownedFastResourceShared(Resource, OwnerEntry);
}

VOID
NTAPI
ExMoveFastResourceOwnershipWithFlags(
    _Inout_ PVOID Resource,
    _Inout_opt_ PVOID OwnerEntry,
    _Inout_opt_ PVOID NewOwnerEntry,
    _In_ ULONG Flags)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    /* TODO: moving a shared hold onto another owner entry is not done; a shared hold can only be disowned */
    UNREFERENCED_PARAMETER(NewOwnerEntry);

    if (!(Flags & EXP_FAST_MOVE_DISOWN))
        return;

    ExDisownFastResource(Resource, FastResource->LockWord.Exclusive ? NULL : OwnerEntry);
}

BOOLEAN
NTAPI
ExpIsFastResourceHeld(
    _In_ PVOID Resource)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;
    FAST_ERESOURCE_LOCK_STATE State;
    BOOLEAN Held = FALSE;
    PLIST_ENTRY Head, Link;
    KIRQL OldIrql;

    ExpCheckFastResource(FastResource, DISPATCH_LEVEL);

    State.Value = FastResource->LockWord.Value;
    if (State.Value == 0)
        return FALSE;

    if (State.Exclusive)
        return ExpFastOwnsExclusive(FastResource);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Head = ExpFastOwnerList();
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, FAST_OWNER_ENTRY_INTERNAL, ListEntry)->LockAddress == Resource)
        {
            Held = TRUE;
            break;
        }
    }
    KeLowerIrql(OldIrql);

    return Held;
}

BOOLEAN
NTAPI
ExpIsFastResourceHeldExclusive(
    _In_ PVOID Resource)
{
    ExpCheckFastResource(Resource, DISPATCH_LEVEL);
    return ExpFastOwnsExclusive(Resource);
}

BOOLEAN
NTAPI
ExpIsFastResourceContended(
    _In_ PVOID Resource)
{
    PFAST_ERESOURCE_INTERNAL FastResource = Resource;

    ExpCheckFastResource(FastResource, DISPATCH_LEVEL);
    return (BOOLEAN)(FastResource->NumberOfSharedWaiters != 0 || FastResource->ExclusiveWaiters.Head != NULL);
}

/* EOF */
