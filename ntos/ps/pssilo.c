/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Silo context slots, silo monitors and silo queries for the host silo
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "pspriv.h"

#define NDEBUG
#include <debug.h>

#define PSP_SILO_CONTEXT_SLOTS 32
#define PSP_SILO_CONTEXT_TAG   'cSsP'
#define PSP_SILO_MONITOR_TAG   'mSsP'
#define PSP_SILO_CONTEXT_MAGIC 0x58435350

typedef struct DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) _PSP_SILO_CONTEXT_HEADER
{
    ULONG Magic;
    volatile LONG ReferenceCount;
    SILO_CONTEXT_CLEANUP_CALLBACK Cleanup;
    ULONG Size;
    ULONG Reserved;
} PSP_SILO_CONTEXT_HEADER, *PPSP_SILO_CONTEXT_HEADER;

C_ASSERT((sizeof(PSP_SILO_CONTEXT_HEADER) % MEMORY_ALLOCATION_ALIGNMENT) == 0);

typedef struct _SILO_MONITOR
{
    LIST_ENTRY Links;
    SILO_MONITOR_REGISTRATION Registration;
    ULONG ContextSlot;
    BOOLEAN Started;
    BOOLEAN HostCreated;
} SILO_MONITOR;

static KSPIN_LOCK PspSiloLock;
static BOOLEAN PspSiloLockInitialized;
static ULONG PspSiloSlotsInUse;
static PVOID PspHostSiloContexts[PSP_SILO_CONTEXT_SLOTS];
static ULONG PspHostSiloPermanentSlots;
static LIST_ENTRY PspSiloMonitors = { &PspSiloMonitors, &PspSiloMonitors };

static
VOID
PspInitializeSiloLock(VOID)
{
    if (!PspSiloLockInitialized)
    {
        KeInitializeSpinLock(&PspSiloLock);
        PspSiloLockInitialized = TRUE;
    }
}

static inline
KIRQL
PspAcquireSiloLock(VOID)
{
    KIRQL OldIrql;

    PspInitializeSiloLock();
    KeAcquireSpinLock(&PspSiloLock, &OldIrql);
    return OldIrql;
}

static inline
VOID
PspReleaseSiloLock(
    _In_ KIRQL OldIrql)
{
    KeReleaseSpinLock(&PspSiloLock, OldIrql);
}

FORCEINLINE
PPSP_SILO_CONTEXT_HEADER
PspSiloContextHeader(
    _In_ PVOID SiloContext)
{
    PPSP_SILO_CONTEXT_HEADER Header = (PPSP_SILO_CONTEXT_HEADER)SiloContext - 1;

    ASSERT(Header->Magic == PSP_SILO_CONTEXT_MAGIC);
    ASSERT(Header->ReferenceCount > 0);
    return Header;
}

static
BOOLEAN
PspIsValidSiloSlot(
    _In_ ULONG ContextSlot)
{
    return ContextSlot < PSP_SILO_CONTEXT_SLOTS;
}

static
NTSTATUS
PspCheckHostSilo(
    _In_opt_ PESILO Silo)
{
    return Silo == NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
NTAPI
PsAllocSiloContextSlot(
    _In_ ULONG_PTR Reserved,
    _Out_ ULONG *ReturnedContextSlot)
{
    KIRQL OldIrql;
    ULONG Slot;

    UNREFERENCED_PARAMETER(Reserved);

    if (ReturnedContextSlot == NULL)
        return STATUS_INVALID_PARAMETER;

    OldIrql = PspAcquireSiloLock();
    for (Slot = 0; Slot < PSP_SILO_CONTEXT_SLOTS; Slot++)
    {
        if (!(PspSiloSlotsInUse & (1UL << Slot)))
        {
            PspSiloSlotsInUse |= 1UL << Slot;
            PspReleaseSiloLock(OldIrql);
            *ReturnedContextSlot = Slot;
            return STATUS_SUCCESS;
        }
    }
    PspReleaseSiloLock(OldIrql);
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS
NTAPI
PsFreeSiloContextSlot(
    _In_ ULONG ContextSlot)
{
    KIRQL OldIrql;

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot) || !(PspSiloSlotsInUse & (1UL << ContextSlot)))
    {
        PspReleaseSiloLock(OldIrql);
        return STATUS_INVALID_PARAMETER;
    }
    PspSiloSlotsInUse &= ~(1UL << ContextSlot);
    PspReleaseSiloLock(OldIrql);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PsCreateSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG Size,
    _In_ POOL_TYPE PoolType,
    _In_opt_ SILO_CONTEXT_CLEANUP_CALLBACK ContextCleanupCallback,
    _Outptr_result_bytebuffer_(Size) PVOID *ReturnedSiloContext)
{
    PPSP_SILO_CONTEXT_HEADER Header;

    if (ReturnedSiloContext == NULL)
        return STATUS_INVALID_PARAMETER;
    *ReturnedSiloContext = NULL;
    if (!NT_SUCCESS(PspCheckHostSilo(Silo)) ||
        (PoolType != PagedPool && PoolType != NonPagedPoolNx) ||
        Size > MAXULONG - sizeof(PSP_SILO_CONTEXT_HEADER))
        return STATUS_INVALID_PARAMETER;

    Header = ExAllocatePoolWithTag(PoolType, sizeof(*Header) + Size, PSP_SILO_CONTEXT_TAG);
    if (Header == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Header, sizeof(*Header) + Size);
    Header->Magic = PSP_SILO_CONTEXT_MAGIC;
    Header->ReferenceCount = 1;
    Header->Cleanup = ContextCleanupCallback;
    Header->Size = Size;
    *ReturnedSiloContext = Header + 1;
    return STATUS_SUCCESS;
}

VOID
NTAPI
PsReferenceSiloContext(
    _In_ PVOID SiloContext)
{
    PPSP_SILO_CONTEXT_HEADER Header = PspSiloContextHeader(SiloContext);
    LONG Count = InterlockedIncrement(&Header->ReferenceCount);

    ASSERT(Count > 1);
    UNREFERENCED_PARAMETER(Count);
}

VOID
NTAPI
PsDereferenceSiloContext(
    _In_ PVOID SiloContext)
{
    PPSP_SILO_CONTEXT_HEADER Header = PspSiloContextHeader(SiloContext);
    LONG Count = InterlockedDecrement(&Header->ReferenceCount);

    ASSERT(Count >= 0);
    if (Count != 0)
        return;

    if (Header->Cleanup != NULL)
        Header->Cleanup(SiloContext);
    Header->Magic = 0;
    ExFreePoolWithTag(Header, PSP_SILO_CONTEXT_TAG);
}

static
NTSTATUS
PspInsertSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _In_ PVOID SiloContext,
    _In_ BOOLEAN Permanent)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    if (!NT_SUCCESS(PspCheckHostSilo(Silo)) || SiloContext == NULL)
        return STATUS_INVALID_PARAMETER;
    PspSiloContextHeader(SiloContext);

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (PspHostSiloContexts[ContextSlot] != NULL)
    {
        Status = STATUS_NOT_SUPPORTED;
    }
    else
    {
        PsReferenceSiloContext(SiloContext);
        PspHostSiloContexts[ContextSlot] = SiloContext;
        if (Permanent)
            PspHostSiloPermanentSlots |= 1UL << ContextSlot;
        Status = STATUS_SUCCESS;
    }
    PspReleaseSiloLock(OldIrql);
    return Status;
}

NTSTATUS
NTAPI
PsInsertSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _In_ PVOID SiloContext)
{
    return PspInsertSiloContext(Silo, ContextSlot, SiloContext, FALSE);
}

NTSTATUS
NTAPI
PsInsertPermanentSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _In_ PVOID SiloContext)
{
    return PspInsertSiloContext(Silo, ContextSlot, SiloContext, TRUE);
}

NTSTATUS
NTAPI
PsReplaceSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _In_ PVOID NewSiloContext,
    _Outptr_opt_result_maybenull_ PVOID *OldSiloContext)
{
    PVOID Old = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (OldSiloContext != NULL)
        *OldSiloContext = NULL;
    if (!NT_SUCCESS(PspCheckHostSilo(Silo)) || NewSiloContext == NULL)
        return STATUS_INVALID_PARAMETER;
    PspSiloContextHeader(NewSiloContext);

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (PspHostSiloPermanentSlots & (1UL << ContextSlot))
    {
        Status = STATUS_NOT_SUPPORTED;
    }
    else
    {
        PsReferenceSiloContext(NewSiloContext);
        Old = PspHostSiloContexts[ContextSlot];
        PspHostSiloContexts[ContextSlot] = NewSiloContext;
        Status = STATUS_SUCCESS;
    }
    PspReleaseSiloLock(OldIrql);

    if (Old != NULL)
    {
        if (OldSiloContext != NULL)
            *OldSiloContext = Old;
        else
            PsDereferenceSiloContext(Old);
    }
    return Status;
}

NTSTATUS
NTAPI
PsRemoveSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _Outptr_opt_result_maybenull_ PVOID *RemovedSiloContext)
{
    PVOID Removed = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (RemovedSiloContext != NULL)
        *RemovedSiloContext = NULL;
    if (!NT_SUCCESS(PspCheckHostSilo(Silo)))
        return STATUS_INVALID_PARAMETER;

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if (PspHostSiloPermanentSlots & (1UL << ContextSlot))
    {
        Status = STATUS_NOT_SUPPORTED;
    }
    else if ((Removed = PspHostSiloContexts[ContextSlot]) == NULL)
    {
        Status = STATUS_NOT_FOUND;
    }
    else
    {
        PspHostSiloContexts[ContextSlot] = NULL;
        Status = STATUS_SUCCESS;
    }
    PspReleaseSiloLock(OldIrql);

    if (Removed != NULL && NT_SUCCESS(Status))
    {
        if (RemovedSiloContext != NULL)
            *RemovedSiloContext = Removed;
        else
            PsDereferenceSiloContext(Removed);
    }
    return Status;
}

NTSTATUS
NTAPI
PsGetSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _Outptr_result_nullonfailure_ PVOID *ReturnedSiloContext)
{
    PVOID Context = NULL;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (ReturnedSiloContext == NULL)
        return STATUS_INVALID_PARAMETER;
    *ReturnedSiloContext = NULL;
    if (!NT_SUCCESS(PspCheckHostSilo(Silo)))
        return STATUS_INVALID_PARAMETER;

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else if ((Context = PspHostSiloContexts[ContextSlot]) == NULL)
    {
        Status = STATUS_NOT_FOUND;
    }
    else
    {
        PsReferenceSiloContext(Context);
        Status = STATUS_SUCCESS;
    }
    PspReleaseSiloLock(OldIrql);

    if (NT_SUCCESS(Status))
        *ReturnedSiloContext = Context;
    return Status;
}

NTSTATUS
NTAPI
PsMakeSiloContextPermanent(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    if (!NT_SUCCESS(PspCheckHostSilo(Silo)))
        return STATUS_INVALID_PARAMETER;

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot))
        Status = STATUS_INVALID_PARAMETER;
    else if (PspHostSiloContexts[ContextSlot] == NULL)
        Status = STATUS_NOT_FOUND;
    else
    {
        PspHostSiloPermanentSlots |= 1UL << ContextSlot;
        Status = STATUS_SUCCESS;
    }
    PspReleaseSiloLock(OldIrql);
    return Status;
}

NTSTATUS
NTAPI
PsGetPermanentSiloContext(
    _In_ PESILO Silo,
    _In_ ULONG ContextSlot,
    _Outptr_result_nullonfailure_ PVOID *ReturnedSiloContext)
{
    KIRQL OldIrql;
    NTSTATUS Status;
    PVOID Context = NULL;

    if (ReturnedSiloContext == NULL)
        return STATUS_INVALID_PARAMETER;
    *ReturnedSiloContext = NULL;
    if (!NT_SUCCESS(PspCheckHostSilo(Silo)))
        return STATUS_INVALID_PARAMETER;

    OldIrql = PspAcquireSiloLock();
    if (!PspIsValidSiloSlot(ContextSlot))
        Status = STATUS_INVALID_PARAMETER;
    else if ((Context = PspHostSiloContexts[ContextSlot]) == NULL)
        Status = STATUS_NOT_FOUND;
    else if (!(PspHostSiloPermanentSlots & (1UL << ContextSlot)))
        Status = STATUS_NOT_SUPPORTED;
    else
        Status = STATUS_SUCCESS;
    PspReleaseSiloLock(OldIrql);

    if (NT_SUCCESS(Status))
        *ReturnedSiloContext = Context;
    return Status;
}

NTSTATUS
NTAPI
PsRegisterSiloMonitor(
    _In_ PSILO_MONITOR_REGISTRATION Registration,
    _Outptr_ PSILO_MONITOR *ReturnedMonitor)
{
    PSILO_MONITOR Monitor;
    NTSTATUS Status;
    KIRQL OldIrql;

    PAGED_CODE();

    if (ReturnedMonitor == NULL)
        return STATUS_INVALID_PARAMETER;
    *ReturnedMonitor = NULL;
    if (Registration == NULL || Registration->Version == 0 || Registration->DriverObjectName == NULL ||
        Registration->DriverObjectName->Length == 0 ||
        (Registration->CreateCallback == NULL && Registration->TerminateCallback == NULL))
        return STATUS_INVALID_PARAMETER;

    Monitor = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Monitor), PSP_SILO_MONITOR_TAG);
    if (Monitor == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Monitor, sizeof(*Monitor));
    Monitor->Registration = *Registration;

    Status = PsAllocSiloContextSlot(0, &Monitor->ContextSlot);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Monitor, PSP_SILO_MONITOR_TAG);
        return Status;
    }

    OldIrql = PspAcquireSiloLock();
    InsertTailList(&PspSiloMonitors, &Monitor->Links);
    PspReleaseSiloLock(OldIrql);

    *ReturnedMonitor = Monitor;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
PsStartSiloMonitor(
    _In_ PSILO_MONITOR Monitor)
{
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (Monitor == NULL || Monitor->Started)
        return STATUS_INVALID_PARAMETER;

    Monitor->Started = TRUE;
    if (Monitor->Registration.MonitorHost && Monitor->Registration.CreateCallback != NULL)
    {
        Status = Monitor->Registration.CreateCallback(PsGetHostSilo());
        Monitor->HostCreated = NT_SUCCESS(Status);
        if (!NT_SUCCESS(Status))
            Monitor->Started = FALSE;
    }
    return Status;
}

ULONG
NTAPI
PsGetSiloMonitorContextSlot(
    _In_ PSILO_MONITOR Monitor)
{
    ASSERT(Monitor != NULL);
    return Monitor->ContextSlot;
}

VOID
NTAPI
PsUnregisterSiloMonitor(
    _In_ PSILO_MONITOR Monitor)
{
    KIRQL OldIrql;

    PAGED_CODE();

    if (Monitor == NULL)
        return;

    if (Monitor->Started && Monitor->Registration.MonitorHost && Monitor->Registration.TerminateCallback != NULL)
        Monitor->Registration.TerminateCallback(PsGetHostSilo());
    OldIrql = PspAcquireSiloLock();
    RemoveEntryList(&Monitor->Links);
    PspReleaseSiloLock(OldIrql);

    PsFreeSiloContextSlot(Monitor->ContextSlot);
    ExFreePoolWithTag(Monitor, PSP_SILO_MONITOR_TAG);
}

NTSTATUS
NTAPI
PsAcquireSiloHardReference(
    _In_ PESILO Silo)
{
    return PspCheckHostSilo(Silo);
}

VOID
NTAPI
PsReleaseSiloHardReference(
    _In_ PESILO Silo)
{
    ASSERT(Silo == NULL);
    UNREFERENCED_PARAMETER(Silo);
}

GUID*
NTAPI
PsGetSiloContainerId(
    _In_ PESILO Silo)
{
    UNREFERENCED_PARAMETER(Silo);
    return NULL;
}

VOID
NTAPI
PsTerminateServerSilo(
    _In_ PESILO ServerSilo,
    _In_ NTSTATUS ExitStatus)
{
    ASSERT(ServerSilo != NULL);
    UNREFERENCED_PARAMETER(ServerSilo);
    UNREFERENCED_PARAMETER(ExitStatus);
}

PESILO
NTAPI
PsGetCurrentSilo(VOID)
{
    return (PESILO)PsGetCurrentThread()->Silo;
}

NTSTATUS
NTAPI
PsGetJobSilo(
    _In_ PEJOB Job,
    _Outptr_ PESILO *Silo)
{
    UNREFERENCED_PARAMETER(Silo);
    if (Job == NULL)
        return STATUS_INVALID_PARAMETER;
    return STATUS_JOB_NO_CONTAINER;
}

NTSTATUS
NTAPI
PsGetJobServerSilo(
    _In_opt_ PEJOB Job,
    _Outptr_ PESILO *ServerSilo)
{
    if (ServerSilo == NULL)
        return STATUS_INVALID_PARAMETER;
    if (Job == NULL)
    {
        *ServerSilo = NULL;
        return STATUS_INVALID_PARAMETER;
    }
    *ServerSilo = PsGetEffectiveServerSilo(NULL);
    return STATUS_SUCCESS;
}

PESILO
NTAPI
PsGetEffectiveServerSilo(
    _In_ PESILO Silo)
{
    UNREFERENCED_PARAMETER(Silo);
    return PsGetHostSilo();
}

PESILO
NTAPI
PsGetParentSilo(
    _In_opt_ PEJOB Job)
{
    UNREFERENCED_PARAMETER(Job);
    return PsGetHostSilo();
}

PESILO
NTAPI
PsGetThreadServerSilo(
    _In_ PETHREAD Thread)
{
    ASSERT(Thread != NULL);
    UNREFERENCED_PARAMETER(Thread);
    return PsGetHostSilo();
}

static UNICODE_STRING PspEmptySiloName = RTL_CONSTANT_STRING(L"");

PUNICODE_STRING
NTAPI
PsGetCurrentServerSiloName(VOID)
{
    return &PspEmptySiloName;
}

NTSTATUS
NTAPI
SeQueryServerSiloToken(
    _In_ PACCESS_TOKEN Token,
    _Out_ PESILO *pServerSilo)
{
    if (Token == NULL || pServerSilo == NULL)
        return STATUS_INVALID_PARAMETER;
    *pServerSilo = PsGetHostSilo();
    return STATUS_SUCCESS;
}

PESILO
NTAPI
IoGetSilo(
    _In_ PFILE_OBJECT FileObject)
{
    ASSERT(FileObject != NULL);
    UNREFERENCED_PARAMETER(FileObject);
    return PsGetHostSilo();
}

PIO_FOEXT_SILO_PARAMETERS
NTAPI
IoGetSiloParameters(
    _In_ PFILE_OBJECT FileObject)
{
    ASSERT(FileObject != NULL);
    UNREFERENCED_PARAMETER(FileObject);
    return NULL;
}
