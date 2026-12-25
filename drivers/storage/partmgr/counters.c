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
