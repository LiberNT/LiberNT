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

/* FUNCTIONS ******************************************************************/

static
NTSTATUS
AtaReqStatusFromSrb(
    _In_ UCHAR SrbStatus)
{
    switch (SRB_STATUS(SrbStatus))
    {
        case SRB_STATUS_SUCCESS:
            return STATUS_SUCCESS;

        case SRB_STATUS_INVALID_REQUEST:
            return STATUS_INVALID_DEVICE_REQUEST;

        case SRB_STATUS_NO_DEVICE:
            return STATUS_DEVICE_DOES_NOT_EXIST;

        case SRB_STATUS_SELECTION_TIMEOUT:
            return STATUS_DEVICE_NOT_CONNECTED;

        case SRB_STATUS_TIMEOUT:
            return STATUS_IO_TIMEOUT;

        case SRB_STATUS_DATA_OVERRUN:
            return STATUS_BUFFER_OVERFLOW;

        case SRB_STATUS_ABORTED:
            return STATUS_CANCELLED;

        case SRB_STATUS_INSUFFICIENT_RESOURCES:
            return STATUS_INSUFFICIENT_RESOURCES;

        default:
            return STATUS_IO_DEVICE_ERROR;
    }
}

static
VOID
AtaReqReleaseResources(
    _In_ PATAPORT_PORT_DATA PortData,
    _In_ PATA_DEVICE_REQUEST Request)
{
    PDMA_ADAPTER DmaAdapter = PortData->DmaAdapter;

    if (Request->Flags & REQUEST_FLAG_HAS_SG_LIST)
    {
        DmaAdapter->DmaOperations->PutScatterGatherList(DmaAdapter,
                                                        Request->SgList,
                                                        !!(Request->Flags & REQUEST_FLAG_DATA_OUT));
    }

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

    if (AtaDevQueueSrb(Device, Srb) == STATUS_PENDING)
        return TRUE;

    Request->SrbStatus = Srb->SrbStatus;
    return FALSE;
}

VOID
AtaReqCompleteRequest(
    _In_ PATA_DEVICE_REQUEST Request)
{
    PATAPORT_IO_CONTEXT Device = (PATAPORT_IO_CONTEXT)Request->Device;
    PATAPORT_PORT_DATA PortData = Device->PortData;
    PATA_DEVICE_REQUEST Waiting = NULL, Next;
    PSCSI_REQUEST_BLOCK Srb = Request->Srb, Quiesce;
    ATA_COMPLETION_ACTION Action = COMPLETE_IRP;
    PIRP Irp = Request->Irp;
    ULONG_PTR Information;
    NTSTATUS Status;
    UCHAR SrbStatus;
    BOOLEAN HasSlot, HasRun;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Request->Flags & REQUEST_FLAG_INTERNAL)
    {
        Request->Complete(Request);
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
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = Information;
        IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    }

    if (Quiesce)
        AtaDevCompleteQuiesce(Quiesce);
}

VOID
AtaReqStartCompletionDpc(
    _In_ PATA_DEVICE_REQUEST Request)
{
    ASSERT_REQUEST(Request);

    InterlockedPushEntrySList(&AtapCompletionQueueList, &Request->CompletionEntry);
    KeInsertQueueDpc(&AtapCompletionDpc, NULL, NULL);
}

VOID
NTAPI
AtaReqCompletionDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PATA_DEVICE_REQUEST Request;
    PSLIST_ENTRY Entry, Next;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    for (Entry = ExInterlockedFlushSList(&AtapCompletionQueueList); Entry != NULL; Entry = Next)
    {
        Next = Entry->Next;

        Request = CONTAINING_RECORD(Entry, ATA_DEVICE_REQUEST, CompletionEntry);
        ASSERT_REQUEST(Request);

        AtaReqCompleteRequest(Request);
    }
}

UCHAR
AtaReqSetFixedSenseData(
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ SCSI_SENSE_CODE SenseCode)
{
    SENSE_DATA SenseData = { 0 };

    if (Srb->SenseInfoBuffer == NULL || Srb->SenseInfoBufferLength == 0)
        return SenseCode.SrbStatus;

    /* TODO: sense data in descriptor format, for a device whose D_SENSE bit is set */
    SenseData.ErrorCode = SCSI_SENSE_ERRORCODE_FIXED_CURRENT;
    SenseData.SenseKey = SenseCode.SenseKey;
    SenseData.AdditionalSenseCode = SenseCode.AdditionalSenseCode;
    SenseData.AdditionalSenseCodeQualifier = SenseCode.AdditionalSenseCodeQualifier;
    SenseData.AdditionalSenseLength =
        sizeof(SenseData) - RTL_SIZEOF_THROUGH_FIELD(SENSE_DATA, AdditionalSenseLength);

    RtlCopyMemory(Srb->SenseInfoBuffer, &SenseData, min(Srb->SenseInfoBufferLength, sizeof(SenseData)));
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
