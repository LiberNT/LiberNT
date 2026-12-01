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
#include <internal/exwin32reg.h>
#define NDEBUG
#include <debug.h>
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
    LIST_ENTRY RetainedDrivers;
    PEX_WIN32_REGISTRY RetainedRegistry;
    LONG LiveProcessCount;
    ULONG TargetGeneration;
    LIST_ENTRY TargetWaiters;
    PEX_WIN32_REGISTRY Win32Registry;
    PEPROCESS LoaderHoldProcess;
    ULONG LoaderHolds;
    BOOLEAN Ending;
    BOOLEAN HasSpace;
    MI_ADDRESS_SPACE Space;
} MI_SESSION, *PMI_SESSION;


typedef struct _MI_SESSION_DRIVER
{
    LIST_ENTRY Link;
    PVOID DriverObject;
    BOOLEAN Win32;
    BOOLEAN Unloaded;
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
    ASSERT(Session->Win32Registry == NULL && Session->LoaderHolds == 0);
    ASSERT(IsListEmpty(&Session->RetainedDrivers) && Session->RetainedRegistry == NULL);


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
        Entry = Entry->Flink;
        Count++;
    }
    ASSERT(Entry == Head && Count == Session->ProcessCount);
    ASSERT(Session->TargetWaiters.Flink->Blink == &Session->TargetWaiters);
    ASSERT(Session->TargetWaiters.Blink->Flink == &Session->TargetWaiters);
    ASSERT(!Session->Ending || IsListEmpty(&Session->TargetWaiters));
}
#else
#define MiSessionAssertLocked(Session) ((VOID)0)
#endif

static
VOID
MiSessionWakeTargetsLocked(
    _Inout_ PMI_SESSION Session)
{
    PMM_SESSION_TARGET_WAIT Wait;

    Session->TargetGeneration++;
    while (!IsListEmpty(&Session->TargetWaiters))
    {
        Wait = CONTAINING_RECORD(RemoveHeadList(&Session->TargetWaiters), MM_SESSION_TARGET_WAIT, Link);
        ASSERT(Wait->Parked);
        Wait->Parked = FALSE;
        Wait->Routine(Wait->Context);
    }
    MiSessionAssertLocked(Session);
}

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
    ASSERT(!Native->SessionAttachable);
    if (!Native->SessionLeader)
    {
        Native->SessionLive = TRUE;
        Session->LiveProcessCount++;
    }
    Process->Session = (struct _PSP_SESSION_SPACE *)Session;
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
    _Inout_ PLIST_ENTRY Drivers,
    _Out_ PEX_WIN32_REGISTRY *Registry,
    _Out_ PBOOLEAN Published)
{
    *Registry = NULL;
    *Published = FALSE;
    MiSessionAssertLocked(Session);
    if (Native->SessionLive)
    {
        Native->SessionLive = FALSE;
        Native->SessionAttachable = FALSE;
        ASSERT(Session->LiveProcessCount > 0 && !Session->Ending);
        Session->LiveProcessCount--;
    }
    else if (!Native->SessionLeader)
        return;
    ASSERT(!Native->SessionAttachable);
    if (Session->LiveProcessCount != 0 || Session->Ending)
        return;
    Session->Ending = TRUE;
    MiSessionWakeTargetsLocked(Session);
    if (Session->Win32Registry != NULL)
    {
        *Registry = Session->Win32Registry;
        Session->Win32Registry = NULL;
        *Published = (ExQueryWin32RegistryState(*Registry) == ExWin32RegistryPublished);
        ExCloseWin32Registry(*Registry);
    }
    if (IsListEmpty(&Session->Drivers))
        return;
    Drivers->Flink = Session->Drivers.Flink;
    Drivers->Blink = Session->Drivers.Blink;
    Drivers->Flink->Blink = Drivers;
    Drivers->Blink->Flink = Drivers;
    InitializeListHead(&Session->Drivers);
}

#if DBG && !defined(MM_HOST_TEST)
static
VOID
MiSessionTestSignalDriverObjectRetained(
    _In_ ULONG SessionId)
{
    WCHAR Buffer[80];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Event;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\BaseNamedObjects\\LiberNTWin32DriverObjectRetained-%lu", SessionId)))
        return;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenEvent(&Event, EVENT_MODIFY_STATE, &Attributes)))
        return;
    ZwSetEvent(Event, NULL);
    ZwClose(Event);
}
#endif

static
VOID
MiSessionRetainWin32(
    _Inout_ PMI_SESSION Session,
    _Inout_ PLIST_ENTRY Drivers,
    _In_ PEX_WIN32_REGISTRY Registry)
{
    ULONG Count = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(Session->Ending && Session->Win32Registry == NULL);
    ASSERT(Session->RetainedRegistry == NULL && IsListEmpty(&Session->RetainedDrivers));
    ASSERT(ExQueryWin32RegistryState(Registry) == ExWin32RegistryClosing);
    Session->RetainedRegistry = Registry;
    while (!IsListEmpty(Drivers))
    {
        PMI_SESSION_DRIVER Driver = CONTAINING_RECORD(RemoveHeadList(Drivers), MI_SESSION_DRIVER, Link);

        ASSERT(Count == 0 ? Driver->Win32 && Driver->Unloaded : !Driver->Win32 && !Driver->Unloaded);
        InsertTailList(&Session->RetainedDrivers, &Driver->Link);
        Count++;
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    DPRINT1("Session %lu: window manager retirement is incomplete; keeping its registry, %lu drivers and the session until reboot\n",
            Session->SessionId, Count);
#if DBG && !defined(MM_HOST_TEST)
    {
        PMI_SESSION_DRIVER First = NULL;
        BOOLEAN DriverObjectRetained;

        MiSessionLockAcquire();
        if (!IsListEmpty(&Session->RetainedDrivers))
            First = CONTAINING_RECORD(Session->RetainedDrivers.Flink, MI_SESSION_DRIVER, Link);
        DriverObjectRetained = Session->RetainedRegistry == Registry && Session->Win32Registry == NULL && Session->ReferenceCount > 0 &&
                First != NULL && First->Win32 && First->Unloaded;
        KeReleaseGuardedMutex(&MiSessionLock);
        if (DriverObjectRetained && IoIsSessionDriverKept(First->DriverObject) &&
            ExQueryWin32RegistryState(Registry) == ExWin32RegistryClosing && ExQueryWin32RegistryResources(Registry) != 0)
        {
            MiSessionTestSignalDriverObjectRetained(Session->SessionId);
        }
    }
#endif
}

static
NTSTATUS
MiSessionUnloadDrivers(
    _In_ PEPROCESS Process,
    _In_opt_ PMI_SESSION Session,
    _Inout_ PLIST_ENTRY Drivers,
    _In_opt_ PEX_WIN32_REGISTRY Registry,
    _In_ BOOLEAN Published)
{
    KAPC_STATE ApcState;
    BOOLEAN Attached = FALSE, Ended = FALSE, Complete = TRUE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Registry != NULL || !Published);
    ASSERT(Session != NULL || (Registry == NULL && IsListEmpty(Drivers)));
    if (Published)
    {
        ExWaitWin32RegistryRundown(Registry);
        ExBeginWin32Retirement(Registry);
    }
    if (IsListEmpty(Drivers))
        goto Registry;
    if (PsGetCurrentProcess() != Process)
    {
        KeStackAttachProcess(&Process->Pcb, &ApcState);
        Attached = TRUE;
    }
    while (!IsListEmpty(Drivers))
    {
        PMI_SESSION_DRIVER Driver = CONTAINING_RECORD(RemoveHeadList(Drivers), MI_SESSION_DRIVER, Link);

        ASSERT(!Driver->Unloaded && (!Driver->Win32 || (Published && !Ended)));
        IoCallSessionDriverUnload(Driver->DriverObject);
        Driver->Unloaded = TRUE;
        if (Driver->Win32)
        {
            Ended = TRUE;
            Complete = ExEndWin32Retirement(Registry);
            if (!Complete)
            {
                InsertHeadList(Drivers, &Driver->Link);
                break;
            }
        }
        IoDeleteSessionDriver(Driver->DriverObject);
        ExFreePoolWithTag(Driver, 'dSmM');
    }
    if (Attached)
        KeUnstackDetachProcess(&ApcState);
Registry:
    if (Registry == NULL)
        return STATUS_SUCCESS;
    if (Published)
    {
        if (!Ended)
            Complete = ExEndWin32Retirement(Registry);
        if (!Complete)
        {
            MiSessionRetainWin32(Session, Drivers, Registry);
            return STATUS_UNSUCCESSFUL;
        }
        ExDetachWin32Registry(Registry);
    }
    ASSERT(IsListEmpty(Drivers));
    ExDereferenceWin32Registry(Registry);
    return STATUS_SUCCESS;
}

static
VOID
MiSessionRetire(
    _Inout_ PEPROCESS Process)
{
    LIST_ENTRY Drivers;
    PMI_SESSION Session;
    PEX_WIN32_REGISTRY Registry = NULL;
    BOOLEAN Published = FALSE;

    InitializeListHead(&Drivers);
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session != NULL && MI_PROCESS_OF(Process) != NULL)
        MiSessionRetireLocked(Session, MI_PROCESS_OF(Process), &Drivers, &Registry, &Published);
    KeReleaseGuardedMutex(&MiSessionLock);
    MiSessionUnloadDrivers(Process, Session, &Drivers, Registry, Published);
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
    Driver->Win32 = FALSE;
    Driver->Unloaded = FALSE;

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

NTSTATUS
NTAPI
MmClaimSessionWin32(
    _Inout_ PEX_WIN32_REGISTRY Registry,
    _Out_ PMM_WIN32_LOAD Load)
{
    PEPROCESS Process = PsGetCurrentProcess();
    PMI_SESSION Session;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Registry != NULL);
    RtlZeroMemory(Load, sizeof(*Load));
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session == NULL)
        Status = STATUS_NOT_FOUND;
    else if (Session->Ending || MI_PROCESS_OF(Process)->SessionDeparting)
        Status = STATUS_PROCESS_IS_TERMINATING;
    else if (Session->Win32Registry != NULL || Session->LoaderHolds != 0)
        Status = STATUS_IMAGE_ALREADY_LOADED;
    else
    {
        MiSessionAssertLocked(Session);
        ASSERT(Session->LoaderHoldProcess == NULL);
        ASSERT(Session->ReferenceCount < 0x7ffffffeL);
        InterlockedIncrement(&Session->ReferenceCount);
        Status = ExClaimWin32Registry(Registry, Session, Session->SessionId);
        if (!NT_SUCCESS(Status))
            InterlockedDecrement(&Session->ReferenceCount);
        if (NT_SUCCESS(Status))
        {
            ExReferenceWin32Registry(Registry);
            Session->Win32Registry = Registry;
            InterlockedIncrement(&Session->ReferenceCount);
            Session->LoaderHoldProcess = Process;
            Session->LoaderHolds = 1;
            Load->Session = Session;
            Load->Registry = Registry;
            Load->Loader = Process;
        }
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Status;
}

/* Drops the session reference MmClaimSessionWin32 gave the registry; its detach calls this exactly once */
VOID
NTAPI
MmDereferenceSessionOfRegistry(
    _In_ PVOID SessionEntry)
{
    PMI_SESSION Session = SessionEntry;

    ASSERT(Session != NULL && Session->Win32Registry == NULL);
    MiSessionDereference(Session);
}

VOID
NTAPI
MmRollbackSessionWin32(
    _Inout_ PMM_WIN32_LOAD Load)
{
    PMI_SESSION Session = Load->Session;
    PEX_WIN32_REGISTRY Registry = Load->Registry;
    BOOLEAN Installed;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Session != NULL && Registry != NULL && PsGetCurrentProcess() == Load->Loader);
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(Session->LoaderHolds != 0 && Session->LoaderHoldProcess == Load->Loader);
    Installed = (Session->Win32Registry == Registry);
    if (Installed)
        Session->Win32Registry = NULL;
    if (ExQueryWin32RegistryState(Registry) == ExWin32RegistryClaimed)
        ExCloseWin32Registry(Registry);
    KeReleaseGuardedMutex(&MiSessionLock);

    if (ExConsumeWin32Claim(Registry))
        ExDetachWin32Registry(Registry);
    if (Installed)
        ExDereferenceWin32Registry(Registry);
    Load->Registry = NULL;
}

VOID
NTAPI
MmReleaseSessionWin32Load(
    _Inout_ PMM_WIN32_LOAD Load)
{
    PMI_SESSION Session = Load->Session;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Session != NULL && PsGetCurrentProcess() == Load->Loader);
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(Session->LoaderHolds == 1 && Session->LoaderHoldProcess == Load->Loader);
    Session->LoaderHolds = 0;
    Session->LoaderHoldProcess = NULL;
    KeReleaseGuardedMutex(&MiSessionLock);
    MiSessionDereference(Session);
    RtlZeroMemory(Load, sizeof(*Load));
}

NTSTATUS
NTAPI
MmSessionAddWin32Driver(
    _In_ PVOID DriverObject,
    _Inout_ PMM_WIN32_LOAD Load)
{
    PMI_SESSION Session = Load->Session;
    PEX_WIN32_REGISTRY Registry = Load->Registry;
    PMI_SESSION_DRIVER Driver;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Consumed;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DriverObject != NULL && Session != NULL && Registry != NULL);
    ASSERT(PsGetCurrentProcess() == Load->Loader);
    Driver = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Driver), 'dSmM');
    if (Driver == NULL)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    else
    {
        Driver->DriverObject = DriverObject;
        Driver->Win32 = TRUE;
        Driver->Unloaded = FALSE;
        MiSessionLockAcquire();
        MiSessionAssertLocked(Session);
        ASSERT(MiSessionOfProcess(Load->Loader) == Session);
        ASSERT(Session->LoaderHolds != 0 && Session->LoaderHoldProcess == Load->Loader);
        if (Session->Ending || Session->Win32Registry != Registry)
            Status = STATUS_PROCESS_IS_TERMINATING;
        else
        {
            InsertTailList(&Session->Drivers, &Driver->Link);
            Consumed = ExConsumeWin32Claim(Registry);
            ASSERT(Consumed);
            ExPublishWin32Registry(Registry);
        }
        KeReleaseGuardedMutex(&MiSessionLock);
        if (!NT_SUCCESS(Status))
            ExFreePoolWithTag(Driver, 'dSmM');
    }
    if (!NT_SUCCESS(Status))
        MmRollbackSessionWin32(Load);
    else
        Load->Registry = NULL;
    ASSERT(Load->Registry == NULL);
    return Status;
}

NTSTATUS
NTAPI
MmReferenceProcessWin32Registry(
    _In_ PEPROCESS Process,
    _Out_ PEX_WIN32_REGISTRY *Registry,
    _Out_ PBOOLEAN Managed)
{
    PMI_SESSION Session;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Registry = NULL;
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    *Managed = (Session != NULL);
    if (Session != NULL)
    {
        PMI_PROCESS Native = MI_PROCESS_OF(Process);

        MiSessionAssertLocked(Session);
        ASSERT(Native == NULL || !Native->SessionAttachable || (Native->SessionLive && !Native->SessionLeader));
        if (Native == NULL || !Native->SessionAttachable || Native->SessionDeparting)
        {
            Status = STATUS_PROCESS_IS_TERMINATING;
        }
        else if (Session->Win32Registry != NULL)
        {
            ExReferenceWin32Registry(Session->Win32Registry);
            *Registry = Session->Win32Registry;
        }
        else
        {
            Status = Session->Ending ? STATUS_PROCESS_IS_TERMINATING : STATUS_RETRY;
        }
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Status;
}

/* A process still under construction: its final session is known but it is not yet published */
NTSTATUS
NTAPI
MmReferenceConstructingWin32Registry(
    _In_ PEPROCESS Process,
    _Out_ PEX_WIN32_REGISTRY *Registry)
{
    PMI_SESSION Session;
    PMI_PROCESS Native = MI_PROCESS_OF(Process);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Registry = NULL;
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session != NULL)
    {
        MiSessionAssertLocked(Session);
        ASSERT(Native == NULL || !Native->SessionAttachable);
        if (Native == NULL || !Native->SessionLive || Native->SessionDeparting || Session->Ending)
            Status = STATUS_PROCESS_IS_TERMINATING;
        else if (Session->Win32Registry != NULL)
        {
            ExReferenceWin32Registry(Session->Win32Registry);
            *Registry = Session->Win32Registry;
        }
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Status;
}

VOID
MiSessionPublishProcess(
    _Inout_ PEPROCESS Process)
{
    PMI_PROCESS Native = MI_PROCESS_OF(Process);
    PMI_SESSION Session;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Process->AddressSpaceInitialized == 2);
    if (Native == NULL)
        return;
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (Session != NULL && Native->SessionLive)
    {
        ASSERT(!Native->SessionLeader && !Session->Ending);
        ASSERT(!Native->SessionAttachable);
        Native->SessionAttachable = TRUE;
        MiSessionWakeTargetsLocked(Session);
    }
    KeReleaseGuardedMutex(&MiSessionLock);
}

VOID
NTAPI
MmPublishSessionProcess(
    _Inout_ PEPROCESS Process)
{
    MiSessionPublishProcess(Process);
}

#if DBG
VOID
MiSessionAssertUnpublished(
    _In_ PEPROCESS Process)
{
    PMI_PROCESS Native = MI_PROCESS_OF(Process);
    PMI_SESSION Session;
    KAPC_STATE ApcState;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    ASSERT(Native == NULL || !Native->SessionAttachable);
    if (Session != NULL)
        Session->ReferenceCount++;
    KeReleaseGuardedMutex(&MiSessionLock);
    if (Session == NULL)
        return;

    Status = MmAttachSessionTarget(Session, &ApcState, NULL);
    if (NT_SUCCESS(Status))
    {
        ASSERT(PsGetCurrentProcess() != Process);
        MmDetachSession(Session, &ApcState);
    }
    MiSessionDereference(Session);
}
#endif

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
    InitializeListHead(&Session->RetainedDrivers);
    InitializeListHead(&Session->TargetWaiters);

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
    PEX_WIN32_REGISTRY Registry = NULL;
    BOOLEAN Published = FALSE;
    BOOLEAN Free = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    InitializeListHead(&Drivers);
    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    if (!(Process->Flags & PSF_PROCESS_IN_SESSION_BIT) || !MiIsSessionLeader(Process) || Session == NULL)
        Status = STATUS_UNABLE_TO_FREE_VM;
    else if (MI_PROCESS_OF(Process)->SessionDeparting)
        Status = STATUS_DEVICE_BUSY;
    else if (Session->SessionId != SessionId)
        Status = STATUS_INVALID_PARAMETER;
    else if (Session->LoaderHolds != 0 && Session->LoaderHoldProcess == Process)
        Status = STATUS_DEVICE_BUSY;
    else
    {
        MI_PROCESS_OF(Process)->SessionDeparting = TRUE;
        MiSessionRetireLocked(Session, MI_PROCESS_OF(Process), &Drivers, &Registry, &Published);
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    if (!NT_SUCCESS(Status))
        return Status;

    MiSessionUnloadDrivers(Process, Session, &Drivers, Registry, Published);

    MiSessionLockAcquire();
    ASSERT(MiSessionOfProcess(Process) == Session);
    ASSERT(MI_PROCESS_OF(Process)->SessionDeparting);
    Free = MiSessionLeaveLocked(Process);
    MI_PROCESS_OF(Process)->SessionDeparting = FALSE;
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
    PMI_SESSION Session;
    ULONG Id;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    Id = MiIsSessionLeader(Process) || Session == NULL ? 0 : Session->SessionId;
    KeReleaseGuardedMutex(&MiSessionLock);
    return Id;
}

ULONG
NTAPI
MmGetSessionIdEx(
    _In_ PEPROCESS Process)
{
    PMI_SESSION Session;
    ULONG Id;

    MiSessionLockAcquire();
    Session = MiSessionOfProcess(Process);
    Id = MiIsSessionLeader(Process) || Session == NULL ? (ULONG)-1 : Session->SessionId;
    KeReleaseGuardedMutex(&MiSessionLock);
    return Id;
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
    PEX_WIN32_REGISTRY Registry = NULL;
    BOOLEAN Published = FALSE;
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
    ASSERT(MI_PROCESS_OF(Process) == NULL || !MI_PROCESS_OF(Process)->SessionAttachable);
    if (Target == NULL || Target->Ending || MI_PROCESS_OF(Process) == NULL || MiIsSessionLeader(Process) ||
        MI_PROCESS_OF(Process)->SessionAttachable)
    {
        KeReleaseGuardedMutex(&MiSessionLock);
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Target->ReferenceCount < 0x7fffffffL && Target->LiveProcessCount < 0x7fffffffL);
    InterlockedIncrement(&Target->ReferenceCount);
    Target->LiveProcessCount++;
    if (Current != NULL)
        MiSessionRetireLocked(Current, MI_PROCESS_OF(Process), &Drivers, &Registry, &Published);
    KeReleaseGuardedMutex(&MiSessionLock);

    MiSessionUnloadDrivers(Process, Current, &Drivers, Registry, Published);

    MiSessionLockAcquire();
    ASSERT(Target->LiveProcessCount > 0 && !Target->Ending);
    Target->LiveProcessCount--;
    /* The only mover, PspMoveToTokenSession, runs once during creation and holds a process reference */
    ASSERT(MiSessionOfProcess(Process) == Current);
    if (Current != NULL)
        Free = MiSessionLeaveLocked(Process);
    MiSessionJoinLocked(Target, Process);
    ASSERT(MiSessionOfProcess(Process) == Target && Target->SessionId == SessionId);
    ASSERT(!MI_PROCESS_OF(Process)->SessionAttachable);
    KeReleaseGuardedMutex(&MiSessionLock);

    if (Free)
        MiSessionFree(Current);
    MiSessionDereference(Target);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmAttachSessionTarget(
    _Inout_ PVOID SessionEntry,
    _Out_ PKAPC_STATE ApcState,
    _Out_opt_ PULONG Generation)
{
    PMI_SESSION Session = SessionEntry;
    PEPROCESS Process = NULL;
    PLIST_ENTRY Entry;

    RtlZeroMemory(ApcState, sizeof(*ApcState));
    if (Generation != NULL)
        *Generation = 0;
    if (Session == NULL)
        return STATUS_INVALID_PARAMETER;
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(Session->ReferenceCount > Session->ProcessCount);
    if (Generation != NULL)
        *Generation = Session->TargetGeneration;
    for (Entry = Session->Ending ? &Session->Processes : Session->Processes.Flink;
         Entry != &Session->Processes;
         Entry = Entry->Flink)
    {
        PMI_PROCESS Native = CONTAINING_RECORD(Entry, MI_PROCESS, SessionLink);
        PEPROCESS Candidate = Native->SessionProcess;

        ASSERT(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
        ASSERT(Candidate != NULL && MiSessionOfProcess(Candidate) == Session);
        ASSERT(!Native->SessionAttachable || (Native->SessionLive && Candidate->AddressSpaceInitialized == 2));
        if (!Native->SessionAttachable ||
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

NTSTATUS
NTAPI
MmAttachSession(
    _Inout_ PVOID SessionEntry,
    _Out_ PKAPC_STATE ApcState)
{
    return MmAttachSessionTarget(SessionEntry, ApcState, NULL);
}

NTSTATUS
NTAPI
MmParkSessionTarget(
    _Inout_ PVOID SessionEntry,
    _In_ ULONG Generation,
    _Inout_ PMM_SESSION_TARGET_WAIT Wait)
{
    PMI_SESSION Session = SessionEntry;
    NTSTATUS Status;

    ASSERT(Session != NULL && Wait != NULL && Wait->Routine != NULL);
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    ASSERT(!Wait->Parked);
    if (Session->Ending)
        Status = STATUS_PROCESS_IS_TERMINATING;
    else if (Session->TargetGeneration != Generation)
        Status = STATUS_RETRY;
    else
    {
        Wait->Parked = TRUE;
        InsertTailList(&Session->TargetWaiters, &Wait->Link);
        Status = STATUS_PENDING;
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Status;
}

/* Returns once every target wait routine of the session that was running has finished: they all run under MiSessionLock */
VOID
NTAPI
MmJoinSessionTargets(
    _In_ PVOID SessionEntry)
{
    PMI_SESSION Session = SessionEntry;

    ASSERT(Session != NULL);
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    KeReleaseGuardedMutex(&MiSessionLock);
}

BOOLEAN
NTAPI
MmCancelSessionTarget(
    _Inout_ PVOID SessionEntry,
    _Inout_ PMM_SESSION_TARGET_WAIT Wait)
{
    PMI_SESSION Session = SessionEntry;
    BOOLEAN Cancelled = FALSE;

    ASSERT(Session != NULL && Wait != NULL);
    MiSessionLockAcquire();
    MiSessionAssertLocked(Session);
    if (Wait->Parked)
    {
        RemoveEntryList(&Wait->Link);
        Wait->Parked = FALSE;
        Cancelled = TRUE;
    }
    KeReleaseGuardedMutex(&MiSessionLock);
    return Cancelled;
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
