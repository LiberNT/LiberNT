/*
 * PROJECT:     Partition manager driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and write statistics of disks and volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "partmgr.h"

typedef struct _PARTMGR_COUNTED_REQUEST
{
    PPARTMGR_COUNTERS Counters;
    ULONGLONG StartTime;
} PARTMGR_COUNTED_REQUEST, *PPARTMGR_COUNTED_REQUEST;

VOID
CountersInitialize(
    _Out_ PPARTMGR_COUNTERS Counters)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    RtlZeroMemory(Counters, sizeof(*Counters));
    KeInitializeSpinLock(&Counters->Lock);
    ExInitializeNPagedLookasideList(&Counters->Requests,
                                    NULL,
                                    NULL,
                                    0,
                                    sizeof(PARTMGR_COUNTED_REQUEST),
                                    TAG_PARTMGR,
                                    0);
}

VOID
CountersDelete(
    _Inout_ PPARTMGR_COUNTERS Counters)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Counters->OutstandingRequests == 0);

    ExDeleteNPagedLookasideList(&Counters->Requests);
}

NTSTATUS
CountersQuery(
    _Inout_ PPARTMGR_COUNTERS Counters,
    _In_ PIRP Irp,
    _In_ ULONG DeviceNumber,
    _In_reads_(8) PCWSTR ManagerName)
{
    PDISK_PERFORMANCE Performance = Irp->AssociatedIrp.SystemBuffer;
    ULONGLONG Now;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(*Performance));

    RtlZeroMemory(Performance, sizeof(*Performance));
    KeQuerySystemTime(&Performance->QueryTime);
    Performance->StorageDeviceNumber = DeviceNumber;
    RtlCopyMemory(Performance->StorageManagerName, ManagerName, sizeof(Performance->StorageManagerName));

    KeAcquireSpinLock(&Counters->Lock, &OldIrql);
    Now = KeQueryInterruptTime();
    ASSERT(Counters->ReferenceCount >= 0);
    ASSERT(Counters->OutstandingRequests >= 0);
    if (Counters->ReferenceCount == MAXLONG)
    {
        KeReleaseSpinLock(&Counters->Lock, OldIrql);
        Irp->IoStatus.Information = 0;
        return STATUS_INVALID_PARAMETER;
    }
    if (Counters->ReferenceCount == 0)
        Counters->IdleStartTime = Now;
    Counters->ReferenceCount++;

    Performance->BytesRead.QuadPart = Counters->BytesRead;
    Performance->BytesWritten.QuadPart = Counters->BytesWritten;
    Performance->ReadTime.QuadPart = Counters->ReadTime;
    Performance->WriteTime.QuadPart = Counters->WriteTime;
    Performance->IdleTime.QuadPart = Counters->IdleTime;
    if (Counters->OutstandingRequests == 0)
    {
        ASSERT(Now >= Counters->IdleStartTime);
        Performance->IdleTime.QuadPart += Now - Counters->IdleStartTime;
    }
    Performance->ReadCount = Counters->ReadCount;
    Performance->WriteCount = Counters->WriteCount;
    Performance->QueueDepth = Counters->OutstandingRequests;
    KeReleaseSpinLock(&Counters->Lock, OldIrql);

    Irp->IoStatus.Information = sizeof(*Performance);
    return STATUS_SUCCESS;
}

NTSTATUS
CountersDisable(
    _Inout_ PPARTMGR_COUNTERS Counters,
    _In_ PIRP Irp)
{
    ULONGLONG Now;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(&Counters->Lock, &OldIrql);
    Now = KeQueryInterruptTime();
    ASSERT(Counters->ReferenceCount >= 0);
    if (Counters->ReferenceCount > 0)
    {
        Counters->ReferenceCount--;
        if (Counters->ReferenceCount == 0 && Counters->OutstandingRequests == 0)
        {
            ASSERT(Now >= Counters->IdleStartTime);
            Counters->IdleTime += Now - Counters->IdleStartTime;
        }
    }
    KeReleaseSpinLock(&Counters->Lock, OldIrql);

    Irp->IoStatus.Information = 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
CountersRequestCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PFDO_EXTENSION Extension = DeviceObject->DeviceExtension;
    PPARTMGR_COUNTED_REQUEST Request = Context;
    PPARTMGR_COUNTERS Counters = Request->Counters;
    ULONGLONG Transferred = NT_SUCCESS(Irp->IoStatus.Status) ? Irp->IoStatus.Information : 0;
    ULONGLONG Now;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    KeAcquireSpinLock(&Counters->Lock, &OldIrql);
    Now = KeQueryInterruptTime();
    ASSERT(Now >= Request->StartTime);
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_READ)
    {
        Counters->BytesRead += Transferred;
        Counters->ReadTime += Now - Request->StartTime;
        Counters->ReadCount++;
    }
    else
    {
        Counters->BytesWritten += Transferred;
        Counters->WriteTime += Now - Request->StartTime;
        Counters->WriteCount++;
    }
    ASSERT(Counters->OutstandingRequests > 0);
    Counters->OutstandingRequests--;
    if (Counters->OutstandingRequests == 0)
        Counters->IdleStartTime = Now;
    KeReleaseSpinLock(&Counters->Lock, OldIrql);

    ExFreeToNPagedLookasideList(&Counters->Requests, Request);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    return STATUS_CONTINUE_COMPLETION;
}

static
BOOLEAN
CountersBeginRequest(
    _Inout_ PPARTMGR_COUNTERS Counters,
    _Out_ PPARTMGR_COUNTED_REQUEST Request)
{
    ULONGLONG Now;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Counters->Lock, &OldIrql);
    Now = KeQueryInterruptTime();
    ASSERT(Counters->ReferenceCount >= 0);
    if (Counters->ReferenceCount == 0)
    {
        KeReleaseSpinLock(&Counters->Lock, OldIrql);
        return FALSE;
    }
    if (Counters->OutstandingRequests == 0)
    {
        ASSERT(Now >= Counters->IdleStartTime);
        Counters->IdleTime += Now - Counters->IdleStartTime;
    }
    ASSERT(Counters->OutstandingRequests >= 0);
    Counters->OutstandingRequests++;
    KeReleaseSpinLock(&Counters->Lock, OldIrql);

    Request->Counters = Counters;
    Request->StartTime = Now;
    return TRUE;
}

NTSTATUS
CountersForwardRequest(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PPARTMGR_COUNTERS Counters,
    _In_ PIRP Irp)
{
    PFDO_EXTENSION Extension = DeviceObject->DeviceExtension;
    PPARTMGR_COUNTED_REQUEST Request;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_READ ||
           IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_WRITE);

    if (ReadNoFence(&Counters->ReferenceCount) == 0)
        return ForwardIrpAndForget(DeviceObject, Irp);

    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return PartMgrFailIrp(Irp, Status);

    Request = ExAllocateFromNPagedLookasideList(&Counters->Requests);
    if (Request == NULL || !CountersBeginRequest(Counters, Request))
    {
        if (Request != NULL)
            ExFreeToNPagedLookasideList(&Counters->Requests, Request);
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
        return ForwardIrpAndForget(DeviceObject, Irp);
    }

    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, CountersRequestCompletion, Request, TRUE, TRUE, TRUE);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

VOID
PartMgrInitializeUsage(
    _Inout_ PDEVICE_OBJECT Device)
{
    PFDO_EXTENSION Extension = Device->DeviceExtension;
    PPARTMGR_USAGE Usage = &Extension->Usage;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Extension->LowerDevice != NULL);
    KeInitializeEvent(&Usage->Event, SynchronizationEvent, TRUE);
    Usage->Pageable = (ReadULongAcquire(&Extension->LowerDevice->Flags) & DO_POWER_PAGABLE) != 0;
    if (Usage->Pageable)
        Device->Flags |= DO_POWER_PAGABLE;
}

static
VOID
PartMgrAcquireUsage(
    _Inout_ PPARTMGR_USAGE Usage)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeEnterCriticalRegion();
    KeWaitForSingleObject(&Usage->Event, Executive, KernelMode, FALSE, NULL);
    ASSERT(KeReadStateEvent(&Usage->Event) == 0);
}

static
VOID
PartMgrReleaseUsage(
    _Inout_ PPARTMGR_USAGE Usage)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeAreApcsDisabled());
    ASSERT(KeReadStateEvent(&Usage->Event) == 0);
    KeSetEvent(&Usage->Event, IO_NO_INCREMENT, FALSE);
    KeLeaveCriticalRegion();
}

VOID
PartMgrSetStarted(
    _Inout_ PPARTMGR_USAGE Usage,
    _In_ BOOLEAN Started)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    PartMgrAcquireUsage(Usage);
    Usage->Started = Started;
    PartMgrReleaseUsage(Usage);
}

static
ULONGLONG
PartMgrUsageCount(
    _In_ PPARTMGR_USAGE Usage)
{
    ASSERT(KeReadStateEvent(&Usage->Event) == 0);
    ASSERT(Usage->Paging >= 0);
    ASSERT(Usage->Hibernation >= 0);
    ASSERT(Usage->Dump >= 0);
    return (ULONGLONG)Usage->Paging + Usage->Hibernation + Usage->Dump;
}

BOOLEAN
PartMgrInUse(
    _Inout_ PPARTMGR_USAGE Usage)
{
    BOOLEAN InUse;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    PartMgrAcquireUsage(Usage);
    InUse = PartMgrUsageCount(Usage) != 0;
    PartMgrReleaseUsage(Usage);
    return InUse;
}

static
NTSTATUS
PartMgrSendUsage(
    _In_ PFDO_EXTENSION Extension,
    _Inout_ PIRP Irp)
{
    PDEVICE_OBJECT Top;
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK Result;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Request;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeAreApcsDisabled());
    ASSERT(KeReadStateEvent(&Extension->Usage.Event) == 0);
    if (Extension->IsFDO)
    {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        if (!IoForwardIrpSynchronously(Extension->LowerDevice, Irp))
            return STATUS_UNSUCCESSFUL;
        return Irp->IoStatus.Status;
    }

    Top = IoGetAttachedDeviceReference(Extension->LowerDevice);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Request = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &Result);
    if (!Request)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Request->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Request);
    Stack->MinorFunction = IRP_MN_DEVICE_USAGE_NOTIFICATION;
    Stack->Parameters.UsageNotification = IoGetCurrentIrpStackLocation(Irp)->Parameters.UsageNotification;
    Status = IoCallDriver(Top, Request);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Result.Status;
    }
    ObDereferenceObject(Top);
    return Status;
}

NTSTATUS
PartMgrNotifyUsage(
    _In_ PDEVICE_OBJECT Device,
    _Inout_ PIRP Irp)
{
    PFDO_EXTENSION Extension = Device->DeviceExtension;
    PPARTMGR_USAGE Usage = &Extension->Usage;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN Add = Stack->Parameters.UsageNotification.InPath;
    PLONG Count;
    BOOLEAN Restore;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Stack->MinorFunction == IRP_MN_DEVICE_USAGE_NOTIFICATION);
    switch (Stack->Parameters.UsageNotification.Type)
    {
        case DeviceUsageTypePaging:
            Count = &Usage->Paging;
            break;
        case DeviceUsageTypeHibernation:
            Count = &Usage->Hibernation;
            break;
        case DeviceUsageTypeDumpFile:
            Count = &Usage->Dump;
            break;
        default:
            Count = NULL;
            break;
    }

    /* A partition holds its own event across the parent request, never the disk's event. */
    PartMgrAcquireUsage(Usage);
    if (ReadAcquire(&Extension->Removed))
        Status = STATUS_DEVICE_REMOVED;
    else if (!Count)
        Status = PartMgrSendUsage(Extension, Irp);
    else if (Add && !Usage->Started)
        Status = STATUS_DEVICE_NOT_READY;
    else if (Add && *Count == MAXLONG)
        Status = STATUS_INTEGER_OVERFLOW;
    else if (!Add && !*Count)
        Status = STATUS_INVALID_DEVICE_STATE;
    else
    {
        Restore = !Add && PartMgrUsageCount(Usage) == 1 && Usage->Pageable &&
                  !(ReadULongAcquire(&Device->Flags) & DO_POWER_INRUSH);
        if (Restore)
            InterlockedOr((PLONG)&Device->Flags, DO_POWER_PAGABLE);

        Status = PartMgrSendUsage(Extension, Irp);
        if (NT_SUCCESS(Status))
        {
            IoAdjustPagingPathCount(Count, Add);
            ASSERT(*Count >= 0);
            if (Add)
                InterlockedAnd((PLONG)&Device->Flags, ~DO_POWER_PAGABLE);
        }
        else if (Restore)
        {
            InterlockedAnd((PLONG)&Device->Flags, ~DO_POWER_PAGABLE);
        }
    }

    PartMgrReleaseUsage(Usage);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
