/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntsession.c
 * PURPOSE:     NT session memory management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#ifdef MM_HOST_TEST
#include <mmcc/nvs/core/ntsessionshim.h>
#else
#include <mm/nt/mint.h>
#endif

typedef struct _MI_SESSION
{
    PVOID GlobalVirtualAddress;
    volatile LONG ReferenceCount;
    ULONG Flags;
    ULONG SessionId;
    volatile LONG ProcessCount;
    LCID LocaleId;
    LIST_ENTRY Link;
    LIST_ENTRY Processes;
    LIST_ENTRY Images;
    LIST_ENTRY Drivers;
    LONG LiveProcessCount;
    BOOLEAN Ending;
    BOOLEAN HasSpace;
    MI_ADDRESS_SPACE Space;
} MI_SESSION, *PMI_SESSION;


typedef struct _MI_SESSION_DRIVER
{
    LIST_ENTRY Link;
    PVOID DriverObject;
} MI_SESSION_DRIVER, *PMI_SESSION_DRIVER;

typedef struct _MI_SESSION_IMAGE
{
    LIST_ENTRY Link;
    PVOID LdrEntry;
} MI_SESSION_IMAGE, *PMI_SESSION_IMAGE;

PVOID MmSessionBase;
SIZE_T MmSessionSize;
PVOID MiSessionBasePte;
PVOID MiSessionLastPte;

static LIST_ENTRY MiSessionList = { &MiSessionList, &MiSessionList };
static KGUARDED_MUTEX MiSessionLock;
static volatile LONG MiSessionLockState;
static volatile LONG MiSessionLeaderExists;
static ULONG MiNextSessionId;
static LCID MiDefaultSessionLocale = 0x409;

static
VOID
MiSessionLockAcquire(VOID)
{
    if (InterlockedCompareExchange(&MiSessionLockState, 1, 0) == 0)
    {
        KeInitializeGuardedMutex(&MiSessionLock);
        InterlockedExchange(&MiSessionLockState, 2);
    }
    while (InterlockedCompareExchange(&MiSessionLockState, 2, 2) != 2)
        MI_PAUSE();

    KeAcquireGuardedMutex(&MiSessionLock);
}

static
PMI_SESSION
MiSessionOfProcess(
    _In_ PEPROCESS Process)
{
    return (PMI_SESSION)Process->Session;
}

static
ULONG
MiSessionNumberOfProcess(
    _In_ PEPROCESS Process)
{
    PMI_PROCESS Native = MI_PROCESS_OF(Process);

    return Native == NULL ? 0 : ReadULongAcquire(&Native->SessionNumber);
}

static
VOID
MiSessionLeftForGood(
    _In_ PEPROCESS Process)
{
    ASSERT(MiSessionOfProcess(Process) == NULL);
    if (MI_PROCESS_OF(Process) != NULL)
        WriteULongRelease(&MI_PROCESS_OF(Process)->SessionNumber, 0);
}

static
VOID
MiSessionFree(
    _Inout_ PMI_SESSION Session)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Session->ReferenceCount == 0 && Session->ProcessCount == 0);
    ASSERT(IsListEmpty(&Session->Processes));
    ASSERT(!Session->HasSpace || MmSessionSize != 0);
    ASSERT(!Session->HasSpace || (Session->Space.IsSession && Session->Space.RootFrame != 0));
    ASSERT(IsListEmpty(&Session->Drivers) && Session->LiveProcessCount == 0);


    while (!IsListEmpty(&Session->Images))
    {
        PMI_SESSION_IMAGE Image = CONTAINING_RECORD(RemoveHeadList(&Session->Images), MI_SESSION_IMAGE, Link);

        ExFreePoolWithTag(Image, 'iSmM');
    }

    if (Session->HasSpace)
        MiSessionSpaceDestroy(&Session->Space);

    ExFreePoolWithTag(Session, 'eSmM');
}

PMI_ADDRESS_SPACE
MiSessionSpaceOfProcess(
    _In_ PEPROCESS Process)
{
    PMI_SESSION Session = MiSessionOfProcess(Process);

    if (Session == NULL || !Session->HasSpace)
        return NULL;

    ASSERT(Session->Space.IsSession && Session->Space.RootFrame != 0);
    ASSERT(Session->ProcessCount > 0 && Session->ReferenceCount >= Session->ProcessCount);
    return &Session->Space;
}

ULONG64
MiDbgSessionRootFrame(
    _In_ PEPROCESS Process)
{
    PMI_SESSION Session = MiSessionOfProcess(Process);

    if (Session == NULL || !Session->HasSpace || !Session->Space.IsSession)
        return 0;
    return Session->Space.RootFrame;
}

#if DBG || defined(MM_HOST_TEST)
static
VOID
MiSessionAssertLocked(
    _In_ PMI_SESSION Session)
{
    PLIST_ENTRY Head = &Session->Processes;
    PLIST_ENTRY Entry = Head->Flink;
    LONG Count = 0;

    ASSERT(Session->ReferenceCount >= Session->ProcessCount && Session->ProcessCount >= 0);
    ASSERT((Session->ProcessCount == 0) == IsListEmpty(Head));
    ASSERT(Head->Flink->Blink == Head);
    ASSERT(Head->Blink->Flink == Head);
    ASSERT(Session->Link.Flink->Blink == &Session->Link);
    ASSERT(Session->Link.Blink->Flink == &Session->Link);
    while (Entry != Head && Count < Session->ProcessCount)
    {
        PMI_PROCESS Native;
        PEPROCESS Process;

        ASSERT(Entry != NULL && Entry->Flink != NULL && Entry->Blink != NULL);
        ASSERT(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
        Native = CONTAINING_RECORD(Entry, MI_PROCESS, SessionLink);
        Process = Native->SessionProcess;
        ASSERT(Process != NULL && MI_PROCESS_OF(Process) == Native);
        ASSERT(MiSessionOfProcess(Process) == Session && (Process->Flags & PSF_PROCESS_IN_SESSION_BIT));
        ASSERT(Native->SessionNumber == Session->SessionId + 1);
        Entry = Entry->Flink;
        Count++;
    }
    ASSERT(Entry == Head && Count == Session->ProcessCount);
}
#else
#define MiSessionAssertLocked(Session) ((VOID)0)
#endif

static
VOID
MiSessionJoinLocked(
    _Inout_ PMI_SESSION Session,
    _Inout_ PEPROCESS Process)
{
    PMI_PROCESS Native = MI_PROCESS_OF(Process);

    ASSERT(Native != NULL && Native->SessionProcess == NULL && Process->Session == NULL);
    MiSessionAssertLocked(Session);
    ASSERT(Session->ReferenceCount < 0x7fffffffL && Session->ProcessCount < 0x7fffffffL);
    Native->SessionProcess = Process;
    InsertTailList(&Session->Processes, &Native->SessionLink);
    Session->ReferenceCount++;
    Session->ProcessCount++;
    ASSERT(!Native->SessionLive && !Session->Ending);
    if (!Native->SessionLeader)
    {
        Native->SessionLive = TRUE;
        Session->LiveProcessCount++;
    }
    Process->Session = (struct _PSP_SESSION_SPACE *)Session;
    ASSERT(Session->SessionId != MAXULONG);
    WriteULongRelease(&Native->SessionNumber, Session->SessionId + 1);
    PspSetProcessFlag(Process, PSF_PROCESS_IN_SESSION_BIT);
    ASSERT(Native->Space.RootFrame != 0);
    ASSERT(Session->HasSpace || MmSessionSize == 0);
    if (Session->HasSpace)
        MiSessionSpaceLink(&Session->Space, &Native->Space, TRUE);
    ASSERT(Native->SessionLink.Flink->Blink == &Native->SessionLink);
    ASSERT(Native->SessionLink.Blink->Flink == &Native->SessionLink);
    MiSessionAssertLocked(Session);
}

static
BOOLEAN
MiSessionLeaveLocked(
    _Inout_ PEPROCESS Process)
{
    PMI_PROCESS Native = MI_PROCESS_OF(Process);
    PMI_SESSION Session = MiSessionOfProcess(Process);

    ASSERT(Native != NULL && Native->SessionProcess == Process && Session != NULL);
    MiSessionAssertLocked(Session);
    ASSERT(Native->SessionLink.Flink->Blink == &Native->SessionLink);
    ASSERT(Native->SessionLink.Blink->Flink == &Native->SessionLink);
    if (Session->HasSpace && Native->Space.RootFrame != 0)
        MiSessionSpaceLink(&Session->Space, &Native->Space, FALSE);
    ASSERT(!Native->SessionLive);
    RemoveEntryList(&Native->SessionLink);
    Native->SessionProcess = NULL;
    Process->Session = NULL;
    InterlockedAnd((PLONG)&Process->Flags, ~PSF_PROCESS_IN_SESSION_BIT);
    ASSERT(Session->ProcessCount > 0 && Session->ReferenceCount > 0);
    Session->ProcessCount--;
    Session->ReferenceCount--;
    MiSessionAssertLocked(Session);
    if (Session->ReferenceCount != 0)
        return FALSE;
    ASSERT(IsListEmpty(&Session->Processes));
    RemoveEntryList(&Session->Link);
    return TRUE;
}

static
VOID
MiSessionRetireLocked(
    _Inout_ PMI_SESSION Session,
    _Inout_ PMI_PROCESS Native,
    _Inout_ PLIST_ENTRY Drivers)
{
    MiSessionAssertLocked(Session);
    if (Native->SessionLive)
    {
        Native->SessionLive = FALSE;
        ASSERT(Session->LiveProcessCount > 0 && !Session->Ending);
        Session->LiveProcessCount--;
    }
    else if (!Native->SessionLeader)
        return;
    if (Session->LiveProcessCount != 0 || Session->Ending)
        return;
    Session->Ending = TRUE;
    if (IsListEmpty(&Session->Drivers))
        return;
    Drivers->Flink = Session->Drivers.Flink;
    Drivers->Blink = Session->Drivers.Blink;
    Drivers->Flink->Blink = Drivers;
    Drivers->Blink->Flink = Drivers;
    InitializeListHead(&Session->Drivers);
}

static
VOID
MiSessionUnloadDrivers(
    _In_ PEPROCESS Process,
    _Inout_ PLIST_ENTRY Drivers)
{
    KAPC_STATE ApcState;
    BOOLEAN Attached = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (IsListEmpty(Drivers))
        return;
    if (PsGetCurrentProcess() != Process)
    {
        KeStackAttachProcess(&Process->Pcb, &ApcState);
        Attached = TRUE;
    }
    while (!IsListEmpty(Drivers))
    {
        PMI_SESSION_DRIVER Driver = CONTAINING_RECORD(RemoveHeadList(Drivers), MI_SESSION_DRIVER, Link);

        IoUnloadSessionDriver(Driver->DriverObject);
        ExFreePoolWithTag(Driver, 'dSmM');
    }
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
}

static
VOID
MiSessionRetire(
    _Inout_ PEPROCESS Process)
{
    LIST_ENTRY Drivers;
    PMI_SESSION Session;

    InitializeListHead(&Drivers);
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session != NULL && MI_PROCESS_OF(Process) != NULL)
        MiSessionRetireLocked(Session, MI_PROCESS_OF(Process), &Drivers);
    KeReleaseGuardedMutex(&MiSessionLock);
    MiSessionUnloadDrivers(Process, &Drivers);
}

VOID
MiSessionProcessCleaned(
    _Inout_ PEPROCESS Process)
{
    MiSessionRetire(Process);
}

NTSTATUS
NTAPI
MmSessionAddDriver(
    _In_ PVOID DriverObject)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PMI_SESSION_DRIVER Driver;
    PMI_SESSION Session;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(DriverObject != NULL);
    Driver = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Driver), 'dSmM');
    if (Driver == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Driver->DriverObject = DriverObject;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session == NULL)
        Status = STATUS_NOT_FOUND;
    else if (Session->Ending)
        Status = STATUS_PROCESS_IS_TERMINATING;
    else
        InsertTailList(&Session->Drivers, &Driver->Link);
    KeReleaseGuardedMutex(&MiSessionLock);

    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Driver, 'dSmM');
    return Status;
}

static
VOID
MiSessionDereference(
    _Inout_ PMI_SESSION Session)
{
    BOOLEAN Free = FALSE;

    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(Session->ReferenceCount > Session->ProcessCount);
    if (InterlockedDecrement(&Session->ReferenceCount) == 0)
    {
        ASSERT(Session->ProcessCount == 0 && IsListEmpty(&Session->Processes));
        RemoveEntryList(&Session->Link);
        Free = TRUE;
    }
    else
        MiSessionAssertLocked(Session);
    KeReleaseGuardedMutex(&MiSessionLock);

    if (Free)
        MiSessionFree(Session);
}

BOOLEAN
MiSessionAddProcess(
    _Inout_ PEPROCESS NewProcess)
{
    PEPROCESS Current = PsGetCurrentProcess();
    PMI_SESSION Session;
    BOOLEAN Added = TRUE;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Current);
    if ((Current->Flags & PSF_PROCESS_IN_SESSION_BIT) && Session != NULL && NewProcess->Session == NULL)
    {
        if (Session->Ending)
            Added = FALSE;
        else
            MiSessionJoinLocked(Session, NewProcess);
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Added;
}

/* The session the next process started by the current one joins, which for a session leader is not its own */
ULONG
NTAPI
MmGetNewProcessSessionId(VOID)
{
    PEPROCESS Current = PsGetCurrentProcess();
    PMI_SESSION Session;
    ULONG Id;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Current);
    ASSERT(!(Current->Flags & PSF_PROCESS_IN_SESSION_BIT) == (Session == NULL));
    Id = Session == NULL ? 0 : Session->SessionId;
    KeReleaseGuardedMutex(&MiSessionLock);
    return Id;
}

static
BOOLEAN
MiIsSessionLeader(
    _In_ PEPROCESS Process)
{
    PMI_PROCESS Native = MI_PROCESS_OF(Process);

    return Native != NULL && Native->SessionLeader;
}

VOID
MiSessionRemoveProcess(
    _Inout_ PEPROCESS Process)
{
    PMI_SESSION Session;
    BOOLEAN Free = FALSE;

    MiSessionRetire(Process);
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session != NULL)
        Free = MiSessionLeaveLocked(Process);
    MiSessionLeftForGood(Process);
    if (MiIsSessionLeader(Process))
    {
        MI_PROCESS_OF(Process)->SessionLeader = FALSE;
        InterlockedExchange(&MiSessionLeaderExists, 0);
    }
    KeReleaseGuardedMutex(&MiSessionLock);

    if (Free)
        MiSessionFree(Session);
}

NTSTATUS
NTAPI
MmSessionCreate(
    _Out_ PULONG SessionId)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PMI_SESSION Session;
    NTSTATUS Status = STATUS_SUCCESS;

    if (SessionId == NULL)
        return STATUS_INVALID_PARAMETER;
    if (MI_PROCESS_OF(Process) == NULL)
        return STATUS_PROCESS_IS_TERMINATING;

    Session = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Session), 'eSmM');
    if (Session == NULL)
        return STATUS_NO_MEMORY;

    RtlZeroMemory(Session, sizeof(*Session));
    Session->GlobalVirtualAddress = Session;
    Session->Flags = 1;
    InitializeListHead(&Session->Processes);
    InitializeListHead(&Session->Images);
    InitializeListHead(&Session->Drivers);

    Status = MiSessionSpaceCreate(&MiSystem, &Session->Space);
    ASSERT(NT_SUCCESS(Status) || Status == STATUS_NO_MEMORY || Status == STATUS_NOT_SUPPORTED);
    ASSERT((Status == STATUS_NOT_SUPPORTED) == (MmSessionSize == 0));
    if (NT_SUCCESS(Status))
        Session->HasSpace = TRUE;
    else if (Status != STATUS_NOT_SUPPORTED)
    {
        ExFreePoolWithTag(Session, 'eSmM');
        return Status;
    }
    Status = STATUS_SUCCESS;

    MiSessionLockAcquire();
    if ((Process->Flags & PSF_PROCESS_IN_SESSION_BIT) || Process->Session != NULL)
        Status = STATUS_ALREADY_COMMITTED;
    else if (!MiIsSessionLeader(Process) && MiSessionLeaderExists != 0)
        Status = STATUS_INVALID_SYSTEM_SERVICE;
    else if (MiNextSessionId == ~(ULONG)0)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    else
    {
        MI_PROCESS_OF(Process)->SessionLeader = TRUE;
        MiSessionLeaderExists = 1;
        Session->SessionId = MiNextSessionId++;
        Session->LocaleId = MiDefaultSessionLocale;
        InsertTailList(&MiSessionList, &Session->Link);
        MiSessionJoinLocked(Session, Process);
        *SessionId = Session->SessionId;
    }
    KeReleaseGuardedMutex(&MiSessionLock);

    if (!NT_SUCCESS(Status))
        MiSessionFree(Session);
    return Status;
}

VOID
MiSessionRemoveImage(
    _In_ PEPROCESS Process,
    _In_ PVOID LdrEntry)
{
    PMI_SESSION_IMAGE Found = NULL;
    PMI_SESSION Session;
    PLIST_ENTRY Entry;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    ASSERT(Session != NULL);
    if (Session != NULL)
    {
        for (Entry = Session->Images.Flink; Entry != &Session->Images; Entry = Entry->Flink)
        {
            PMI_SESSION_IMAGE Image = CONTAINING_RECORD(Entry, MI_SESSION_IMAGE, Link);

            if (Image->LdrEntry == LdrEntry)
            {
                RemoveEntryList(&Image->Link);
                Found = Image;
                break;
            }
        }
    }
    KeReleaseGuardedMutex(&MiSessionLock);

    ASSERT(Found != NULL);
    if (Found != NULL)
        ExFreePoolWithTag(Found, 'iSmM');
}

BOOLEAN
MiSessionHasImage(
    _In_ PEPROCESS Process,
    _In_ PVOID LdrEntry)
{
    PMI_SESSION Session;
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session != NULL)
    {
        for (Entry = Session->Images.Flink; Entry != &Session->Images; Entry = Entry->Flink)
        {
            if (CONTAINING_RECORD(Entry, MI_SESSION_IMAGE, Link)->LdrEntry == LdrEntry)
            {
                Found = TRUE;
                break;
            }
        }
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Found;
}

NTSTATUS
MiSessionAddImage(
    _In_ PEPROCESS Process,
    _In_ PVOID LdrEntry)
{
    PMI_SESSION_IMAGE Image;
    PMI_SESSION Session;
    NTSTATUS Status = STATUS_SUCCESS;

    Image = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Image), 'iSmM');
    if (Image == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Image->LdrEntry = LdrEntry;
    ASSERT(LdrEntry != NULL);

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session == NULL)
        Status = STATUS_NOT_FOUND;
    else
    {
        PLIST_ENTRY Entry;

        for (Entry = Session->Images.Flink; Entry != &Session->Images; Entry = Entry->Flink)
            ASSERT(CONTAINING_RECORD(Entry, MI_SESSION_IMAGE, Link)->LdrEntry != LdrEntry);
        InsertTailList(&Session->Images, &Image->Link);
    }
    KeReleaseGuardedMutex(&MiSessionLock);

    if (!NT_SUCCESS(Status))
        ExFreePoolWithTag(Image, 'iSmM');
    return Status;
}

NTSTATUS
NTAPI
MmSessionDelete(
    _In_ ULONG SessionId)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PMI_SESSION Session;
    LIST_ENTRY Drivers;
    BOOLEAN Free = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    InitializeListHead(&Drivers);
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (!(Process->Flags & PSF_PROCESS_IN_SESSION_BIT) || !MiIsSessionLeader(Process) || Session == NULL)
        Status = STATUS_UNABLE_TO_FREE_VM;
    else if (Session->SessionId != SessionId)
        Status = STATUS_INVALID_PARAMETER;
    else
        MiSessionRetireLocked(Session, MI_PROCESS_OF(Process), &Drivers);
    KeReleaseGuardedMutex(&MiSessionLock);
    if (!NT_SUCCESS(Status))
        return Status;

    MiSessionUnloadDrivers(Process, &Drivers);

    MiSessionLockAcquire();
    ASSERT(MiSessionOfProcess(Process) == Session);
    Free = MiSessionLeaveLocked(Process);
    MiSessionLeftForGood(Process);
    KeReleaseGuardedMutex(&MiSessionLock);
    if (Free)
        MiSessionFree(Session);
    return Status;
}

ULONG
NTAPI
MmGetSessionId(
    _In_ PEPROCESS Process)
{
    ULONG Number = MiSessionNumberOfProcess(Process);

    return Number == 0 ? 0 : Number - 1;
}

ULONG
NTAPI
MmGetSessionIdEx(
    _In_ PEPROCESS Process)
{
    return MiSessionNumberOfProcess(Process) - 1;
}

ULONG
NTAPI
MmGetSessionLocaleId(VOID)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PMI_SESSION Session;
    LCID Locale;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    Locale = MiIsSessionLeader(Process) || Session == NULL ? PsDefaultThreadLocaleId : Session->LocaleId;
    KeReleaseGuardedMutex(&MiSessionLock);
    return Locale;
}

VOID
NTAPI
MmSetSessionLocaleId(
    _In_ LCID LocaleId)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PMI_SESSION Session;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (MiIsSessionLeader(Process) || Session == NULL)
    {
        PsDefaultThreadLocaleId = LocaleId;
        PsDefaultSystemLocaleId = LocaleId;
        MiDefaultSessionLocale = LocaleId;
    }
    else
        Session->LocaleId = LocaleId;
    KeReleaseGuardedMutex(&MiSessionLock);
}

BOOLEAN
NTAPI
MmIsSessionAddress(
    _In_ PVOID Address)
{
    return (BOOLEAN)(MmSessionSize != 0 && (ULONG_PTR)Address >= (ULONG_PTR)MmSessionBase &&
                     (ULONG_PTR)Address < (ULONG_PTR)MmSessionBase + MmSessionSize);
}

PVOID
NTAPI
MmGetSessionById(
    _In_ ULONG SessionId)
{
    PMI_SESSION Found = NULL;
    PLIST_ENTRY Entry;

    MiSessionLockAcquire();

    for (Entry = MiSessionList.Flink; Entry != &MiSessionList; Entry = Entry->Flink)
    {
        PMI_SESSION Session = CONTAINING_RECORD(Entry, MI_SESSION, Link);

        MiSessionAssertLocked(Session);
        ASSERT(Session->ReferenceCount > 0);
        if (Session->SessionId == SessionId && Session->ProcessCount != 0)
        {
            ASSERT(Session->ReferenceCount < 0x7fffffffL);
            InterlockedIncrement(&Session->ReferenceCount);
            MiSessionAssertLocked(Session);
            Found = Session;
            break;
        }
    }

    KeReleaseGuardedMutex(&MiSessionLock);
    return Found;
}

NTSTATUS
NTAPI
MmSetProcessSession(
    _In_ PEPROCESS Process,
    _In_ ULONG SessionId)
{
    return MmGetSessionId(Process) == SessionId ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
}

NTSTATUS
NTAPI
MmMoveProcessToSession(
    _Inout_ PEPROCESS Process,
    _In_ ULONG SessionId)
{
    PMI_SESSION Current, Target = NULL;
    PLIST_ENTRY Entry;
    LIST_ENTRY Drivers;
    BOOLEAN Free = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    InitializeListHead(&Drivers);
    MiSessionLockAcquire();
    Current = MiSessionOfProcess(Process);
    if (Current != NULL && Current->SessionId == SessionId)
    {
        KeReleaseGuardedMutex(&MiSessionLock);
        return STATUS_SUCCESS;
    }
    for (Entry = MiSessionList.Flink; Entry != &MiSessionList; Entry = Entry->Flink)
    {
        PMI_SESSION Session = CONTAINING_RECORD(Entry, MI_SESSION, Link);

        MiSessionAssertLocked(Session);
        ASSERT(Session->ReferenceCount > 0);
        if (Session->SessionId == SessionId && Session->ProcessCount != 0)
        {
            Target = Session;
            break;
        }
    }
    if (Target == NULL || Target->Ending || MI_PROCESS_OF(Process) == NULL || MiIsSessionLeader(Process))
    {
        KeReleaseGuardedMutex(&MiSessionLock);
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Target->ReferenceCount < 0x7fffffffL && Target->LiveProcessCount < 0x7fffffffL);
    InterlockedIncrement(&Target->ReferenceCount);
    Target->LiveProcessCount++;
    if (Current != NULL)
        MiSessionRetireLocked(Current, MI_PROCESS_OF(Process), &Drivers);
    KeReleaseGuardedMutex(&MiSessionLock);

    MiSessionUnloadDrivers(Process, &Drivers);

    MiSessionLockAcquire();
    ASSERT(Target->LiveProcessCount > 0 && !Target->Ending);
    Target->LiveProcessCount--;
    ASSERT(MiSessionOfProcess(Process) == Current);
    if (Current != NULL)
        Free = MiSessionLeaveLocked(Process);
    MiSessionJoinLocked(Target, Process);
    ASSERT(MiSessionOfProcess(Process) == Target && Target->SessionId == SessionId);
    KeReleaseGuardedMutex(&MiSessionLock);

    if (Free)
        MiSessionFree(Current);
    MiSessionDereference(Target);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmAttachSession(
    _Inout_ PVOID SessionEntry,
    _Out_ PKAPC_STATE ApcState)
{
    PMI_SESSION Session = SessionEntry;
    PEPROCESS Process = NULL;
    PLIST_ENTRY Entry;

    RtlZeroMemory(ApcState, sizeof(*ApcState));
    if (Session == NULL)
        return STATUS_INVALID_PARAMETER;
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(Session->ReferenceCount > Session->ProcessCount);
    for (Entry = Session->Ending ? &Session->Processes : Session->Processes.Flink;
         Entry != &Session->Processes;
         Entry = Entry->Flink)
    {
        PMI_PROCESS Native = CONTAINING_RECORD(Entry, MI_PROCESS, SessionLink);
        PEPROCESS Candidate = Native->SessionProcess;

        ASSERT(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
        ASSERT(Candidate != NULL && MiSessionOfProcess(Candidate) == Session);
        if (Native->SessionLeader || Candidate->AddressSpaceInitialized < 2 ||
            !ExAcquireRundownProtection(&Candidate->RundownProtect))
            continue;
        ObReferenceObject(Candidate);
        Process = Candidate;
        break;
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    if (Process == NULL)
        return STATUS_PROCESS_IS_TERMINATING;
    KeStackAttachProcess(&Process->Pcb, ApcState);
    return STATUS_SUCCESS;
}

VOID
NTAPI
MmDetachSession(
    _Inout_ PVOID SessionEntry,
    _Out_ PKAPC_STATE ApcState)
{
    PEPROCESS Process = PsGetCurrentProcess();

    ASSERT(MiSessionOfProcess(Process) == SessionEntry);
    KeUnstackDetachProcess(ApcState);
    ExReleaseRundownProtection(&Process->RundownProtect);
    ObDereferenceObject(Process);
}

PVOID
NTAPI
MmGetNextSession(
    _Inout_opt_ PVOID SessionEntry)
{
    PMI_SESSION Previous = SessionEntry, Found = NULL;
    PLIST_ENTRY Entry;

    MiSessionLockAcquire();
    if (Previous != NULL)
    {
        MiSessionAssertLocked(Previous);
        ASSERT(Previous->ReferenceCount > Previous->ProcessCount);
    }
    for (Entry = Previous != NULL ? Previous->Link.Flink : MiSessionList.Flink; Entry != &MiSessionList;
         Entry = Entry->Flink)
    {
        PMI_SESSION Session = CONTAINING_RECORD(Entry, MI_SESSION, Link);

        MiSessionAssertLocked(Session);
        ASSERT(Session->ReferenceCount > 0);
        if (Session->ProcessCount != 0)
        {
            ASSERT(Session->ReferenceCount < 0x7fffffffL);
            InterlockedIncrement(&Session->ReferenceCount);
            Found = Session;
            break;
        }
    }
    KeReleaseGuardedMutex(&MiSessionLock);

    if (Previous != NULL)
        MiSessionDereference(Previous);
    return Found;
}

VOID
NTAPI
MmQuitNextSession(
    _Inout_ PVOID SessionEntry)
{
    MiSessionDereference(SessionEntry);
}
