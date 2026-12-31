/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of a request: what it held is given back, others start, and the caller gets the result
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

/* GLOBALS ********************************************************************/

SLIST_HEADER AtapCompletionQueueList;
KDPC AtapCompletionDpc;

static const struct
{
    UCHAR SrbStatus;
    NTSTATUS Status;
} AtaReqStatusTable[] =
{
    { SRB_STATUS_SUCCESS,                STATUS_SUCCESS },
    { SRB_STATUS_ABORTED,                STATUS_CANCELLED },
    { SRB_STATUS_DATA_OVERRUN,           STATUS_BUFFER_OVERFLOW },
    { SRB_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES },
    { SRB_STATUS_INVALID_REQUEST,        STATUS_INVALID_DEVICE_REQUEST },
    { SRB_STATUS_NO_DEVICE,              STATUS_DEVICE_DOES_NOT_EXIST },
    { SRB_STATUS_SELECTION_TIMEOUT,      STATUS_DEVICE_NOT_CONNECTED },
    { SRB_STATUS_TIMEOUT,                STATUS_IO_TIMEOUT },
};

/* FUNCTIONS ******************************************************************/

static
NTSTATUS
AtaReqStatusFromSrb(
    _In_ UCHAR SrbStatus)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(AtaReqStatusTable); i++)
    {
        if (AtaReqStatusTable[i].SrbStatus == SRB_STATUS(SrbStatus))
            return AtaReqStatusTable[i].Status;
    }

    return STATUS_IO_DEVICE_ERROR;
}

static
VOID
AtaReqReleaseResources(
    _In_ PATAPORT_PORT_DATA PortData,
    _Inout_ PATA_DEVICE_REQUEST Request)
{
    PDMA_ADAPTER Adapter = PortData->DmaAdapter;
    BOOLEAN WriteToDevice = (Request->Flags & REQUEST_FLAG_DATA_OUT) != 0;

    if (Request->Flags & REQUEST_FLAG_HAS_SG_LIST)
        Adapter->DmaOperations->PutScatterGatherList(Adapter, Request->SgList, WriteToDevice);

    if (Request->Flags & REQUEST_FLAG_HAS_RESERVED_MAPPING)
    {
        MmUnmapReservedMapping(PortData->ReservedVaSpace, ATAPORT_TAG, Request->Mdl);
        _InterlockedExchange(&PortData->ReservedMappingLock, 0);
    }

    if (Request->Flags & REQUEST_FLAG_HAS_MDL)
        IoFreeMdl(Request->Mdl);

    Request->SgList = NULL;
    Request->Mdl = NULL;
    Request->Flags &= ~(REQUEST_FLAG_HAS_SG_LIST | REQUEST_FLAG_HAS_RESERVED_MAPPING | REQUEST_FLAG_HAS_MDL);
}

_Requires_lock_held_(Device->QueueLock)
static
BOOLEAN
AtaReqRetry(
    _In_ PATAPORT_IO_CONTEXT Device,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PSCSI_REQUEST_BLOCK Srb = Request->Srb;

    if (SRB_STATUS(Request->SrbStatus) == SRB_STATUS_INSUFFICIENT_RESOURCES)
    {
        if (SRB_GET_FLAGS(Srb) & SRB_FLAG_LOW_MEM_RETRY)
            return FALSE;

        SRB_SET_FLAGS(Srb, SRB_FLAG_LOW_MEM_RETRY);
    }

    if (AtaDevEnqueue(Device, Srb))
        return TRUE;

    Request->SrbStatus = Srb->SrbStatus;
    return FALSE;
}

VOID
AtaReqCompleteRequest(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_PORT_DATA PortData = AtaReqPort(Request);
    PATAPORT_IO_CONTEXT Device = AtaReqDevice(Request);
    PATA_DEVICE_REQUEST Waiting = NULL, Next;
    PSCSI_REQUEST_BLOCK Srb = Request->Srb, Quiesce;
    ATA_COMPLETION_ACTION Action = COMPLETE_IRP;
    PIRP Irp = Request->Irp;
    ULONG_PTR Information;
    NTSTATUS Status;
    UCHAR SrbStatus;
    BOOLEAN HasSlot, HasRun;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    /* The port thread waits for this command, and it owns the request and the slot */
    if (Request->Flags & REQUEST_FLAG_INTERNAL)
    {
        KeSetEvent(&PortData->Worker.CompletionEvent, IO_NO_INCREMENT, FALSE);
        return;
    }

    HasSlot = Request->InternalState != REQUEST_STATE_NOT_STARTED;
    HasRun = HasSlot && Request->InternalState != REQUEST_STATE_REQUEUE;

    if (HasSlot && (PortData->PortFlags & PORT_FLAG_IS_SIMPLEX))
        IoFreeController(PortData->HwSyncObject);

    AtaReqReleaseResources(PortData, Request);

    KeAcquireSpinLockAtDpcLevel(&Device->QueueLock);

    if (HasRun && Request->Complete)
        Action = Request->Complete(Request);

    ASSERT(!(Device->FreeRequestsBitmap & Request->Tag));
    Device->FreeRequestsBitmap |= Request->Tag;

    if (HasSlot)
        Waiting = AtaPortReleaseSlot(Request);

    Information = Request->DataTransferLength;
    if (!HasRun &&
        (SRB_STATUS(Request->SrbStatus) == SRB_STATUS_BUSY ||
         SRB_STATUS(Request->SrbStatus) == SRB_STATUS_INSUFFICIENT_RESOURCES))
    {
        Information = 0;
        if (AtaReqRetry(Device, Request))
            Action = COMPLETE_NO_IRP;
    }

    SrbStatus = Request->SrbStatus;
    if (Request->InternalState == REQUEST_STATE_FREEZE_QUEUE && !(Srb->SrbFlags & SRB_FLAGS_NO_QUEUE_FREEZE))
    {
        _InterlockedOr(&Device->QueueFlags, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);
        SrbStatus |= SRB_STATUS_QUEUE_FROZEN;
    }

    Next = AtaDevStartNext(Device);
    Quiesce = AtaDevReportStopped(Device);

    KeReleaseSpinLockFromDpcLevel(&Device->QueueLock);

    if (Waiting)
        AtaReqStartOnChannel(Waiting);
    if (Next)
        AtaReqStartOnChannel(Next);

    if (Action == COMPLETE_IRP)
    {
        Status = AtaReqStatusFromSrb(SrbStatus);
        if (SRB_STATUS(SrbStatus) == SRB_STATUS_INSUFFICIENT_RESOURCES)
        {
            SrbStatus = SRB_STATUS_INTERNAL_ERROR;
            Srb->InternalStatus = Status;
        }

        Srb->SrbStatus = SrbStatus;
        Irp->IoStatus.Information = Information;
        AtaDevCompleteIrp(Device, Irp, Status, IO_DISK_INCREMENT);
    }

    if (Quiesce)
        AtaDevCompleteQuiesce(Device, Quiesce);
}

/* The DPC serves the requests of all channels */
VOID
AtaReqQueueCompletion(
    _In_ PATA_DEVICE_REQUEST Request)
{
    InterlockedPushEntrySList(&AtapCompletionQueueList, &Request->CompletionEntry);
    KeInsertQueueDpc(&AtapCompletionDpc, NULL, NULL);
}

_Use_decl_annotations_
VOID
NTAPI
AtaReqCompletionDpc(
    PKDPC Dpc,
    PVOID Context,
    PVOID Argument1,
    PVOID Argument2)
{
    PATA_DEVICE_REQUEST Request;
    PSLIST_ENTRY Entry, Next;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);

    for (Entry = ExInterlockedFlushSList(&AtapCompletionQueueList); Entry != NULL; Entry = Next)
    {
        /* The request is gone after its completion */
        Next = Entry->Next;

        Request = CONTAINING_RECORD(Entry, ATA_DEVICE_REQUEST, CompletionEntry);
        ASSERT_REQUEST(Request);

        AtaReqCompleteRequest(Request);
    }
}

/* SENSE DATA *****************************************************************/

/* TODO: sense data in descriptor format, for a device whose D_SENSE bit is set */
UCHAR
AtaReqSetFixedSenseData(
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ SCSI_SENSE_CODE SenseCode)
{
    const SENSE_DATA Sense =
    {
        .ErrorCode = SCSI_SENSE_ERRORCODE_FIXED_CURRENT,
        .SenseKey = SenseCode.SenseKey,
        /* Counts what follows it */
        .AdditionalSenseLength = sizeof(Sense) - FIELD_OFFSET(SENSE_DATA, CommandSpecificInformation),
        .AdditionalSenseCode = SenseCode.AdditionalSenseCode,
        .AdditionalSenseCodeQualifier = SenseCode.AdditionalSenseCodeQualifier,
    };

    if (Srb->SenseInfoBuffer == NULL || Srb->SenseInfoBufferLength == 0)
        return SenseCode.SrbStatus;

    RtlCopyMemory(Srb->SenseInfoBuffer, &Sense, min(Srb->SenseInfoBufferLength, sizeof(Sense)));
    Srb->ScsiStatus = SCSISTAT_CHECK_CONDITION;

    return SenseCode.SrbStatus | SRB_STATUS_AUTOSENSE_VALID;
}

VOID
AtaReqSetLbaInformation(
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ ULONG64 Lba)
{
    PSENSE_DATA SenseData = Srb->SenseInfoBuffer;
    ULONG BigEndianLba;

    if (SenseData == NULL || !RTL_CONTAINS_FIELD(SenseData, Srb->SenseInfoBufferLength, Information))
        return;

    SenseData->Valid = Lba <= MAXULONG;
    if (!SenseData->Valid)
        return;

    BigEndianLba = RtlUlongByteSwap((ULONG)Lba);
    RtlCopyMemory(SenseData->Information, &BigEndianLba, sizeof(BigEndianLba));
}
