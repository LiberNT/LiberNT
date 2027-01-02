/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The queue of a device: waiting, cancellation, freezing, and the wait for commands under way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "atairp.h"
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

VOID
AtaDevCompleteIrp(
    _In_ PATAPORT_IO_CONTEXT Device,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ CCHAR PriorityBoost)
{
    PATAPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(Device, ATAPORT_DEVICE_EXTENSION, Device);

    AtaIrpEnd(&DevExt->Common, Irp, Status, PriorityBoost);
}

static
VOID
AtaDevSetAborted(
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    Srb->SrbStatus = SRB_STATUS_ABORTED;
    Srb->InternalStatus = STATUS_CANCELLED;
}

static
VOID
AtaDevAbortIrp(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PIRP Irp)
{
    AtaDevSetAborted(AtaDevSrbFromIrp(Irp));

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
VOID
AtaDevInitRequest(
    _Inout_ PATA_DEVICE_REQUEST Request,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PIRP Irp = Srb->OriginalRequest;

    Request->Irp = Irp;
    Request->Srb = Srb;

    /* The translation says how the request runs, and what has to be done at its end */
    Request->State = 0;
    Request->Flags = 0;
    Request->Complete = NULL;

    Request->Mdl = Irp->MdlAddress;
    Request->DataBuffer = Srb->DataBuffer;
    Request->DataTransferLength = Srb->DataTransferLength;
    Request->TimeOut = Srb->TimeOutValue;
}

/* Returns SRB_STATUS_PENDING for a request that needs a command. All others end here */
static
UCHAR
AtaDevTranslate(
    _Inout_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_DEVICE_EXTENSION DevExt = CONTAINING_RECORD(AtaReqDevice(Request), ATAPORT_DEVICE_EXTENSION, Device);

    switch (Request->Srb->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
            return AtaReqExecuteScsi(DevExt, Request, Request->Srb);

        case SRB_FUNCTION_IO_CONTROL:
            return AtaReqSmartIoControl(DevExt, Request, Request->Srb);

        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_SHUTDOWN:
            return SRB_STATUS_SUCCESS;

        default:
            return SRB_STATUS_INVALID_REQUEST;
    }
}

/* Returns the request when it has a slot. Without one it waits for the port, and the end of a command starts it */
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

    AtaDevInitRequest(Request, Srb);

    SrbStatus = AtaDevTranslate(Request);
    if (SrbStatus != SRB_STATUS_PENDING)
    {
        AtaReqEnd(Request, SrbStatus, REQUEST_STATE_NOT_STARTED);
        return NULL;
    }

    Request->Flags |= Srb->SrbFlags & REQUEST_FLAG_NO_KEEP_AWAKE;

    return AtaPortGetSlot(Request) ? Request : NULL;
}

/* Returns FALSE when the request ends instead, because the device is gone or the caller has cancelled it */
_Requires_lock_held_(Device->QueueLock)
BOOLEAN
AtaDevEnqueue(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PREQUEST_QUEUE_ENTRY QueueEntry = QUEUE_ENTRY_FROM_IRP(Srb->OriginalRequest);
    PIRP Irp = IRP_FROM_QUEUE_ENTRY(QueueEntry);
    PLIST_ENTRY Entry;

    if (Device->QueueFlags & QUEUE_FLAG_FROZEN_REMOVED)
    {
        Srb->SrbStatus = SRB_STATUS_NO_DEVICE;
        return FALSE;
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
        AtaDevSetAborted(Srb);
        return FALSE;
    }

    AtaDevRequestPower(Device);

    return TRUE;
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
    else if (!AtaDevEnqueue(Device, Srb))
        Status = Srb->SrbStatus == SRB_STATUS_ABORTED ? STATUS_CANCELLED : STATUS_NO_SUCH_DEVICE;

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

/* The request had no slot, so the drive has never seen it */
static
VOID
AtaDevEndWaiting(
    _In_ PATA_DEVICE_REQUEST Request,
    _In_ UCHAR SrbStatus)
{
    KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

    Request->DataTransferLength = 0;
    Request->InternalState = REQUEST_STATE_NOT_STARTED;
    Request->SrbStatus = SrbStatus;
    AtaReqCompleteRequest(Request);

    KeLowerIrql(OldIrql);
}

/* FREEZE AND THAW ************************************************************/

/* Every reason freezes the queue for itself, and it works again when none is left */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaReqFreezeQueue(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ ULONG ReasonFlags)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&DevExt->Device.QueueLock, &OldIrql);
    _InterlockedOr(&DevExt->Device.QueueFlags, ReasonFlags);
    KeReleaseSpinLock(&DevExt->Device.QueueLock, OldIrql);
}

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevThaw(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ ULONG Reasons)
{
    PATA_DEVICE_REQUEST Waiting, Next;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    if (Device->FreeRequestsBitmap != Device->MaxRequestsBitmap)
        AtaDevRequestPower(Device);

    Waiting = AtaPortStartWaiting(Device->PortData);

    _InterlockedAnd(&Device->QueueFlags, ~Reasons);
    Next = AtaDevStartNext(Device);

    KeReleaseSpinLockFromDpcLevel(&Device->QueueLock);

    if (Waiting)
        AtaReqStartOnChannel(Waiting);

    /* The device gets as many commands as it takes: after this only the end of a command starts another one */
    while (Next)
    {
        AtaReqStartOnChannel(Next);

        KeAcquireSpinLockAtDpcLevel(&Device->QueueLock);
        Next = AtaDevStartNext(Device);
        KeReleaseSpinLockFromDpcLevel(&Device->QueueLock);
    }

    KeLowerIrql(OldIrql);
}

/* STOP ***********************************************************************/

/* A request without a slot goes back to the queue. The commands at the drive end first, and the last one reports it */
static
VOID
AtaDevStopQueue(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_opt_ PSCSI_REQUEST_BLOCK QuiesceSrb)
{
    PSCSI_REQUEST_BLOCK Stopped;
    PATA_DEVICE_REQUEST Waiting;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    if (QuiesceSrb)
    {
        QuiesceSrb->NextSrb = Device->QuiescenceSrb;
        Device->QuiescenceSrb = QuiesceSrb;
    }

    KeClearEvent(&Device->QueueStoppedEvent);
    _InterlockedOr(&Device->QueueFlags, QUEUE_FLAG_SIGNAL_STOP);

    Waiting = AtaPortTakeBack(Device);
    Stopped = AtaDevReportStopped(Device);

    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    if (Waiting)
        AtaDevEndWaiting(Waiting, SRB_STATUS_BUSY);
    if (Stopped)
        AtaDevCompleteQuiesce(Device, Stopped);
}

/* The request is completed when the device has no command any more */
VOID
AtaDevQuiesce(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    AtaDevStopQueue(Device, Srb);
}

/* Returns when the device has no command any more */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevDrain(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    /* The wait has no end while new commands start */
    ASSERT(Device->QueueFlags & QUEUE_FLAGS_FROZEN);

    AtaDevStopQueue(Device, NULL);
    KeWaitForSingleObject(&Device->QueueStoppedEvent, Executive, KernelMode, FALSE, NULL);
}

/* Cancels all requests that no command stands for yet */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaDevAbortWaiting(
    _In_ PATAPORT_IO_CONTEXT Device)
{
    PREQUEST_QUEUE_ENTRY QueueEntry;
    PATA_DEVICE_REQUEST Waiting;
    PLIST_ENTRY Entry, Next;
    LIST_ENTRY Aborted;
    KIRQL OldIrql;

    InitializeListHead(&Aborted);

    KeAcquireSpinLock(&Device->QueueLock, &OldIrql);

    for (Entry = Device->DeviceQueueList.Flink; Entry != &Device->DeviceQueueList; Entry = Next)
    {
        Next = Entry->Flink;

        QueueEntry = CONTAINING_RECORD(Entry, REQUEST_QUEUE_ENTRY, ListEntry);
        if (AtaDevClaimEntry(QueueEntry))
            InsertTailList(&Aborted, &QueueEntry->ListEntry);
    }

    Waiting = AtaPortTakeBack(Device);

    KeReleaseSpinLock(&Device->QueueLock, OldIrql);

    while (!IsListEmpty(&Aborted))
    {
        QueueEntry = CONTAINING_RECORD(RemoveHeadList(&Aborted), REQUEST_QUEUE_ENTRY, ListEntry);
        AtaDevAbortIrp(Device, IRP_FROM_QUEUE_ENTRY(QueueEntry));
    }

    if (Waiting)
        AtaDevEndWaiting(Waiting, SRB_STATUS_ABORTED);
}
