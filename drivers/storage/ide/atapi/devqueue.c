/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The queue of a device: waiting, cancellation, freezing, and the wait for commands under way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

static DRIVER_CANCEL AtaDevCancelIrp;

/* FUNCTIONS ******************************************************************/

static
PSCSI_REQUEST_BLOCK
AtaDevSrbFromIrp(
    _In_ PIRP Irp)
{
    PSCSI_REQUEST_BLOCK Srb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb;

    ASSERT(Srb && Srb->OriginalRequest == Irp);
    return Srb;
}

/* Every request holds the device until it is completed, so that no removal frees the device before */
VOID
AtaDevCompleteIrp(
    _In_ PATAPORT_IO_CONTEXT Device,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ CCHAR PriorityBoost)
{
    PATAPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(Device, ATAPORT_DEVICE_EXTENSION, Device);

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, PriorityBoost);

    IoReleaseRemoveLock(&DevExt->Common.RemoveLock, Irp);
}

static
VOID
AtaDevAbortIrp(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PIRP Irp)
{
    PSCSI_REQUEST_BLOCK Srb = AtaDevSrbFromIrp(Irp);

    Srb->SrbStatus = SRB_STATUS_ABORTED;
    Srb->InternalStatus = STATUS_CANCELLED;

    Irp->IoStatus.Information = 0;
    AtaDevCompleteIrp(Device, Irp, STATUS_CANCELLED, IO_NO_INCREMENT);
}

static
VOID
NTAPI
AtaDevCancelIrp(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ _IRQL_uses_cancel_ PIRP Irp)
{
    PREQUEST_QUEUE_ENTRY QueueEntry = QUEUE_ENTRY_FROM_IRP(Irp);
    PATAPORT_IO_CONTEXT Device = QueueEntry->Context;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);
    if (!IsListEmpty(&QueueEntry->ListEntry))
        RemoveEntryList(&QueueEntry->ListEntry);
    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    AtaDevAbortIrp(Device, Irp);
}

_Requires_lock_held_(Device->QueueLock)
static
VOID
AtaDevRequestPower(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    PATAPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(Device, ATAPORT_DEVICE_EXTENSION, Device);
    POWER_STATE PowerState;

    if (!(Device->QueueFlags & QUEUE_FLAG_FROZEN_POWER) ||
        DevExt->Common.DevicePowerState == PowerDeviceD0 ||
        DevExt->Common.SystemPowerState != PowerSystemWorking)
    {
        return;
    }

    PowerState.DeviceState = PowerDeviceD0;
    (VOID)PoRequestPowerIrp(DevExt->Common.Self, IRP_MN_SET_POWER, PowerState, NULL, NULL, NULL);
}

_Requires_lock_held_(Device->QueueLock)
static
BOOLEAN
AtaDevClaimEntry(
    _In_ PREQUEST_QUEUE_ENTRY QueueEntry)
{
    RemoveEntryList(&QueueEntry->ListEntry);
    InitializeListHead(&QueueEntry->ListEntry);

    return IoSetCancelRoutine(IRP_FROM_QUEUE_ENTRY(QueueEntry), NULL) != NULL;
}

_Requires_lock_held_(Device->QueueLock)
static
BOOLEAN
AtaDevMayStart(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    ULONG Frozen = Device->QueueFlags & QUEUE_FLAGS_FROZEN;

    if (Srb->SrbFlags & SRB_FLAGS_BYPASS_FROZEN_QUEUE)
        Frozen &= ~QUEUE_FLAG_FROZEN_QUEUE_FREEZE;

    if (Srb->SrbFlags & SRB_FLAGS_BYPASS_LOCKED_QUEUE)
        Frozen &= ~QUEUE_FLAG_FROZEN_QUEUE_LOCK;

    return Frozen == 0 && Device->FreeRequestsBitmap != 0;
}

static
UCHAR
AtaDevTranslateSrb(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    switch (Srb->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
            return AtaReqExecuteScsi(DevExt, Request, Srb);

        case SRB_FUNCTION_IO_CONTROL:
            return AtaReqSmartIoControl(DevExt, Request, Srb);

        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_SHUTDOWN:
            return SRB_STATUS_SUCCESS;

        default:
            return SRB_STATUS_INVALID_REQUEST;
    }
}

_Requires_lock_held_(Device->QueueLock)
static
PATA_DEVICE_REQUEST
AtaDevStartSrb(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PATA_DEVICE_REQUEST Request;
    ULONG Index;
    UCHAR SrbStatus;

    NT_VERIFY(_BitScanForward(&Index, Device->FreeRequestsBitmap));

    Request = &Device->Requests[Index];
    ASSERT_REQUEST(Request);

    Request->Tag = 1UL << Index;
    Device->FreeRequestsBitmap &= ~Request->Tag;

    Request->Srb = Srb;
    Request->Irp = Srb->OriginalRequest;
    Request->Mdl = Request->Irp->MdlAddress;
    Request->DataBuffer = Srb->DataBuffer;
    Request->DataTransferLength = Srb->DataTransferLength;
    Request->TimeOut = Srb->TimeOutValue;
    Request->Complete = NULL;
    Request->Flags = 0;
    Request->State = 0;

    SrbStatus = AtaDevTranslateSrb(CONTAINING_RECORD(Device, ATAPORT_DEVICE_EXTENSION, Device), Request, Srb);

    if (SrbStatus != SRB_STATUS_PENDING)
    {
        Request->SrbStatus = SrbStatus;
        Request->InternalState = REQUEST_STATE_NOT_STARTED;
        AtaReqStartCompletionDpc(Request);
        return NULL;
    }

    Request->Flags |= Srb->SrbFlags & REQUEST_FLAG_NO_KEEP_AWAKE;

    return AtaPortGetSlot(Request) ? Request : NULL;
}

_Requires_lock_held_(Device->QueueLock)
NTSTATUS
AtaDevQueueSrb(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PIRP Irp = Srb->OriginalRequest;
    PREQUEST_QUEUE_ENTRY QueueEntry = QUEUE_ENTRY_FROM_IRP(Irp);
    PLIST_ENTRY Entry;

    if (Device->QueueFlags & QUEUE_FLAG_FROZEN_REMOVED)
    {
        Srb->SrbStatus = SRB_STATUS_NO_DEVICE;
        return STATUS_NO_SUCH_DEVICE;
    }

    QueueEntry->Context = Device;
    QueueEntry->SortKey = Srb->QueueSortKey;

    for (Entry = Device->DeviceQueueList.Flink; Entry != &Device->DeviceQueueList; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, REQUEST_QUEUE_ENTRY, ListEntry)->SortKey > QueueEntry->SortKey)
            break;
    }
    InsertTailList(Entry, &QueueEntry->ListEntry);

    (VOID)IoSetCancelRoutine(Irp, AtaDevCancelIrp);

    if (Irp->Cancel && AtaDevClaimEntry(QueueEntry))
    {
        Srb->SrbStatus = SRB_STATUS_ABORTED;
        Srb->InternalStatus = STATUS_CANCELLED;
        return STATUS_CANCELLED;
    }

    AtaDevRequestPower(Device);

    return STATUS_PENDING;
}

_Requires_lock_held_(Device->QueueLock)
PATA_DEVICE_REQUEST
AtaDevStartNext(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    PREQUEST_QUEUE_ENTRY QueueEntry;
    PATA_DEVICE_REQUEST Request;
    PSCSI_REQUEST_BLOCK Srb;
    PLIST_ENTRY Entry, Next;

    if (Device->FreeRequestsBitmap == 0 || (Device->QueueFlags & QUEUE_FLAGS_FROZEN_NOT_BYPASS))
        return NULL;

    for (Entry = Device->DeviceQueueList.Flink; Entry != &Device->DeviceQueueList; Entry = Next)
    {
        Next = Entry->Flink;

        QueueEntry = CONTAINING_RECORD(Entry, REQUEST_QUEUE_ENTRY, ListEntry);
        Srb = AtaDevSrbFromIrp(IRP_FROM_QUEUE_ENTRY(QueueEntry));

        if (!AtaDevMayStart(Device, Srb) || !AtaDevClaimEntry(QueueEntry))
            continue;

        /* A request that ends at once needs no slot, and one without a slot freezes the queue */
        Request = AtaDevStartSrb(Device, Srb);
        if (Request)
            return Request;
    }

    return NULL;
}

NTSTATUS
AtaDevSubmitSrb(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PATA_DEVICE_REQUEST Request = NULL;
    NTSTATUS Status = STATUS_PENDING;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    if (AtaDevMayStart(Device, Srb))
        Request = AtaDevStartSrb(Device, Srb);
    else
        Status = AtaDevQueueSrb(Device, Srb);

    KeReleaseSpinLockFromDpcLevel(&Device->QueueLock);

    if (Request)
        AtaReqStartOnChannel(Request);

    KeLowerIrql(OldIrql);

    return Status;
}

/* Returns the quiesce requests that waited, linked by NextSrb */
_Requires_lock_held_(Device->QueueLock)
PSCSI_REQUEST_BLOCK
AtaDevReportStopped(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    PSCSI_REQUEST_BLOCK Srb;

    if (!(Device->QueueFlags & QUEUE_FLAG_SIGNAL_STOP) || Device->FreeRequestsBitmap != Device->MaxRequestsBitmap)
        return NULL;

    _InterlockedAnd(&Device->QueueFlags, ~QUEUE_FLAG_SIGNAL_STOP);

    Srb = Device->QuiescenceSrb;
    Device->QuiescenceSrb = NULL;

    KeSetEvent(&Device->QueueStoppedEvent, IO_NO_INCREMENT, FALSE);

    return Srb;
}

VOID
AtaDevCompleteQuiesce(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PSCSI_REQUEST_BLOCK Next;

    for (; Srb != NULL; Srb = Next)
    {
        Next = Srb->NextSrb;
        Srb->NextSrb = NULL;
        Srb->SrbStatus = SRB_STATUS_SUCCESS;

        AtaDevCompleteIrp(Device, Srb->OriginalRequest, STATUS_SUCCESS, IO_DISK_INCREMENT);
    }
}

static
VOID
AtaDevEndWaitingRequest(
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ UCHAR SrbStatus)
{
    KIRQL OldIrql;

    Request->SrbStatus = SrbStatus;
    Request->InternalState = REQUEST_STATE_NOT_STARTED;
    Request->DataTransferLength = 0;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    AtaReqCompleteRequest(Request);
    KeLowerIrql(OldIrql);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaReqFreezeQueue(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ULONG ReasonFlags)
{
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);
    _InterlockedOr(&Device->QueueFlags, ReasonFlags);
    KeReleaseSpinLock(&Device->QueueLock, OldIrql);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaReqThawQueue(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ULONG ReasonFlags)
{
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;
    PATA_DEVICE_REQUEST Waiting, Request;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    if (Device->FreeRequestsBitmap != Device->MaxRequestsBitmap)
        AtaDevRequestPower(Device);

    Waiting = AtaPortStartWaiting(Device->PortData);

    _InterlockedAnd(&Device->QueueFlags, ~ReasonFlags);
    Request = AtaDevStartNext(Device);

    KeReleaseSpinLockFromDpcLevel(&Device->QueueLock);

    if (Waiting)
        AtaReqStartOnChannel(Waiting);

    /* The device gets as many commands as it takes: after this only the end of a command starts another one */
    while (Request)
    {
        AtaReqStartOnChannel(Request);

        KeAcquireSpinLockAtDpcLevel(&Device->QueueLock);
        Request = AtaDevStartNext(Device);
        KeReleaseSpinLockFromDpcLevel(&Device->QueueLock);
    }

    KeLowerIrql(OldIrql);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaReqWaitForOutstandingIoToComplete(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PATA_DEVICE_REQUEST Request;
    PSCSI_REQUEST_BLOCK Quiesce;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    ASSERT(Device->QueueFlags & QUEUE_FLAGS_FROZEN);

    KeClearEvent(&Device->QueueStoppedEvent);
    if (Srb)
    {
        Srb->NextSrb = Device->QuiescenceSrb;
        Device->QuiescenceSrb = Srb;
    }

    _InterlockedOr(&Device->QueueFlags, QUEUE_FLAG_SIGNAL_STOP);

    Request = AtaPortTakeBack(Device);
    Quiesce = AtaDevReportStopped(Device);

    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    if (Request)
        AtaDevEndWaitingRequest(Request, SRB_STATUS_BUSY);
    if (Quiesce)
        AtaDevCompleteQuiesce(Device, Quiesce);

    if (!Srb)
        KeWaitForSingleObject(&Device->QueueStoppedEvent, Executive, KernelMode, FALSE, NULL);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaReqFlushDeviceQueue(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    PATA_DEVICE_REQUEST Request;
    PREQUEST_QUEUE_ENTRY QueueEntry;
    PLIST_ENTRY Entry, Next;
    LIST_ENTRY Flushed;
    KIRQL OldIrql;

    InitializeListHead(&Flushed);

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    for (Entry = Device->DeviceQueueList.Flink; Entry != &Device->DeviceQueueList; Entry = Next)
    {
        Next = Entry->Flink;

        QueueEntry = CONTAINING_RECORD(Entry, REQUEST_QUEUE_ENTRY, ListEntry);
        if (AtaDevClaimEntry(QueueEntry))
            InsertTailList(&Flushed, &QueueEntry->ListEntry);
    }

    Request = AtaPortTakeBack(Device);

    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    while (!IsListEmpty(&Flushed))
    {
        QueueEntry = CONTAINING_RECORD(RemoveHeadList(&Flushed), REQUEST_QUEUE_ENTRY, ListEntry);
        AtaDevAbortIrp(Device, IRP_FROM_QUEUE_ENTRY(QueueEntry));
    }

    if (Request)
        AtaDevEndWaitingRequest(Request, SRB_STATUS_ABORTED);
}
