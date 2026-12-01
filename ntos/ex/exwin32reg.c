/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Per-session registry, records and body index of the window manager's object bodies
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <ntoskrnl.h>
#include <internal/exwin32reg.h>
#define NDEBUG
#include <debug.h>

#ifndef ExpWin32RetireTestPoint
#define ExpWin32RetireTestPoint(Registry, Point) ((VOID)0)
#endif

#define TAG_WIN32_REGISTRY 'rWxE'
#define TAG_WIN32_RECORD 'cWxE'

#define EXP_WIN32_RETIRE_RETRY_LIMIT 4

typedef enum _EXP_WIN32_SWEEP_STATE
{
    ExpWin32SweepNone = 0,
    ExpWin32SweepRunning,
    ExpWin32SweepDone
} EXP_WIN32_SWEEP_STATE;

typedef struct _EX_WIN32_REGISTRY_PRIVATE
{
    EX_WIN32_REGISTRY Public;
    EX_RETIRE_QUEUE Queue;
    LIST_ENTRY RetiringLink;
    PKTHREAD RetiringThread;
    BOOLEAN Completed;
} EX_WIN32_REGISTRY_PRIVATE, *PEX_WIN32_REGISTRY_PRIVATE;

typedef struct _EX_WIN32_RECORD_PRIVATE
{
    EX_WIN32_RECORD Public;
    EX_RETIRE_ENTRY Entry;
    EX_WIN32_RETIRE_STATE Retire;
    EXP_WIN32_SWEEP_STATE Sweep;
    MM_SESSION_TARGET_WAIT Wait;
} EX_WIN32_RECORD_PRIVATE, *PEX_WIN32_RECORD_PRIVATE;

#define EXP_WIN32_REGISTRY_PRIVATE(Registry) CONTAINING_RECORD((Registry), EX_WIN32_REGISTRY_PRIVATE, Public)
#define EXP_WIN32_RECORD_PRIVATE(Record) CONTAINING_RECORD((Record), EX_WIN32_RECORD_PRIVATE, Public)

static KSPIN_LOCK ExpWin32IndexLock;
static LIST_ENTRY ExpWin32Index[EX_WIN32_INDEX_BUCKETS];
static EX_WIN32_RETIRE_CALLBACKS ExpWin32RetireCallbacks;
static KSPIN_LOCK ExpWin32RetiringLock;
static LIST_ENTRY ExpWin32Retiring;

static
VOID
ExpUnbindWin32RecordDirect(
    _Inout_ PEX_WIN32_RECORD Record);

static
VOID
ExpAssertWin32RetireDetachableLocked(
    _In_ PEX_WIN32_REGISTRY Registry);

static
BOOLEAN
ExpWin32RetireUnprovedLocked(
    _In_ PEX_WIN32_REGISTRY Registry);

static
VOID
ExpWin32RetireRun(
    _In_ PEX_WIN32_REGISTRY Registry,
    _Inout_ PEX_WIN32_RECORD_PRIVATE Private,
    _In_ BOOLEAN Draining)
{
    BOOLEAN Swept;
    PVOID Body;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(ExpWin32RetireCallbacks.Delete != NULL && ExpWin32RetireCallbacks.Free != NULL);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ASSERT(Private->Public.Registry == Registry);
    ASSERT(Private->Public.State == ExWin32RecordBound);
    ASSERT(Private->Retire == ExWin32RetireQueued);
    ASSERT(Private->Sweep != ExpWin32SweepRunning);
    ASSERT(Private->Entry.State == ExRetireEntryRunning);
    Private->Retire = ExWin32RetireClaimed;
    Swept = (Private->Sweep == ExpWin32SweepDone);
    Body = Private->Public.Body;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);

    if (!Swept)
        ExpWin32RetireCallbacks.Delete(Body, Draining);
    ExpUnbindWin32RecordDirect(&Private->Public);
    ExpWin32RetireCallbacks.Free(Body, Draining);
}

static
VOID
NTAPI
ExpWin32RetireWoken(
    _In_ PVOID Context)
{
    PEX_WIN32_RECORD_PRIVATE Private = Context;

    ExSignalRetireWake(&EXP_WIN32_REGISTRY_PRIVATE(Private->Public.Registry)->Queue, &Private->Entry);
}

static
VOID
NTAPI
ExpWin32RetireRoutine(
    _In_ PEX_RETIRE_QUEUE Queue,
    _In_ PEX_RETIRE_ENTRY Entry,
    _In_ BOOLEAN Draining)
{
    PEX_WIN32_RECORD_PRIVATE Private = CONTAINING_RECORD(Entry, EX_WIN32_RECORD_PRIVATE, Entry);
    PEX_WIN32_REGISTRY Registry = &CONTAINING_RECORD(Queue, EX_WIN32_REGISTRY_PRIVATE, Queue)->Public;
    PVOID Session = Registry->MmSession;
    KAPC_STATE ApcState;
    ULONG Generation, Attempt;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Private->Public.Registry == Registry);
    if (Draining)
    {
        ExpWin32RetireRun(Registry, Private, TRUE);
        return;
    }

    ASSERT(Session != NULL);
    for (Attempt = 0;; Attempt++)
    {
        if (Attempt == EXP_WIN32_RETIRE_RETRY_LIMIT)
        {
            ExParkRetireEntry(Queue, Entry);
            ExSignalRetireWake(Queue, Entry);
            return;
        }
        Status = MmAttachSessionTarget(Session, &ApcState, &Generation);
        if (NT_SUCCESS(Status))
        {
            ExpWin32RetireRun(Registry, Private, FALSE);
            MmDetachSession(Session, &ApcState);
            return;
        }
        Private->Wait.Routine = ExpWin32RetireWoken;
        Private->Wait.Context = Private;
        ExParkRetireEntry(Queue, Entry);
        Status = MmParkSessionTarget(Session, Generation, &Private->Wait);
        if (Status == STATUS_PENDING)
            return;
        ExResumeRetireEntry(Queue, Entry);
        if (Status == STATUS_PROCESS_IS_TERMINATING)
        {
            ExGiveRetireEntryToDrain(Queue, Entry);
            return;
        }
        ASSERT(Status == STATUS_RETRY);
    }
}

static
BOOLEAN
NTAPI
ExpWin32RetireCancelPark(
    _In_ PEX_RETIRE_QUEUE Queue,
    _In_ PEX_RETIRE_ENTRY Entry)
{
    PEX_WIN32_RECORD_PRIVATE Private = CONTAINING_RECORD(Entry, EX_WIN32_RECORD_PRIVATE, Entry);
    PEX_WIN32_REGISTRY Registry = &CONTAINING_RECORD(Queue, EX_WIN32_REGISTRY_PRIVATE, Queue)->Public;

    ASSERT(Registry->MmSession != NULL && Private->Public.Registry == Registry);
    return MmCancelSessionTarget(Registry->MmSession, &Private->Wait);
}

static
VOID
NTAPI
ExpWin32RetireJoin(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    PEX_WIN32_REGISTRY Registry = &CONTAINING_RECORD(Queue, EX_WIN32_REGISTRY_PRIVATE, Queue)->Public;

    if (Registry->MmSession != NULL)
        MmJoinSessionTargets(Registry->MmSession);
}

static
VOID
NTAPI
ExpWin32RetireComplete(
    _In_ PEX_RETIRE_QUEUE Queue,
    _In_ PEX_RETIRE_ENTRY Entry)
{
    PEX_WIN32_RECORD_PRIVATE Private = CONTAINING_RECORD(Entry, EX_WIN32_RECORD_PRIVATE, Entry);

    UNREFERENCED_PARAMETER(Queue);
    ASSERT(Entry->State == ExRetireEntryIdle);
    ASSERT(Private->Retire == ExWin32RetireClaimed);
    ASSERT(Private->Public.State == ExWin32RecordUnbound);
    ExDereferenceWin32Record(&Private->Public);
}

static
VOID
NTAPI
ExpWin32RetireQueueFree(
    _In_ PEX_RETIRE_QUEUE Queue)
{
    UNREFERENCED_PARAMETER(Queue);
    ASSERT(FALSE);
}

static
VOID
NTAPI
ExpWin32RetireQueueOwner(
    _In_ PEX_RETIRE_QUEUE Queue,
    _In_ BOOLEAN Reference)
{
    PEX_WIN32_REGISTRY Registry = &CONTAINING_RECORD(Queue, EX_WIN32_REGISTRY_PRIVATE, Queue)->Public;

    if (Reference)
        ExReferenceWin32Registry(Registry);
    else
        ExDereferenceWin32Registry(Registry);
}

static
PLIST_ENTRY
ExpWin32Bucket(
    _In_ PVOID Body)
{
    return &ExpWin32Index[((ULONG_PTR)Body >> 4) % EX_WIN32_INDEX_BUCKETS];
}

static
PEX_WIN32_RECORD
ExpFindWin32RecordLocked(
    _In_ PVOID Body)
{
    PLIST_ENTRY Bucket = ExpWin32Bucket(Body);
    PLIST_ENTRY Entry;
    PEX_WIN32_RECORD Found = NULL;

    ASSERT(Body != NULL);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PEX_WIN32_RECORD Record = CONTAINING_RECORD(Entry, EX_WIN32_RECORD, IndexLink);

        ASSERT(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
        ASSERT(Record->State == ExWin32RecordBound);
        ASSERT(ReadAcquire(&Record->References) > 0);
        if (Record->Body == Body)
        {
            ASSERT(Found == NULL);
            Found = Record;
        }
    }
    return Found;
}

static
VOID
ExpAssertWin32RegistryLocked(
    _In_ PEX_WIN32_REGISTRY Registry)
{
    ULONG Type, Bound = 0;
    PLIST_ENTRY Entry;

    ASSERT(ReadAcquire(&Registry->References) > 0);
    ASSERT(Registry->State <= ExWin32RegistryDetached);
    ASSERT(Registry->State != ExWin32RegistryNew || Registry->ClaimThread == NULL);
    ASSERT(Registry->State != ExWin32RegistryDetached || Registry->MmSession == NULL);
    ASSERT(Registry->State == ExWin32RegistryPublished || Registry->State == ExWin32RegistryClosing ||
           IsListEmpty(&Registry->Admitted));
    for (Type = 0; Type < ExWin32ObjectTypeLimit; Type++)
        Bound += Registry->Bound[Type];
    for (Entry = Registry->Records.Flink; Entry != &Registry->Records; Entry = Entry->Flink)
    {
        ASSERT(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
        ASSERT(Bound > 0);
        Bound--;
    }
    ASSERT(Bound == 0);
}

VOID
NTAPI
ExpInitializeWin32Index(VOID)
{
    ULONG Index;

    KeInitializeSpinLock(&ExpWin32IndexLock);
    for (Index = 0; Index < EX_WIN32_INDEX_BUCKETS; Index++)
        InitializeListHead(&ExpWin32Index[Index]);
    KeInitializeSpinLock(&ExpWin32RetiringLock);
    InitializeListHead(&ExpWin32Retiring);
}

NTSTATUS
NTAPI
ExCreateWin32Registry(
    _In_ ULONG SessionId,
    _Out_ PEX_WIN32_REGISTRY *Registry)
{
    PEX_WIN32_REGISTRY_PRIVATE Private;
    PEX_WIN32_REGISTRY New;

    PAGED_CODE();

    *Registry = NULL;
    Private = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Private), TAG_WIN32_REGISTRY);
    if (Private == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Private, sizeof(*Private));
    InitializeListHead(&Private->RetiringLink);
    New = &Private->Public;
    KeInitializeSpinLock(&New->Lock);
    ExInitializeRetireQueue(&Private->Queue,
                            ExpWin32RetireRoutine,
                            ExpWin32RetireCancelPark,
                            ExpWin32RetireJoin,
                            ExpWin32RetireComplete,
                            ExpWin32RetireQueueFree);
    ExShareRetireQueueLock(&Private->Queue, &New->Lock, ExpWin32RetireQueueOwner);
    New->References = 1;
    New->SessionId = SessionId;
    New->State = ExWin32RegistryNew;
    ExInitializeRundownProtection(&New->Rundown);
    InitializeListHead(&New->Records);
    InitializeListHead(&New->Admitted);
    *Registry = New;
    return STATUS_SUCCESS;
}

VOID
NTAPI
ExReferenceWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    LONG References = InterlockedIncrement(&Registry->References);

    ASSERT(References > 1);
}

VOID
NTAPI
ExDereferenceWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    LONG References = InterlockedDecrement(&Registry->References);

    ASSERT(References >= 0);
    if (References != 0)
        return;

    ASSERT(Registry->State == ExWin32RegistryNew || Registry->State == ExWin32RegistryDetached);
    ASSERT(Registry->MmSession == NULL);
    ASSERT(IsListEmpty(&Registry->Records));
    ASSERT(IsListEmpty(&Registry->Admitted));
    ASSERT(Registry->Prepared == 0);
    ASSERT(EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue.References == 1);
    ASSERT(IsListEmpty(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue.List));
    ASSERT(IsListEmpty(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue.Parked));
    ASSERT(IsListEmpty(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue.DrainOwned));
    ASSERT(EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue.Outstanding == 0);
    ASSERT(IsListEmpty(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->RetiringLink));
    ExFreePoolWithTag(EXP_WIN32_REGISTRY_PRIVATE(Registry), TAG_WIN32_REGISTRY);
}

EX_WIN32_REGISTRY_STATE
NTAPI
ExQueryWin32RegistryState(
    _In_ PEX_WIN32_REGISTRY Registry)
{
    EX_WIN32_REGISTRY_STATE State;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    State = Registry->State;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    return State;
}

NTSTATUS
NTAPI
ExClaimWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _In_ PVOID MmSession,
    _In_ ULONG SessionId)
{
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(MmSession != NULL);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    if (Registry->State != ExWin32RegistryNew)
    {
        Status = STATUS_IMAGE_ALREADY_LOADED;
    }
    else
    {
        Registry->State = ExWin32RegistryClaimed;
        Registry->MmSession = MmSession;
        Registry->SessionId = SessionId;
        Registry->ClaimThread = KeGetCurrentThread();
        InterlockedIncrement(&Registry->References);
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    return Status;
}

BOOLEAN
NTAPI
ExConsumeWin32Claim(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    BOOLEAN First = (InterlockedExchange(&Registry->ClaimConsumed, 1) == 0);

    ASSERT(Registry->ClaimThread != NULL);
    return First;
}

VOID
NTAPI
ExPublishWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    ASSERT(Registry->State == ExWin32RegistryClaimed);
    ASSERT(ReadAcquire(&Registry->ClaimConsumed));
    Registry->State = ExWin32RegistryPublished;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
}

VOID
NTAPI
ExCloseWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    ASSERT(Registry->State == ExWin32RegistryClaimed || Registry->State == ExWin32RegistryPublished);
    Registry->State = ExWin32RegistryClosing;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
}

VOID
NTAPI
ExDetachWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    PVOID Session;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    ASSERT(Registry->State == ExWin32RegistryClosing);
    ASSERT(ReadAcquire(&Registry->ClaimConsumed));
    ASSERT(IsListEmpty(&Registry->Admitted));
    ExpAssertWin32RetireDetachableLocked(Registry);
    Session = Registry->MmSession;
    Registry->State = ExWin32RegistryDetached;
    Registry->MmSession = NULL;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    ASSERT(Session != NULL);
    if (Session != NULL)
        MmDereferenceSessionOfRegistry(Session);
    ExDereferenceWin32Registry(Registry);
}

static
VOID
ExpAssertWin32RetireDetachableLocked(
    _In_ PEX_WIN32_REGISTRY Registry)
{
    PEX_RETIRE_QUEUE Queue = &EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue;
    PLIST_ENTRY Link;

    ASSERT(Queue->Outstanding == 0 && IsListEmpty(&Queue->List));
    ASSERT(IsListEmpty(&Queue->Parked) && IsListEmpty(&Queue->DrainOwned));
    ASSERT(Queue->Sealed || ReadAcquire(&Queue->References) == 1);
    for (Link = Registry->Records.Flink; Link != &Registry->Records; Link = Link->Flink)
    {
        PEX_WIN32_RECORD_PRIVATE Private =
            EXP_WIN32_RECORD_PRIVATE(CONTAINING_RECORD(Link, EX_WIN32_RECORD, RegistryLink));

        ASSERT(Private->Retire == (Queue->Sealed ? ExWin32RetireBodyOnly : ExWin32RetireLive));
        ASSERT(Private->Entry.State == ExRetireEntryIdle);
        UNREFERENCED_PARAMETER(Private);
    }
}

static
PEX_WIN32_PIN
ExpFindWin32PinLocked(
    _In_ PEX_WIN32_REGISTRY Registry,
    _In_ PKTHREAD Thread)
{
    PLIST_ENTRY Entry;

    for (Entry = Registry->Admitted.Flink; Entry != &Registry->Admitted; Entry = Entry->Flink)
    {
        PEX_WIN32_PIN Pin = CONTAINING_RECORD(Entry, EX_WIN32_PIN, Link);

        ASSERT(Pin->Owner == NULL && Pin->Depth > 0 && Pin->Registry == Registry);
        if (Pin->Thread == Thread)
            return Pin;
    }
    return NULL;
}

NTSTATUS
NTAPI
ExAdmitWin32Registry(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _Out_ PEX_WIN32_PIN Pin)
{
    PKTHREAD Thread = KeGetCurrentThread();
    PEX_WIN32_PIN Owner;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    RtlZeroMemory(Pin, sizeof(*Pin));
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    Owner = ExpFindWin32PinLocked(Registry, Thread);
    if (Owner != NULL)
    {
        ASSERT(Registry->State == ExWin32RegistryPublished || Registry->State == ExWin32RegistryClosing);
        Owner->Depth++;
        Pin->Owner = Owner;
    }
    else if (Registry->State == ExWin32RegistryClaimed)
    {
        Status = STATUS_RETRY;
    }
    else if (Registry->State != ExWin32RegistryPublished || !ExAcquireRundownProtection(&Registry->Rundown))
    {
        Status = STATUS_PROCESS_IS_TERMINATING;
    }
    else
    {
        Pin->Depth = 1;
        InsertTailList(&Registry->Admitted, &Pin->Link);
    }
    if (NT_SUCCESS(Status))
    {
        Pin->Thread = Thread;
        Pin->Registry = Registry;
        InterlockedIncrement(&Registry->References);
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    return Status;
}

VOID
NTAPI
ExReleaseWin32Pin(
    _Inout_ PEX_WIN32_PIN Pin)
{
    PEX_WIN32_REGISTRY Registry = Pin->Registry;
    BOOLEAN Rundown = FALSE;
    KIRQL OldIrql;

    if (Registry == NULL)
        return;
    ASSERT(Pin->Thread == KeGetCurrentThread());
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    if (Pin->Owner != NULL)
    {
        ASSERT(Pin->Depth == 0 && Pin->Owner->Depth > 1 && Pin->Owner->Thread == Pin->Thread);
        Pin->Owner->Depth--;
    }
    else
    {
        ASSERT(Pin->Depth == 1);
        RemoveEntryList(&Pin->Link);
        Pin->Depth = 0;
        Rundown = TRUE;
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    if (Rundown)
        ExReleaseRundownProtection(&Registry->Rundown);
    Pin->Registry = NULL;
    ExDereferenceWin32Registry(Registry);
}

VOID
NTAPI
ExWaitWin32RegistryRundown(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    ASSERT(Registry->State == ExWin32RegistryClosing);
    ASSERT(ExpFindWin32PinLocked(Registry, KeGetCurrentThread()) == NULL);
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    ExWaitForRundownProtectionRelease(&Registry->Rundown);
}

NTSTATUS
NTAPI
ExPrepareWin32Record(
    _In_opt_ PEX_WIN32_REGISTRY Registry,
    _In_ EX_WIN32_OBJECT_TYPE Type,
    _Out_ PEX_WIN32_RECORD *Record)
{
    PEX_WIN32_RECORD_PRIVATE Private;
    PEX_WIN32_RECORD New;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(Type > 0 && Type < ExWin32ObjectTypeLimit);

    *Record = NULL;
    Private = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Private), TAG_WIN32_RECORD);
    if (Private == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Private, sizeof(*Private));
    InitializeListHead(&Private->Entry.Link);
    Private->Entry.State = ExRetireEntryIdle;
    Private->Retire = ExWin32RetireLive;
    New = &Private->Public;
    New->Type = Type;
    New->State = ExWin32RecordPrepared;
    New->References = 1;
    New->Creator = KeGetCurrentThread();

    if (Registry != NULL)
    {
        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        ExpAssertWin32RegistryLocked(Registry);
        if (Registry->State == ExWin32RegistryClaimed)
            Status = STATUS_RETRY;
        else if (Registry->State != ExWin32RegistryPublished)
            Status = STATUS_PROCESS_IS_TERMINATING;
        else
        {
            InterlockedIncrement(&Registry->References);
            Registry->Prepared++;
            New->Registry = Registry;
        }
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
    }

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(EXP_WIN32_RECORD_PRIVATE(New), TAG_WIN32_RECORD);
        return Status;
    }
    *Record = New;
    return STATUS_SUCCESS;
}

static
VOID
ExpFreeWin32Record(
    _Inout_ PEX_WIN32_RECORD Record)
{
    PEX_WIN32_REGISTRY Registry = Record->Registry;

    ASSERT(Record->References == 0);
    ASSERT(Record->State == ExWin32RecordPrepared || Record->State == ExWin32RecordUnbound);
    ASSERT(EXP_WIN32_RECORD_PRIVATE(Record)->Entry.State == ExRetireEntryIdle);
    ExFreePoolWithTag(EXP_WIN32_RECORD_PRIVATE(Record), TAG_WIN32_RECORD);
    if (Registry != NULL)
        ExDereferenceWin32Registry(Registry);
}

VOID
NTAPI
ExReleasePreparedWin32Record(
    _Inout_ PEX_WIN32_RECORD Record)
{
    PEX_WIN32_REGISTRY Registry = Record->Registry;
    KIRQL OldIrql;

    ASSERT(Record->State == ExWin32RecordPrepared && Record->References == 1 && Record->Body == NULL);
    if (Registry != NULL)
    {
        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        ExpAssertWin32RegistryLocked(Registry);
        ASSERT(Registry->Prepared > 0);
        Registry->Prepared--;
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
    }
    Record->References = 0;
    ExpFreeWin32Record(Record);
}

NTSTATUS
NTAPI
ExBindWin32Record(
    _Inout_ PEX_WIN32_RECORD Record,
    _In_ PVOID Body)
{
    PEX_WIN32_REGISTRY Registry = Record->Registry;
    NTSTATUS Status = STATUS_SUCCESS;
    KIRQL OldIrql;

    ASSERT(Body != NULL);
    ASSERT(Record->State == ExWin32RecordPrepared && Record->References == 1 && Record->Body == NULL);
    Record->Body = Body;

    if (Registry != NULL)
    {
        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        ExpAssertWin32RegistryLocked(Registry);
        ASSERT(Registry->Prepared > 0);
        Registry->Prepared--;
        if (Registry->State != ExWin32RegistryPublished)
            Status = STATUS_PROCESS_IS_TERMINATING;
        InsertTailList(&Registry->Records, &Record->RegistryLink);
        Registry->Bound[Record->Type]++;
        InterlockedIncrement(&Record->References);
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
    }

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    ASSERT(ExpFindWin32RecordLocked(Body) == NULL);
    Record->State = ExWin32RecordBound;
    InsertTailList(ExpWin32Bucket(Body), &Record->IndexLink);
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    return Status;
}

PEX_WIN32_RECORD
NTAPI
ExLookupWin32Record(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    if (Record != NULL)
        InterlockedIncrement(&Record->References);
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    return Record;
}

VOID
NTAPI
ExDereferenceWin32Record(
    _Inout_ PEX_WIN32_RECORD Record)
{
    LONG References = InterlockedDecrement(&Record->References);

    ASSERT(References >= 0);
    if (References == 0)
        ExpFreeWin32Record(Record);
}

VOID
NTAPI
ExUnbindWin32Record(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL)
        InterlockedIncrement(&Record->References);
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    if (Record == NULL)
        return;
    ASSERT(EXP_WIN32_RECORD_PRIVATE(Record)->Retire == ExWin32RetireLive ||
           EXP_WIN32_RECORD_PRIVATE(Record)->Retire == ExWin32RetireBodyOnly);
    ExpUnbindWin32RecordDirect(Record);
    ExDereferenceWin32Record(Record);
}

static
VOID
ExpUnbindWin32RecordDirect(
    _Inout_ PEX_WIN32_RECORD Record)
{
    PEX_WIN32_REGISTRY Registry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    ASSERT(Record->State == ExWin32RecordBound);
    ASSERT(ExpFindWin32RecordLocked(Record->Body) == Record);
    RemoveEntryList(&Record->IndexLink);
    Record->State = ExWin32RecordUnbound;
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);

    Registry = Record->Registry;
    if (Registry != NULL)
    {
        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        RemoveEntryList(&Record->RegistryLink);
        ASSERT(Registry->Bound[Record->Type] > 0);
        Registry->Bound[Record->Type]--;
        ExpAssertWin32RegistryLocked(Registry);
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
        ExDereferenceWin32Record(Record);
    }
    ExDereferenceWin32Record(Record);
}

VOID
NTAPI
ExMarkWin32Resource(
    _In_ PVOID Body,
    _In_ ULONG Resource)
{
    PEX_WIN32_RECORD Record;
    KIRQL OldIrql;

    ASSERT(Resource != 0);
    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL)
    {
        ASSERT(!(ReadAcquire(&Record->Resources) & Resource));
        InterlockedOr(&Record->Resources, (LONG)Resource);
    }
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
}

VOID
NTAPI
ExClearWin32Resource(
    _In_ PVOID Body,
    _In_ ULONG Resource)
{
    PEX_WIN32_RECORD Record;
    KIRQL OldIrql;

    ASSERT(Resource != 0);
    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL)
    {
        ASSERT((ReadAcquire(&Record->Resources) & Resource) == Resource);
        InterlockedAnd(&Record->Resources, ~(LONG)Resource);
    }
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
}

ULONG
NTAPI
ExQueryWin32Resources(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record;
    ULONG Resources = 0;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL)
        Resources = (ULONG)ReadAcquire(&Record->Resources);
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    return Resources;
}

VOID
NTAPI
ExSetWin32ObjectLife(
    _In_ PVOID Body,
    _In_ EX_WIN32_LIFE_STATE Life)
{
    PEX_WIN32_RECORD Record;
    LONG Previous;
    KIRQL OldIrql;

    ASSERT(Life == ExWin32LifeReady || Life == ExWin32LifeFailed);
    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL)
    {
        Previous = InterlockedCompareExchange(&Record->Life, (LONG)Life, ExWin32LifeConstructing);
        ASSERT(Previous == ExWin32LifeConstructing);
    }
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
}

EX_WIN32_LIFE_STATE
NTAPI
ExQueryWin32ObjectLife(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record;
    EX_WIN32_LIFE_STATE Life = ExWin32LifeFailed;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL)
        Life = (EX_WIN32_LIFE_STATE)ReadAcquire(&Record->Life);
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    return Life;
}

BOOLEAN
NTAPI
ExConsumeWin32CreatorOpen(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record;
    BOOLEAN Allowed = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    ASSERT(Record != NULL);
    if (Record != NULL &&
        ReadAcquire(&Record->Life) == ExWin32LifeConstructing &&
        Record->Creator == KeGetCurrentThread())
    {
        Allowed = (InterlockedExchange(&Record->CreatorOpened, 1) == 0);
    }
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    return Allowed;
}

NTSTATUS
NTAPI
ExPrepareWin32SessionRecord(
    _In_ EX_WIN32_OBJECT_TYPE Type,
    _Out_ PEX_WIN32_RECORD *Record,
    _Out_ PEX_WIN32_PIN Pin)
{
    PEX_WIN32_REGISTRY Registry = NULL;
    BOOLEAN Managed = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!KeIsAttachedProcess());

    *Record = NULL;
    RtlZeroMemory(Pin, sizeof(*Pin));
    Status = MmReferenceProcessWin32Registry(PsGetThreadProcess(PsGetCurrentThread()), &Registry, &Managed);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Managed || Registry == NULL);

    if (Registry != NULL)
    {
        Status = ExAdmitWin32Registry(Registry, Pin);
        if (NT_SUCCESS(Status))
        {
            Status = ExPrepareWin32Record(Registry, Type, Record);
            if (!NT_SUCCESS(Status))
                ExReleaseWin32Pin(Pin);
        }
        ExDereferenceWin32Registry(Registry);
        return Status;
    }

    return ExPrepareWin32Record(NULL, Type, Record);
}

static
PEX_WIN32_RECORD
ExpReferenceWin32RecordOfBody(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32IndexLock, &OldIrql);
    Record = ExpFindWin32RecordLocked(Body);
    if (Record != NULL)
        InterlockedIncrement(&Record->References);
    KeReleaseSpinLock(&ExpWin32IndexLock, OldIrql);
    return Record;
}

VOID
NTAPI
ExRegisterWin32RetireCallbacks(
    _In_ const EX_WIN32_RETIRE_CALLBACKS *Callbacks)
{
    ASSERT(Callbacks != NULL && Callbacks->Delete != NULL && Callbacks->Free != NULL);
    ASSERT(ExpWin32RetireCallbacks.Delete == NULL && ExpWin32RetireCallbacks.Free == NULL);
    ExpWin32RetireCallbacks = *Callbacks;
}

BOOLEAN
NTAPI
ExQueueWin32Retirement(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD_PRIVATE Private;
    PEX_WIN32_REGISTRY Registry;
    PEX_WIN32_RECORD Record;
    BOOLEAN Inserted = FALSE, Schedule = FALSE;
    KIRQL OldIrql;

    Record = ExpReferenceWin32RecordOfBody(Body);
    if (Record == NULL)
        return FALSE;
    Registry = Record->Registry;
    if (Registry == NULL)
    {
        ExDereferenceWin32Record(Record);
        return FALSE;
    }
    Private = EXP_WIN32_RECORD_PRIVATE(Record);

    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    ASSERT(Record->State == ExWin32RecordBound);
    ASSERT(Private->Retire == ExWin32RetireLive || Private->Retire == ExWin32RetireBodyOnly);
    if (Private->Retire == ExWin32RetireLive)
    {
        ASSERT(Registry->State == ExWin32RegistryPublished || Registry->State == ExWin32RegistryClosing);
        Inserted = ExInsertRetireQueueLocked(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue, &Private->Entry, &Schedule);
        ASSERT(Inserted);
        if (Inserted)
            Private->Retire = ExWin32RetireQueued;
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);

    ExpWin32RetireTestPoint(Registry, 1);
    if (Schedule)
        ExScheduleRetireQueue(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue);
    if (!Inserted)
        ExDereferenceWin32Record(Record);
    return Inserted;
}

/* A Live record that still holds resources, or whose sweep has not returned, has no proved cleanup */
static
BOOLEAN
ExpWin32RetireUnprovedLocked(
    _In_ PEX_WIN32_REGISTRY Registry)
{
    PLIST_ENTRY Link;

    for (Link = Registry->Records.Flink; Link != &Registry->Records; Link = Link->Flink)
    {
        PEX_WIN32_RECORD_PRIVATE Private =
            EXP_WIN32_RECORD_PRIVATE(CONTAINING_RECORD(Link, EX_WIN32_RECORD, RegistryLink));

        if (Private->Retire == ExWin32RetireLive &&
            (Private->Sweep == ExpWin32SweepRunning || ReadAcquire(&Private->Public.Resources) != 0))
            return TRUE;
    }
    return FALSE;
}

BOOLEAN
NTAPI
ExSealWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    PLIST_ENTRY Link;
    BOOLEAN Sealed;
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ExpAssertWin32RegistryLocked(Registry);
    ASSERT(Registry->State == ExWin32RegistryClosing);
    if (ExpWin32RetireUnprovedLocked(Registry))
    {
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
        return FALSE;
    }
    Sealed = ExSealRetireQueueLocked(&EXP_WIN32_REGISTRY_PRIVATE(Registry)->Queue);
    for (Link = Registry->Records.Flink; Sealed && Link != &Registry->Records; Link = Link->Flink)
    {
        PEX_WIN32_RECORD_PRIVATE Private =
            EXP_WIN32_RECORD_PRIVATE(CONTAINING_RECORD(Link, EX_WIN32_RECORD, RegistryLink));

        ASSERT(Private->Public.State == ExWin32RecordBound);
        ASSERT(Private->Retire == ExWin32RetireLive);
        ASSERT(Private->Entry.State == ExRetireEntryIdle);
        ASSERT(Private->Sweep != ExpWin32SweepRunning);
        ASSERT(ReadAcquire(&Private->Public.Resources) == 0);
        Private->Retire = ExWin32RetireBodyOnly;
    }
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    return Sealed;
}

EX_WIN32_RETIRE_STATE
NTAPI
ExQueryWin32RetireState(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record = ExpReferenceWin32RecordOfBody(Body);
    EX_WIN32_RETIRE_STATE State = ExWin32RetireLive;
    KIRQL OldIrql;

    if (Record == NULL)
        return State;
    if (Record->Registry != NULL)
    {
        KeAcquireSpinLock(&Record->Registry->Lock, &OldIrql);
        State = EXP_WIN32_RECORD_PRIVATE(Record)->Retire;
        KeReleaseSpinLock(&Record->Registry->Lock, OldIrql);
    }
    ExDereferenceWin32Record(Record);
    return State;
}

BOOLEAN
NTAPI
ExIsWin32RetirementEnabled(VOID)
{
    return ReadPointerAcquire((PVOID *)&ExpWin32RetireCallbacks.Delete) != NULL;
}

static
BOOLEAN
ExpSweepWin32Records(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _In_ EX_WIN32_OBJECT_TYPE Type,
    _In_opt_ PEX_WIN32_RELEASE_RESOURCES Release)
{
    PEX_WIN32_RECORD_PRIVATE Private;
    BOOLEAN Progress = FALSE, Referenced;
    PLIST_ENTRY Link;
    PVOID Body;
    KIRQL OldIrql;

    PAGED_CODE();
    for (;;)
    {
        Private = NULL;
        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        ExpAssertWin32RegistryLocked(Registry);
        for (Link = Registry->Records.Flink; Link != &Registry->Records; Link = Link->Flink)
        {
            PEX_WIN32_RECORD_PRIVATE Candidate =
                EXP_WIN32_RECORD_PRIVATE(CONTAINING_RECORD(Link, EX_WIN32_RECORD, RegistryLink));

            if (Candidate->Public.Type == Type && Candidate->Retire == ExWin32RetireLive &&
                Candidate->Sweep == ExpWin32SweepNone && ReadAcquire(&Candidate->Public.Resources) != 0)
            {
                Private = Candidate;
                break;
            }
        }
        if (Private == NULL || Release == NULL)
        {
            KeReleaseSpinLock(&Registry->Lock, OldIrql);
            return Progress;
        }
        Private->Sweep = ExpWin32SweepRunning;
        InterlockedIncrement(&Private->Public.References);
        Body = Private->Public.Body;
        Referenced = ObReferenceObjectSafe(Body);
        KeReleaseSpinLock(&Registry->Lock, OldIrql);

        Release(Body);

        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        ASSERT(Private->Sweep == ExpWin32SweepRunning);
        Private->Sweep = ExpWin32SweepDone;
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
        if (Referenced)
            ObDereferenceObject(Body);
        ExDereferenceWin32Record(&Private->Public);
        Progress = TRUE;
    }
}

static
NTSTATUS
ExpCompleteWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _In_ const EX_WIN32_RETIRE_CUTOFF *Cutoff)
{
    PEX_WIN32_REGISTRY_PRIVATE RegistryPrivate = EXP_WIN32_REGISTRY_PRIVATE(Registry);
    BOOLEAN Fenced, Progress, Unproved;
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    ASSERT(Registry->State == ExWin32RegistryClosing);
    ASSERT(!RegistryPrivate->Completed);
    Fenced = RegistryPrivate->Queue.TransferRequested;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    if (!Fenced)
        ExFenceRetireQueue(&RegistryPrivate->Queue);

    for (;;)
    {
        ExDrainRetireQueue(&RegistryPrivate->Queue);
        Progress = ExpSweepWin32Records(Registry, ExWin32Desktop, Cutoff->Release[ExWin32Desktop]);
        ExDrainRetireQueue(&RegistryPrivate->Queue);
        Progress |= ExpSweepWin32Records(Registry, ExWin32WindowStation, Cutoff->Release[ExWin32WindowStation]);
        if (Progress)
            continue;
        if (ExSealWin32Retirement(Registry))
            break;
        KeAcquireSpinLock(&Registry->Lock, &OldIrql);
        Unproved = ExpWin32RetireUnprovedLocked(Registry);
        KeReleaseSpinLock(&Registry->Lock, OldIrql);
        if (Unproved)
            return STATUS_UNSUCCESSFUL;
    }
    RegistryPrivate->Completed = TRUE;
    return STATUS_SUCCESS;
}

static
PEX_WIN32_REGISTRY
ExpFindRetiringWin32Registry(
    _In_ PKTHREAD Thread)
{
    PEX_WIN32_REGISTRY Registry = NULL;
    PLIST_ENTRY Link;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWin32RetiringLock, &OldIrql);
    for (Link = ExpWin32Retiring.Flink; Link != &ExpWin32Retiring; Link = Link->Flink)
    {
        PEX_WIN32_REGISTRY_PRIVATE Private = CONTAINING_RECORD(Link, EX_WIN32_REGISTRY_PRIVATE, RetiringLink);

        if (Private->RetiringThread == Thread)
        {
            Registry = &Private->Public;
            break;
        }
    }
    KeReleaseSpinLock(&ExpWin32RetiringLock, OldIrql);
    return Registry;
}

VOID
NTAPI
ExBeginWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    PEX_WIN32_REGISTRY_PRIVATE Private = EXP_WIN32_REGISTRY_PRIVATE(Registry);
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(ExQueryWin32RegistryState(Registry) == ExWin32RegistryClosing);
    ASSERT(ExpFindRetiringWin32Registry(KeGetCurrentThread()) == NULL);
    KeAcquireSpinLock(&ExpWin32RetiringLock, &OldIrql);
    ASSERT(IsListEmpty(&Private->RetiringLink) && Private->RetiringThread == NULL);
    Private->RetiringThread = KeGetCurrentThread();
    InsertTailList(&ExpWin32Retiring, &Private->RetiringLink);
    KeReleaseSpinLock(&ExpWin32RetiringLock, OldIrql);
}

NTSTATUS
NTAPI
ExCompleteWin32Retirement(
    _In_ const EX_WIN32_RETIRE_CUTOFF *Cutoff)
{
    PEX_WIN32_REGISTRY Registry;

    PAGED_CODE();
    ASSERT(Cutoff != NULL);
    if (!ExIsWin32RetirementEnabled())
        return STATUS_NOT_SUPPORTED;
    Registry = ExpFindRetiringWin32Registry(KeGetCurrentThread());
    if (Registry == NULL)
        return STATUS_NOT_FOUND;
    return ExpCompleteWin32Retirement(Registry, Cutoff);
}

BOOLEAN
NTAPI
ExEndWin32Retirement(
    _Inout_ PEX_WIN32_REGISTRY Registry)
{
    PEX_WIN32_REGISTRY_PRIVATE Private = EXP_WIN32_REGISTRY_PRIVATE(Registry);
    BOOLEAN Idle, Fenced;
    KIRQL OldIrql;

    PAGED_CODE();
    KeAcquireSpinLock(&ExpWin32RetiringLock, &OldIrql);
    ASSERT(Private->RetiringThread == KeGetCurrentThread());
    RemoveEntryList(&Private->RetiringLink);
    InitializeListHead(&Private->RetiringLink);
    Private->RetiringThread = NULL;
    KeReleaseSpinLock(&ExpWin32RetiringLock, OldIrql);
    if (!ExIsWin32RetirementEnabled())
        return TRUE;
    if (Private->Completed)
    {
        ASSERT(Private->Queue.Sealed);
        return TRUE;
    }

    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    Fenced = Private->Queue.TransferRequested;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    if (!Fenced)
        ExFenceRetireQueue(&Private->Queue);
    KeAcquireSpinLock(&Registry->Lock, &OldIrql);
    Idle = IsListEmpty(&Registry->Records) && IsListEmpty(&Private->Queue.List) &&
           IsListEmpty(&Private->Queue.DrainOwned) && Private->Queue.Outstanding == 0;
    KeReleaseSpinLock(&Registry->Lock, OldIrql);
    if (!Idle || !ExSealWin32Retirement(Registry))
        return FALSE;
    Private->Completed = TRUE;
    return TRUE;
}

VOID
NTAPI
ExRetireWin32BodyOnly(
    _In_ PVOID Body)
{
    PEX_WIN32_RECORD Record = ExpReferenceWin32RecordOfBody(Body);

    ASSERT(Record != NULL);
    if (Record == NULL)
        return;
    ASSERT(EXP_WIN32_RECORD_PRIVATE(Record)->Retire == ExWin32RetireBodyOnly);
    ASSERT(ReadAcquire(&Record->Resources) == 0);
    ExDereferenceWin32Record(Record);
    ExUnbindWin32Record(Body);
}
