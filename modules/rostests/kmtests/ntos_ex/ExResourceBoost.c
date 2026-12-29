/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Priority boost of executive resource owners by their waiters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define OWNER_PRIORITY 6
#define WAITER_PRIORITY 12
#define BOOSTED_PRIORITY (LOW_REALTIME_PRIORITY - 1)

#define MAX_OWNERS 2

typedef enum _OWNER_KIND
{
    OwnerExclusive,
    OwnerShared,
    OwnerPointerThread,
    OwnerPointerStorage
} OWNER_KIND;

typedef struct _BOOST_OWNER
{
    PERESOURCE Resource;
    OWNER_KIND Kind;
    KPRIORITY Priority;
    ULONG_PTR Storage;
    KEVENT Acquired;
    KEVENT Release;
    HANDLE Handle;
    PKTHREAD Thread;
} BOOST_OWNER, *PBOOST_OWNER;

typedef struct _BOOST_WAITER
{
    PERESOURCE Resource;
    HANDLE Handle;
} BOOST_WAITER, *PBOOST_WAITER;

static
VOID
NTAPI
OwnerThread(
    _In_ PVOID Context)
{
    PBOOST_OWNER Owner = Context;
    ERESOURCE_THREAD Name = (ERESOURCE_THREAD)KeGetCurrentThread();
    LARGE_INTEGER Timeout;

    KeSetPriorityThread(KeGetCurrentThread(), Owner->Priority);

    KeEnterCriticalRegion();

    if (Owner->Kind == OwnerShared)
        ExAcquireResourceSharedLite(Owner->Resource, TRUE);
    else
        ExAcquireResourceExclusiveLite(Owner->Resource, TRUE);

    if (Owner->Kind == OwnerPointerThread)
    {
        Name |= 3;
        ExSetResourceOwnerPointerEx(Owner->Resource, (PVOID)Name, FLAG_OWNER_POINTER_IS_THREAD);
    }
    else if (Owner->Kind == OwnerPointerStorage)
    {
        Name = (ERESOURCE_THREAD)&Owner->Storage | 3;
        ExSetResourceOwnerPointerEx(Owner->Resource, (PVOID)Name, 0);
    }

    KeSetEvent(&Owner->Acquired, IO_NO_INCREMENT, FALSE);

    Timeout.QuadPart = -10 * 1000 * 1000 * 10LL;
    KeWaitForSingleObject(&Owner->Release, Executive, KernelMode, FALSE, &Timeout);

    ExReleaseResourceForThreadLite(Owner->Resource, Name);

    KeLeaveCriticalRegion();

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
VOID
NTAPI
WaiterThread(
    _In_ PVOID Context)
{
    PBOOST_WAITER Waiter = Context;

    KeSetPriorityThread(KeGetCurrentThread(), WAITER_PRIORITY);

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(Waiter->Resource, TRUE);
    ExReleaseResourceLite(Waiter->Resource);
    KeLeaveCriticalRegion();

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static
NTSTATUS
StartSystemThread(
    _In_ PKSTART_ROUTINE Routine,
    _In_ PVOID Context,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;

    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);

    return PsCreateSystemThread(Handle, THREAD_ALL_ACCESS, &ObjectAttributes, NULL, NULL, Routine, Context);
}

static
VOID
JoinSystemThread(
    _In_ HANDLE Handle)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    Timeout.QuadPart = -10 * 1000 * 1000 * 15LL;
    Status = ZwWaitForSingleObject(Handle, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ZwClose(Handle);
}

typedef struct _BOOST_CASE
{
    PCSTR Name;
    OWNER_KIND Kind;
    ULONG OwnerCount;
    BOOLEAN DisableBoost;
    KPRIORITY Expected;
    PERESOURCE Resource;
    BOOST_OWNER Owners[MAX_OWNERS];
    BOOST_WAITER Waiter;
    KPRIORITY Seen[MAX_OWNERS];
    ULONG Started;
    BOOLEAN WaiterStarted;
} BOOST_CASE, *PBOOST_CASE;

static
VOID
StartCase(
    _Inout_ PBOOST_CASE Case)
{
    LARGE_INTEGER Interval;
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    ULONG Index;
    ULONG Spins;

    Case->Resource = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Case->Resource), 'tsoB');
    if (skip(Case->Resource != NULL, "%s: no pool\n", Case->Name))
        return;

    ExInitializeResourceLite(Case->Resource);
    if (Case->DisableBoost)
        ExDisableResourceBoostLite(Case->Resource);

    for (Index = 0; Index < Case->OwnerCount; Index++)
    {
        PBOOST_OWNER Owner = &Case->Owners[Index];

        RtlZeroMemory(Owner, sizeof(*Owner));
        Owner->Resource = Case->Resource;
        Owner->Kind = Case->Kind;
        Owner->Priority = OWNER_PRIORITY + (KPRIORITY)Index;
        KeInitializeEvent(&Owner->Acquired, NotificationEvent, FALSE);
        KeInitializeEvent(&Owner->Release, NotificationEvent, FALSE);

        Status = StartSystemThread(OwnerThread, Owner, &Owner->Handle);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;

        Status = ObReferenceObjectByHandle(Owner->Handle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Owner->Thread, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);

        Timeout.QuadPart = -10 * 1000 * 1000 * 5LL;
        Status = KeWaitForSingleObject(&Owner->Acquired, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);

        Case->Started++;
    }

    RtlZeroMemory(&Case->Waiter, sizeof(Case->Waiter));
    Case->Waiter.Resource = Case->Resource;
    Status = StartSystemThread(WaiterThread, &Case->Waiter, &Case->Waiter.Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Case->WaiterStarted = TRUE;

    Interval.QuadPart = -10 * 1000;
    for (Spins = 0; (Spins < 1000) && (ExGetExclusiveWaiterCount(Case->Resource) == 0); Spins++)
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
    ok_eq_ulong(ExGetExclusiveWaiterCount(Case->Resource), 1UL);
}

static
BOOLEAN
CaseBoosted(
    _In_ PBOOST_CASE Case)
{
    ULONG Index;

    if (Case->Expected < 0)
        return TRUE;

    for (Index = 0; Index < Case->Started; Index++)
    {
        if ((Case->Owners[Index].Thread == NULL) || (KeQueryPriorityThread(Case->Owners[Index].Thread) != Case->Expected))
            return FALSE;
    }

    return TRUE;
}

static
VOID
FinishCase(
    _Inout_ PBOOST_CASE Case)
{
    ULONG Index;

    if (Case->Resource == NULL)
        return;

    for (Index = 0; Index < Case->Started; Index++)
        Case->Seen[Index] = (Case->Owners[Index].Thread != NULL) ? KeQueryPriorityThread(Case->Owners[Index].Thread) : -1;

    for (Index = 0; Index < Case->Started; Index++)
        KeSetEvent(&Case->Owners[Index].Release, IO_NO_INCREMENT, FALSE);

    for (Index = 0; Index < Case->Started; Index++)
    {
        JoinSystemThread(Case->Owners[Index].Handle);
        if (Case->Owners[Index].Thread != NULL)
            ObDereferenceObject(Case->Owners[Index].Thread);
    }

    if (Case->WaiterStarted)
        JoinSystemThread(Case->Waiter.Handle);

    for (Index = 0; Index < Case->Started; Index++)
    {
        ok(Case->Seen[Index] == ((Case->Expected < 0) ? Case->Owners[Index].Priority : Case->Expected),
           "%s: owner %lu at priority %ld, expected %ld\n", Case->Name, Index, Case->Seen[Index],
           (Case->Expected < 0) ? Case->Owners[Index].Priority : Case->Expected);
    }

    ExDeleteResourceLite(Case->Resource);
    ExFreePoolWithTag(Case->Resource, 'tsoB');
}

/* The last case boosts: once it has, every earlier waiter has also ended its first 500 ms pass */
static
VOID
RunCases(
    _Inout_updates_(Count) PBOOST_CASE Cases,
    _In_ ULONG Count)
{
    LARGE_INTEGER Interval;
    ULONGLONG Deadline;
    BOOLEAN Boosted;
    ULONG Index;

    ASSERT(Cases[Count - 1].Expected >= 0);

    for (Index = 0; Index < Count; Index++)
        StartCase(&Cases[Index]);

    Interval.QuadPart = -10 * 1000;
    Deadline = KeQueryInterruptTime() + 2ULL * 10 * 1000 * 1000;
    do
    {
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        Boosted = TRUE;
        for (Index = 0; Index < Count; Index++)
            Boosted = Boosted && CaseBoosted(&Cases[Index]);
    } while (!Boosted && (KeQueryInterruptTime() < Deadline));

    for (Index = 0; Index < Count; Index++)
        FinishCase(&Cases[Index]);
}

START_TEST(ExResourceBoost)
{
    BOOST_CASE Cases[] =
    {
        { "boost disabled", OwnerExclusive, 1, TRUE, -1 },
        { "shared owners", OwnerShared, 2, FALSE, BOOSTED_PRIORITY },
        { "exclusive owner", OwnerExclusive, 1, FALSE, BOOSTED_PRIORITY },
    };

    RunCases(Cases, RTL_NUMBER_OF(Cases));
}

START_TEST(ExResourceBoostOwnerPointer)
{
    BOOST_CASE Cases[] =
    {
        { "owner pointer naming storage", OwnerPointerStorage, 1, FALSE, -1 },
        { "owner pointer naming a thread", OwnerPointerThread, 1, FALSE, BOOSTED_PRIORITY },
    };

    RunCases(Cases, RTL_NUMBER_OF(Cases));
}

typedef enum
{
    Exclusive, Shared, Critical, Fast, Guarded, Mutant, LockCount
} LOCK_KIND;

typedef enum
{
    Contended, Nested, Withdraw, ChangeBase, SetPriority, Reverse, Equal, Readers, Recursive, CaseCount
} CASE_KIND;

typedef union
{
    ERESOURCE Resource;
    FAST_MUTEX FastMutex;
    KGUARDED_MUTEX GuardedMutex;
    KMUTANT Mutex;
} TEST_LOCK;

typedef struct
{
    LOCK_KIND Kind;
    TEST_LOCK *Lock;
    KPRIORITY Priority;
    BOOLEAN Try;
    BOOLEAN Cancel;
    BOOLEAN Stop;
    KEVENT Start;
    KEVENT Entering;
    KEVENT Cancelled;
    KEVENT Finish;
    KQUEUE Queue;
    LIST_ENTRY Running;
    LIST_ENTRY Blocked;
    PKTHREAD Thread;
    PLIST_ENTRY Token;
    NTSTATUS Status;
    HANDLE Handle;
} WAITER;

typedef struct
{
    LOCK_KIND Kind;
    TEST_LOCK Locks[2];
    CASE_KIND Scenario;
    ULONG Depth;
    KEVENT Ready;
    KEVENT Next;
    PKTHREAD Owner;
    KPRIORITY SystemBase;
    WAITER Waiters[2];
} TEST_CASE;

static VOID
Signal(PKEVENT Event)
{
    KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
}

static VOID
Wait(PKEVENT Event)
{
    NTSTATUS Status = KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL);

    ok_eq_hex(Status, STATUS_SUCCESS);
}

static BOOLEAN
Start(PKSTART_ROUTINE Routine, PVOID Context, PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(Handle, SYNCHRONIZE, &Attributes, NULL, NULL, Routine, Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status);
}

static VOID
Join(HANDLE Handle)
{
    NTSTATUS Status = ZwWaitForSingleObject(Handle, FALSE, NULL);

    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = ZwClose(Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
}

static NTSTATUS
Initialize(LOCK_KIND Kind, TEST_LOCK *Lock)
{
    switch (Kind)
    {
        case Exclusive:
        case Shared:
        case Critical:
            return ExInitializeResourceLite(&Lock->Resource);
        case Fast:
            ExInitializeFastMutex(&Lock->FastMutex);
            break;
        case Guarded:
            KeInitializeGuardedMutex(&Lock->GuardedMutex);
            break;
        case Mutant:
            KeInitializeMutex(&Lock->Mutex, 0);
            break;
        default:
            return STATUS_INVALID_PARAMETER;
    }
    return STATUS_SUCCESS;
}

static VOID
Acquire(LOCK_KIND Kind, TEST_LOCK *Lock)
{
    switch (Kind)
    {
        case Exclusive:
            ExEnterCriticalRegionAndAcquireResourceExclusive(&Lock->Resource);
            break;
        case Shared:
            ExEnterCriticalRegionAndAcquireResourceShared(&Lock->Resource);
            break;
        case Critical:
            KeEnterCriticalRegion();
            ExAcquireResourceExclusiveLite(&Lock->Resource, TRUE);
            break;
        case Fast:
            ExAcquireFastMutex(&Lock->FastMutex);
            break;
        case Guarded:
            KeAcquireGuardedMutex(&Lock->GuardedMutex);
            break;
        case Mutant:
            KeWaitForSingleObject(&Lock->Mutex, Executive, KernelMode, FALSE, NULL);
            break;
        default:
            break;
    }
}

static VOID
Release(LOCK_KIND Kind, TEST_LOCK *Lock)
{
    switch (Kind)
    {
        case Exclusive:
        case Shared:
            ExReleaseResourceAndLeaveCriticalRegion(&Lock->Resource);
            break;
        case Critical:
            ExReleaseResourceLite(&Lock->Resource);
            KeLeaveCriticalRegion();
            break;
        case Fast:
            ExReleaseFastMutex(&Lock->FastMutex);
            break;
        case Guarded:
            KeReleaseGuardedMutex(&Lock->GuardedMutex);
            break;
        case Mutant:
            KeReleaseMutex(&Lock->Mutex, FALSE);
            break;
        default:
            break;
    }
}

static BOOLEAN
TryExclusive(LOCK_KIND Kind, TEST_LOCK *Lock)
{
    BOOLEAN Result;

    if (Kind == Fast)
        return ExTryToAcquireFastMutex(&Lock->FastMutex);
    if (Kind == Guarded)
        return KeTryToAcquireGuardedMutex(&Lock->GuardedMutex);

    KeEnterCriticalRegion();
    Result = ExAcquireResourceExclusiveLite(&Lock->Resource, FALSE);
    if (!Result)
        KeLeaveCriticalRegion();
    return Result;
}

static VOID NTAPI
LockOwnerThread(PVOID Parameter)
{
    TEST_CASE *Test = Parameter;
    ULONG Index;

    KeSetSystemAffinityThread(AFFINITY_MASK(0));
    Test->Owner = KeGetCurrentThread();
    KeSetBasePriorityThread(Test->Owner, 0);
    Test->SystemBase = KeQueryPriorityThread(Test->Owner);
    KeSetPriorityThread(Test->Owner, 8);
    for (Index = 0; Index < Test->Depth; ++Index)
        Acquire(Test->Kind, &Test->Locks[Index]);
    if (Test->Scenario == Recursive)
        Acquire(Test->Kind, &Test->Locks[0]);
    Signal(&Test->Ready);
    if (Test->Scenario == Recursive)
    {
        Wait(&Test->Next);
        Release(Test->Kind, &Test->Locks[0]);
        Signal(&Test->Ready);
    }
    while (Index)
    {
        Wait(&Test->Next);
        --Index;
        Release(Test->Kind, &Test->Locks[Index]);
        Signal(&Test->Ready);
    }
    Wait(&Test->Next);
    KeRevertToUserAffinityThread();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID NTAPI
LockWaiterThread(PVOID Parameter)
{
    WAITER *Waiter = Parameter;
    PVOID Objects[] = { &Waiter->Lock->Mutex, &Waiter->Cancelled };

    KeSetSystemAffinityThread(AFFINITY_MASK(0));
    Wait(&Waiter->Start);
    if (!Waiter->Stop)
    {
        Waiter->Thread = KeGetCurrentThread();
        KeSetPriorityThread(Waiter->Thread, Waiter->Priority);
        if (!Waiter->Try)
            Waiter->Token = KeRemoveQueue(&Waiter->Queue, KernelMode, NULL);
        Signal(&Waiter->Entering);
        if (Waiter->Try)
            Waiter->Status = TryExclusive(Waiter->Kind, Waiter->Lock) ? STATUS_SUCCESS : STATUS_LOCK_NOT_GRANTED;
        else if (Waiter->Cancel)
            Waiter->Status = KeWaitForMultipleObjects(2, Objects, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        else
        {
            Acquire(Waiter->Kind, Waiter->Lock);
            Waiter->Status = STATUS_SUCCESS;
        }
        if (Waiter->Status == STATUS_SUCCESS)
            Release(Waiter->Kind, Waiter->Lock);
        if (!Waiter->Try && !Waiter->Cancel)
            Wait(&Waiter->Finish);
    }
    KeRevertToUserAffinityThread();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static BOOLEAN
PrepareWaiter(TEST_CASE *Test, ULONG Index, CASE_KIND Scenario)
{
    WAITER *Waiter = &Test->Waiters[Index];

    Waiter->Kind = Test->Kind == Shared ? Exclusive : Test->Kind;
    if (Scenario == Readers)
        Waiter->Kind = Shared;
    Waiter->Priority = Index && Scenario != Equal ? 20 : 12;
    Waiter->Lock = &Test->Locks[Scenario == Nested ? Index : 0];
    if (Scenario == Reverse)
        Waiter->Lock = &Test->Locks[1 - Index];
    Waiter->Cancel = Index && Scenario == Withdraw && Test->Kind == Mutant;
    Waiter->Try = Index && Scenario == Withdraw && Test->Kind != Mutant;
    KeInitializeEvent(&Waiter->Start, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Waiter->Entering, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Waiter->Cancelled, NotificationEvent, FALSE);
    KeInitializeEvent(&Waiter->Finish, SynchronizationEvent, FALSE);
    KeInitializeQueue(&Waiter->Queue, 1);
    return Start(LockWaiterThread, Waiter, &Waiter->Handle);
}

static VOID
Block(WAITER *Waiter, ULONG Count)
{
    PLIST_ENTRY Entry;

    if (!Waiter->Try)
    {
        /* Only the waiter's blocking transition lets another thread take the second entry. */
        KeInsertQueue(&Waiter->Queue, &Waiter->Running);
        KeInsertQueue(&Waiter->Queue, &Waiter->Blocked);
    }
    Signal(&Waiter->Start);
    Wait(&Waiter->Entering);
    if (Waiter->Try)
    {
        Join(Waiter->Handle);
        Waiter->Handle = NULL;
        ok_eq_hex(Waiter->Status, STATUS_LOCK_NOT_GRANTED);
        return;
    }
    Entry = KeRemoveQueue(&Waiter->Queue, KernelMode, NULL);
    ok_eq_pointer(Entry, &Waiter->Blocked);
    ok_eq_pointer(Waiter->Token, &Waiter->Running);
    ok_eq_long(KeQueryPriorityThread(Waiter->Thread), Waiter->Priority);
    if (Waiter->Kind == Exclusive || Waiter->Kind == Critical)
        ok_eq_ulong(ExGetExclusiveWaiterCount(&Waiter->Lock->Resource), Count);
    if (Waiter->Kind == Shared)
        ok_eq_ulong(ExGetSharedWaiterCount(&Waiter->Lock->Resource), Count);
}

static VOID
Observe(TEST_CASE *Test, CASE_KIND Scenario)
{
    WAITER *High = &Test->Waiters[1];
    static const char * const Names[] = { "exclusive", "shared", "critical", "fast", "guarded", "mutant" };
    static const char * const Cases[] = { "contended", "nested", "withdraw", "base", "set", "reverse", "equal", "readers", "recursive" };
    LOCK_KIND Kind = Test->Kind;
    BOOLEAN Floors = Kind == Fast || Kind == Guarded;
    BOOLEAN Reset = Scenario == ChangeBase || Scenario == SetPriority;
    KPRIORITY First = Kind == Mutant ? 8 : 12;
    KPRIORITY Second = (High->Try || Scenario == Equal) ? First : (Floors ? 20 : (Kind == Mutant ? 8 : 15));
    KPRIORITY Expected, Actual;
    LONG Previous;

    C_ASSERT(RTL_NUMBER_OF(Names) == LockCount);
    C_ASSERT(RTL_NUMBER_OF(Cases) == CaseCount);

    Wait(&Test->Ready);
    ok_eq_long(KeQueryPriorityThread(Test->Owner), 8);
    Block(&Test->Waiters[0], 1);
    Actual = KeQueryPriorityThread(Test->Owner);
    ok(Actual == First, "%s %s after 12 got %ld expected %ld\n", Names[Kind], Cases[Scenario], Actual, First);
    Block(High, Test->Depth == 2 ? 1 : 2);
    Actual = KeQueryPriorityThread(Test->Owner);
    ok(Actual == Second, "%s %s after %ld got %ld expected %ld\n", Names[Kind], Cases[Scenario], High->Priority, Actual, Second);
    if (High->Cancel)
    {
        Signal(&High->Cancelled);
        Join(High->Handle);
        High->Handle = NULL;
        ok_eq_hex(High->Status, STATUS_WAIT_1);
        ok_eq_long(KeQueryPriorityThread(Test->Owner), First);
    }
    if (Reset)
    {
        if (Scenario == ChangeBase)
        {
            Previous = KeSetBasePriorityThread(Test->Owner, 10 - Test->SystemBase);
            ok_eq_long(Previous, 8 - Test->SystemBase);
        }
        else
        {
            Previous = KeSetPriorityThread(Test->Owner, 10);
            ok_eq_long(Previous, Second);
        }
        Expected = Floors ? Second : 10;
        Actual = KeQueryPriorityThread(Test->Owner);
        ok(Actual == Expected, "%s %s changed got %ld expected %ld\n", Names[Kind], Cases[Scenario], Actual, Expected);
    }
    if (Test->Depth == 2 || Scenario == Recursive)
    {
        Signal(&Test->Next);
        Wait(&Test->Ready);
        Actual = KeQueryPriorityThread(Test->Owner);
        Expected = Scenario == Recursive ? Second : (Floors ? (Scenario == Reverse ? Second : First) : 8);
        ok(Actual == Expected, "%s %s outer got %ld expected %ld\n", Names[Kind], Cases[Scenario], Actual, Expected);
    }
    Signal(&Test->Next);
    Wait(&Test->Ready);
    Actual = KeQueryPriorityThread(Test->Owner);
    Expected = Reset ? 10 : 8;
    ok(Actual == Expected, "%s %s release got %ld expected %ld\n", Names[Kind], Cases[Scenario], Actual, Expected);
    Signal(&Test->Next);
}

static VOID
RunCase(TEST_CASE *Test, LOCK_KIND Kind, CASE_KIND Scenario)
{
    ULONG Initialized = 0, Started = 0;
    HANDLE Owner;
    NTSTATUS Status;

    RtlZeroMemory(Test, sizeof(*Test));
    Test->Kind = Kind;
    Test->Scenario = Scenario;
    Test->Depth = (Scenario == Nested || Scenario == Reverse) ? 2 : 1;
    KeInitializeEvent(&Test->Ready, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Test->Next, SynchronizationEvent, FALSE);
    while (Initialized < Test->Depth)
    {
        Status = Initialize(Kind, &Test->Locks[Initialized]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            break;
        ++Initialized;
    }
    if (Initialized == Test->Depth)
    {
        while (Started < RTL_NUMBER_OF(Test->Waiters) && PrepareWaiter(Test, Started, Scenario))
            ++Started;
    }
    if (Started == RTL_NUMBER_OF(Test->Waiters) && Start(LockOwnerThread, Test, &Owner))
    {
        Observe(Test, Scenario);
        Join(Owner);
    }
    else
    {
        while (Started)
        {
            WAITER *Waiter = &Test->Waiters[--Started];

            Waiter->Stop = TRUE;
            Signal(&Waiter->Start);
            Join(Waiter->Handle);
        }
    }
    while (Started)
    {
        WAITER *Waiter = &Test->Waiters[--Started];

        if (Waiter->Handle)
        {
            Signal(&Waiter->Finish);
            Join(Waiter->Handle);
            ok_eq_hex(Waiter->Status, STATUS_SUCCESS);
        }
        ok_eq_pointer(KeRundownQueue(&Waiter->Queue), NULL);
    }
    if (Kind == Exclusive || Kind == Shared || Kind == Critical)
    {
        while (Initialized)
        {
            Status = ExDeleteResourceLite(&Test->Locks[--Initialized].Resource);
            ok_eq_hex(Status, STATUS_SUCCESS);
        }
    }
}

static VOID NTAPI
ObserverThread(PVOID Context)
{
    TEST_CASE *Test = Context;
    LOCK_KIND Kind = Test->Kind, End = Kind == Exclusive ? Fast : (Kind == Fast ? Guarded : LockCount);
    CASE_KIND Scenario;

    KeSetSystemAffinityThread(AFFINITY_MASK(0));
    for (; Kind < End; ++Kind)
    {
        for (Scenario = Contended; Scenario < CaseCount; ++Scenario)
        {
            if (Scenario >= Readers && Kind != Exclusive)
                continue;
            RunCase(Context, Kind, Scenario);
        }
    }
    KeRevertToUserAffinityThread();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID
Run(LOCK_KIND Begin)
{
    HANDLE Observer;
    TEST_CASE *Test = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Test), 'tOwL');

    ok(Test != NULL, "No storage for lock owner test\n");
    if (!Test)
        return;
    Test->Kind = Begin;
    if (Start(ObserverThread, Test, &Observer))
        Join(Observer);
    ExFreePoolWithTag(Test, 'tOwL');
}

START_TEST(ExLockOwnerResource)
{
    Run(Exclusive);
}

START_TEST(ExLockOwnerFast)
{
    Run(Fast);
}

START_TEST(ExLockOwnerOther)
{
    Run(Guarded);
}
