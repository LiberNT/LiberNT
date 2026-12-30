/*
 * PROJECT:     LiberNT SCSI Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Search for logical units on the buses of an adapter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scsiport.h"

#define NDEBUG
#include <debug.h>

#define INQUIRY_ATTEMPTS 3
#define INQUIRY_TIMEOUT 4

typedef struct _INQUIRY_REQUEST
{
    DECLSPEC_ALIGN(16) UCHAR Data[INQUIRYDATABUFFERSIZE];
    DECLSPEC_ALIGN(16) SENSE_DATA Sense;
    SCSI_REQUEST_BLOCK Srb;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
} INQUIRY_REQUEST, *PINQUIRY_REQUEST;

static
NTSTATUS
SendInquiry(
    _In_ PSCSI_PORT_LUN_EXTENSION Unit,
    _Out_ PINQUIRY_REQUEST Request)
{
    PDEVICE_OBJECT DeviceObject = Unit->Common.DeviceObject;
    PSCSI_REQUEST_BLOCK Srb = &Request->Srb;
    PCDB Cdb = (PCDB)Srb->Cdb;
    PIRP Irp;

    RtlZeroMemory(Request, sizeof(*Request));
    KeInitializeEvent(&Request->Event, NotificationEvent, FALSE);

    Irp = IoBuildDeviceIoControlRequest(IOCTL_SCSI_EXECUTE_IN,
                                        DeviceObject,
                                        NULL,
                                        0,
                                        Request->Data,
                                        sizeof(Request->Data),
                                        TRUE,
                                        &Request->Event,
                                        &Request->IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;

    Srb->Length = sizeof(*Srb);
    Srb->Function = SRB_FUNCTION_EXECUTE_SCSI;
    Srb->OriginalRequest = Irp;
    Srb->PathId = Unit->PathId;
    Srb->TargetId = Unit->TargetId;
    Srb->Lun = Unit->Lun;
    Srb->SrbFlags = SRB_FLAGS_DATA_IN | SRB_FLAGS_DISABLE_SYNCH_TRANSFER;
    Srb->TimeOutValue = INQUIRY_TIMEOUT;
    Srb->DataBuffer = Request->Data;
    Srb->DataTransferLength = sizeof(Request->Data);
    Srb->SenseInfoBuffer = &Request->Sense;
    Srb->SenseInfoBufferLength = sizeof(Request->Sense);

    Srb->CdbLength = sizeof(Cdb->CDB6INQUIRY);
    Cdb->CDB6INQUIRY.OperationCode = SCSIOP_INQUIRY;
    Cdb->CDB6INQUIRY.LogicalUnitNumber = Unit->Lun;
    Cdb->CDB6INQUIRY.AllocationLength = sizeof(Request->Data);

    IoGetNextIrpStackLocation(Irp)->Parameters.Scsi.Srb = Srb;

    if (IoCallDriver(DeviceObject, Irp) == STATUS_PENDING)
        KeWaitForSingleObject(&Request->Event, Executive, KernelMode, FALSE, NULL);

    return STATUS_SUCCESS;
}

static
VOID
ReleaseFrozenQueue(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _In_ PSCSI_PORT_LUN_EXTENSION Unit)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->SpinLock, &OldIrql);
    Unit->Flags &= ~LUNEX_FROZEN_QUEUE;

    /* This releases the lock */
    SpiGetNextRequestFromLun(Adapter, Unit, &OldIrql);
}

static
NTSTATUS
InquireUnit(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _Inout_ PSCSI_PORT_LUN_EXTENSION Unit)
{
    PINQUIRY_REQUEST Request;
    ULONG Attempt, Length;
    UCHAR SrbStatus;
    NTSTATUS Status;

    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), TAG_SCSIPORT);
    if (!Request)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (Attempt = 1; ; Attempt++)
    {
        Status = SendInquiry(Unit, Request);
        if (!NT_SUCCESS(Status))
            break;

        SrbStatus = SRB_STATUS(Request->Srb.SrbStatus);
        if (Request->Srb.SrbStatus & SRB_STATUS_QUEUE_FROZEN)
            ReleaseFrozenQueue(Adapter, Unit);

        if ((SrbStatus == SRB_STATUS_SUCCESS) || (SrbStatus == SRB_STATUS_DATA_OVERRUN))
        {
            Length = sizeof(Request->Data);
            if (SrbStatus == SRB_STATUS_DATA_OVERRUN)
                Length = min(Length, Request->Srb.DataTransferLength);

            RtlCopyMemory(&Unit->InquiryData, Request->Data, Length);
            break;
        }

        /* The target answers, but it has no such unit */
        if ((Request->Srb.SrbStatus & SRB_STATUS_AUTOSENSE_VALID) &&
            (Request->Sense.SenseKey == SCSI_SENSE_ILLEGAL_REQUEST))
        {
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
        }

        if ((Attempt == INQUIRY_ATTEMPTS) ||
            (SrbStatus == SRB_STATUS_NO_DEVICE) ||
            (SrbStatus == SRB_STATUS_SELECTION_TIMEOUT))
        {
            if ((SrbStatus == SRB_STATUS_BAD_FUNCTION) || (SrbStatus == SRB_STATUS_BAD_SRB_BLOCK_LENGTH))
                Status = STATUS_INVALID_DEVICE_REQUEST;
            else
                Status = STATUS_IO_DEVICE_ERROR;
            break;
        }
    }

    ExFreePoolWithTag(Request, TAG_SCSIPORT);
    return Status;
}

/* Miniports and the timer of the port find a unit in the list, so it changes under both locks */
static
BOOLEAN
NTAPI
ListUnit(
    _In_ PVOID Context)
{
    PSCSI_PORT_LUN_EXTENSION Unit = Context;
    PSCSI_PORT_DEVICE_EXTENSION Adapter = Unit->Common.LowerDevice->DeviceExtension;
    PSCSI_BUS_INFO Bus = &Adapter->Buses[Unit->PathId];

    InsertTailList(&Bus->LunsListHead, &Unit->LunEntry);
    Bus->LogicalUnitsCount++;
    Adapter->TotalLUCount++;
    return TRUE;
}

static
BOOLEAN
NTAPI
UnlistUnit(
    _In_ PVOID Context)
{
    PSCSI_PORT_LUN_EXTENSION Unit = Context;
    PSCSI_PORT_DEVICE_EXTENSION Adapter = Unit->Common.LowerDevice->DeviceExtension;

    RemoveEntryList(&Unit->LunEntry);
    Adapter->Buses[Unit->PathId].LogicalUnitsCount--;
    Adapter->TotalLUCount--;
    return TRUE;
}

static
VOID
ChangeUnitList(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _In_ PSCSI_PORT_LUN_EXTENSION Unit,
    _In_ PKSYNCHRONIZE_ROUTINE Change)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->SpinLock, &OldIrql);
    KeSynchronizeExecution(Adapter->Interrupt[0], Change, Unit);
    KeReleaseSpinLock(&Adapter->SpinLock, OldIrql);
}

static
NTSTATUS
ScanUnit(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId,
    _In_ UCHAR Lun)
{
    PSCSI_PORT_LUN_EXTENSION Unit;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    /* TODO: take a unit that no longer answers out of the list, so that the PnP manager removes it */
    Unit = GetLunByPath(Adapter, PathId, TargetId, Lun);
    if (Unit)
        return InquireUnit(Adapter, Unit);

    /* FIXME: the number of units is kept in one byte, further units are left out */
    if (Adapter->TotalLUCount == MAXUCHAR)
        return STATUS_INSUFFICIENT_RESOURCES;

    DeviceObject = PdoCreateLunDevice(Adapter);
    if (!DeviceObject)
        return STATUS_INSUFFICIENT_RESOURCES;

    Unit = DeviceObject->DeviceExtension;
    Unit->PathId = PathId;
    Unit->TargetId = TargetId;
    Unit->Lun = Lun;
    ChangeUnitList(Adapter, Unit, ListUnit);

    Status = InquireUnit(Adapter, Unit);
    if (!NT_SUCCESS(Status) || (Unit->InquiryData.DeviceTypeQualifier == DEVICE_QUALIFIER_NOT_SUPPORTED))
    {
        ChangeUnitList(Adapter, Unit, UnlistUnit);

        /* The timer or the DPC may still hold the unit */
        KeFlushQueuedDpcs();
        IoDeleteDevice(DeviceObject);
        return Status;
    }

    DPRINT1("Found device of type %d at controller %lu bus %d tid %d lun %d, PDO: %p\n",
            Unit->InquiryData.DeviceType, Adapter->PortNumber, PathId, TargetId, Lun, DeviceObject);
    return STATUS_SUCCESS;
}

static
VOID
ScanTarget(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _In_ UCHAR PathId,
    _In_ UCHAR TargetId)
{
    ULONG Units = min(Adapter->MaxLunCount, Adapter->PortConfig->MaximumNumberOfLogicalUnits);
    NTSTATUS Status;
    ULONG Lun;

    for (Lun = 0; Lun < Units; Lun++)
    {
        Status = ScanUnit(Adapter, PathId, TargetId, (UCHAR)Lun);
        if (!NT_SUCCESS(Status) && (Status != STATUS_INVALID_DEVICE_REQUEST))
            break;
    }
}

VOID
FdoScanAdapter(
    _In_ PSCSI_PORT_DEVICE_EXTENSION DeviceExtension)
{
    ULONG PathId, TargetId;

    /* TODO: scan from the last target to the first when the adapter asks for it */
    for (PathId = 0; PathId < DeviceExtension->NumberOfBuses; PathId++)
    {
        for (TargetId = 0; TargetId < DeviceExtension->PortConfig->MaximumNumberOfTargets; TargetId++)
        {
            if (TargetId != DeviceExtension->Buses[PathId].BusIdentifier)
                ScanTarget(DeviceExtension, (UCHAR)PathId, (UCHAR)TargetId);
        }
    }
}
