/*
 * PROJECT:     LiberNT USB Attached SCSI Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Polled crash-time writes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntuas.h"
#include <libernt/drivers/dumpscsi.h>

#define NDEBUG
#include <debug.h>

#define UAS_DUMP_ATTENTION_RETRIES  4
#define UAS_DUMP_STALE_STATUS_LIMIT (UAS_MAX_STREAMS + 1)

C_ASSERT(UAS_COMMAND_IU_SIZE <= PAGE_SIZE && UAS_STATUS_IU_SIZE <= PAGE_SIZE);

static
NTSTATUS
UasDumpSend(
    _In_ PUAS_DUMP Dump,
    _In_ ULONG Length)
{
    NTSTATUS Status;

    Status = Dump->Usb.StartStatusRead(Dump->Usb.Context, UAS_STATUS_IU_SIZE);
    if (!NT_SUCCESS(Status))
        return Status;
    return Dump->Usb.Transfer(Dump->Usb.Context, FALSE, Dump->CommandIu, Length);
}

static
NTSTATUS
UasDumpReadStatus(
    _In_ PUAS_DUMP Dump,
    _Out_ PULONG Length)
{
    NTSTATUS Status;
    ULONG Count;

    *Length = 0;
    for (Count = 0; Count < UAS_DUMP_STALE_STATUS_LIMIT; Count++)
    {
        Status = Dump->Usb.FinishStatusRead(Dump->Usb.Context, Dump->StatusIu, UAS_STATUS_IU_SIZE, Length);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(*Length <= UAS_STATUS_IU_SIZE);
        if (*Length >= UAS_READY_IU_SIZE && ((Dump->StatusIu[2] << 8) | Dump->StatusIu[3]) == Dump->Tag)
            return STATUS_SUCCESS;

        Status = Dump->Usb.StartStatusRead(Dump->Usb.Context, UAS_STATUS_IU_SIZE);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_DEVICE_PROTOCOL_ERROR;
}

static
NTSTATUS
UasDumpTakeSense(
    _In_ PUAS_DUMP Dump,
    _In_ ULONG Length)
{
    PUCHAR Sense = Dump->StatusIu + UAS_SENSE_IU_HEADER;
    ULONG SenseLength;

    Dump->SenseKey = SCSI_SENSE_NO_SENSE;
    Dump->AdditionalSenseCode = 0;
    if (Dump->StatusIu[0] != UAS_IU_SENSE || Length < UAS_SENSE_IU_HEADER)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    if (Dump->StatusIu[6] == UAS_STATUS_GOOD)
        return STATUS_SUCCESS;

    SenseLength = min((ULONG)((Dump->StatusIu[14] << 8) | Dump->StatusIu[15]), Length - UAS_SENSE_IU_HEADER);
    if (Dump->StatusIu[6] != UAS_STATUS_CHECK_CONDITION || SenseLength < 4)
        return STATUS_IO_DEVICE_ERROR;
    switch (Sense[0] & 0x7F)
    {
        case SCSI_SENSE_ERRORCODE_FIXED_CURRENT:
        case SCSI_SENSE_ERRORCODE_FIXED_DEFERRED:
            Dump->SenseKey = Sense[2] & 0x0F;
            if (SenseLength > 12)
                Dump->AdditionalSenseCode = Sense[12];
            break;

        case SCSI_SENSE_ERRORCODE_DESCRIPTOR_CURRENT:
        case SCSI_SENSE_ERRORCODE_DESCRIPTOR_DEFERRED:
            Dump->SenseKey = Sense[1] & 0x0F;
            Dump->AdditionalSenseCode = Sense[2];
            break;
    }
    /* A deferred error belongs to an earlier command, and this one was not carried out */
    if (Dump->SenseKey == SCSI_SENSE_RECOVERED_ERROR && ((Sense[0] & 0x7F) == SCSI_SENSE_ERRORCODE_FIXED_CURRENT ||
                                                         (Sense[0] & 0x7F) == SCSI_SENSE_ERRORCODE_DESCRIPTOR_CURRENT))
        return STATUS_SUCCESS;
    if (Dump->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST && Dump->AdditionalSenseCode == SCSI_ADSENSE_ILLEGAL_BLOCK)
        return STATUS_END_OF_MEDIA;
    if (Dump->SenseKey == SCSI_SENSE_DATA_PROTECT)
        return STATUS_MEDIA_WRITE_PROTECTED;
    return STATUS_IO_DEVICE_ERROR;
}

static
NTSTATUS
UasDumpCommandOnce(
    _In_ PUAS_DUMP Dump,
    _In_ PCDB Cdb,
    _In_ UCHAR CdbLength,
    _In_ PHYSICAL_ADDRESS Buffer,
    _In_ ULONG DataLength,
    _Out_ PBOOLEAN Answered)
{
    NTSTATUS Status, DataStatus = STATUS_SUCCESS;
    ULONG Length;

    ASSERT(CdbLength != 0 && CdbLength <= sizeof(*Cdb));
    ASSERT(DataLength <= Dump->MaximumTransferLength);

    *Answered = FALSE;
    Dump->SenseKey = SCSI_SENSE_NO_SENSE;
    RtlZeroMemory(Dump->CommandIu, sizeof(Dump->CommandIu));
    Dump->CommandIu[0] = UAS_IU_COMMAND;
    Dump->CommandIu[2] = (UCHAR)(Dump->Tag >> 8);
    Dump->CommandIu[3] = (UCHAR)Dump->Tag;
    Dump->CommandIu[9] = Dump->Lun;
    RtlCopyMemory(Dump->CommandIu + 16, Cdb, min(CdbLength, 16));
    Status = UasDumpSend(Dump, UAS_COMMAND_IU_SIZE);
    if (!NT_SUCCESS(Status))
        return Status;

    if (DataLength != 0)
    {
        if (!Dump->Adapter->Streams)
        {
            Status = UasDumpReadStatus(Dump, &Length);
            if (!NT_SUCCESS(Status))
                return Status;
            if (Dump->StatusIu[0] != UAS_IU_WRITE_READY)
            {
                Status = UasDumpTakeSense(Dump, Length);
                *Answered = (Status != STATUS_DEVICE_PROTOCOL_ERROR);
                return NT_SUCCESS(Status) ? STATUS_DEVICE_PROTOCOL_ERROR : Status;
            }
            Status = Dump->Usb.StartStatusRead(Dump->Usb.Context, UAS_STATUS_IU_SIZE);
            if (!NT_SUCCESS(Status))
                return Status;
        }
        DataStatus = Dump->Usb.TransferPhysical(Dump->Usb.Context, Buffer, DataLength);
        if (!NT_SUCCESS(DataStatus) && DataStatus != STATUS_CANCELLED)
            return DataStatus;
    }

    Status = UasDumpReadStatus(Dump, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = UasDumpTakeSense(Dump, Length);
    *Answered = (Status != STATUS_DEVICE_PROTOCOL_ERROR);
    return NT_SUCCESS(Status) ? DataStatus : Status;
}

static
NTSTATUS
UasDumpCommand(
    _In_ PUAS_DUMP Dump,
    _In_ PCDB Cdb,
    _In_ UCHAR CdbLength,
    _In_ PHYSICAL_ADDRESS Buffer,
    _In_ ULONG DataLength,
    _Out_ PBOOLEAN Answered)
{
    NTSTATUS Status;
    ULONG Attempt;

    for (Attempt = 0; ; Attempt++)
    {
        Status = UasDumpCommandOnce(Dump, Cdb, CdbLength, Buffer, DataLength, Answered);
        if (NT_SUCCESS(Status) || !*Answered || Dump->SenseKey != SCSI_SENSE_UNIT_ATTENTION ||
            Attempt >= UAS_DUMP_ATTENTION_RETRIES)
        {
            return Status;
        }
    }
}

static
NTSTATUS
NTAPI
UasDumpPrepare(
    _In_ PVOID Context)
{
    PUAS_DUMP Dump = Context;
    PHYSICAL_ADDRESS Buffer = {{0}};
    BOOLEAN Answered;
    NTSTATUS Status;
    ULONG Length;
    CDB Cdb;

    Status = Dump->Usb.Prepare(Dump->Usb.Context);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(Dump->CommandIu, sizeof(Dump->CommandIu));
    Dump->CommandIu[0] = UAS_IU_TASK_MANAGEMENT;
    Dump->CommandIu[2] = (UCHAR)(Dump->Tag >> 8);
    Dump->CommandIu[3] = (UCHAR)Dump->Tag;
    Dump->CommandIu[4] = UAS_TMF_LOGICAL_UNIT_RESET;
    Dump->CommandIu[9] = Dump->Lun;
    Status = UasDumpSend(Dump, UAS_TASK_IU_SIZE);
    if (NT_SUCCESS(Status))
        Status = UasDumpReadStatus(Dump, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length < UAS_RESPONSE_IU_SIZE || Dump->StatusIu[0] != UAS_IU_RESPONSE)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    if (!UasTmfSucceeded(Dump->StatusIu[7]))
    {
        DPRINT1("lntuas: the dump reset was answered with response code %x\n", Dump->StatusIu[7]);
        return STATUS_IO_DEVICE_ERROR;
    }

    RtlZeroMemory(&Cdb, sizeof(Cdb));
    Cdb.CDB6GENERIC.OperationCode = SCSIOP_TEST_UNIT_READY;
    Status = UasDumpCommand(Dump, &Cdb, 6, Buffer, 0, &Answered);
    if (!NT_SUCCESS(Status))
        DPRINT1("lntuas: the dump disk is not ready: %lx, sense %x/%x\n", Status, Dump->SenseKey, Dump->AdditionalSenseCode);
    return Status;
}

static
NTSTATUS
UasDumpRecover(
    _In_ PUAS_DUMP Dump,
    _In_ NTSTATUS Status)
{
    NTSTATUS ResetStatus;

    ASSERT(!NT_SUCCESS(Status));
    ResetStatus = UasDumpPrepare(Dump);
    if (!NT_SUCCESS(ResetStatus))
        DPRINT1("lntuas: dump recovery from %lx failed %lx\n", Status, ResetStatus);
    return Status;
}

static
NTSTATUS
NTAPI
UasDumpWrite(
    _In_ PVOID Context,
    _In_ ULONG64 DiskByteOffset,
    _In_ PHYSICAL_ADDRESS Buffer,
    _In_ ULONG Length)
{
    PUAS_DUMP Dump = Context;
    BOOLEAN Answered;
    NTSTATUS Status;
    UCHAR CdbLength;
    CDB Cdb;

    if (((DiskByteOffset | Length) % Dump->BytesPerSector) != 0 || Length == 0 || Length > Dump->MaximumTransferLength)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(&Cdb, sizeof(Cdb));
    CdbLength = RosDumpBuildWriteCdb(&Cdb, DiskByteOffset / Dump->BytesPerSector, Length / Dump->BytesPerSector);
    Status = UasDumpCommand(Dump, &Cdb, CdbLength, Buffer, Length, &Answered);
    return (NT_SUCCESS(Status) || Answered) ? Status : UasDumpRecover(Dump, Status);
}

static
NTSTATUS
NTAPI
UasDumpFlush(
    _In_ PVOID Context)
{
    PUAS_DUMP Dump = Context;
    PHYSICAL_ADDRESS Buffer = {{0}};
    BOOLEAN Answered;
    NTSTATUS Status;
    CDB Cdb;

    RtlZeroMemory(&Cdb, sizeof(Cdb));
    Cdb.CDB10.OperationCode = SCSIOP_SYNCHRONIZE_CACHE;
    Status = UasDumpCommand(Dump, &Cdb, 10, Buffer, 0, &Answered);
    if (NT_SUCCESS(Status))
        return Status;
    if (!Answered)
        return UasDumpRecover(Dump, Status);

    /* A device without SYNCHRONIZE CACHE has no write cache to commit */
    if (Dump->SenseKey == SCSI_SENSE_ILLEGAL_REQUEST && Dump->AdditionalSenseCode == SCSI_ADSENSE_ILLEGAL_COMMAND)
        return STATUS_SUCCESS;
    return Status;
}

static
NTSTATUS
UasQueryUsbDump(
    _In_ PUAS_ADAPTER Adapter,
    _Inout_ PROS_USB_DUMP_INTERFACE Usb)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_INTERNAL_REACTOS_USB_GET_DUMP_INTERFACE, Adapter->LowerDevice, NULL, 0,
                                        NULL, 0, TRUE, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->Parameters.Others.Argument1 = Usb;
    Status = IoCallDriver(Adapter->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

NTSTATUS
UasGetDumpInterface(
    _In_ PUAS_ADAPTER Adapter,
    _In_ UCHAR Lun,
    _Inout_ PROS_STORAGE_DUMP_INTERFACE Interface)
{
    ULONG BytesPerSector = Interface->BytesPerSector;
    ULONG StreamIndex = Adapter->ManagementTask.Tag - 1;
    PUAS_DUMP Dump = Adapter->Dump;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!RosDumpIsValidSectorSize(BytesPerSector))
        return STATUS_INVALID_PARAMETER;
    if (!Dump)
    {
        ASSERT(!Adapter->Streams || StreamIndex < Adapter->StreamCount);
        Dump = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Dump), UAS_POOL_TAG);
        if (!Dump)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Dump, sizeof(*Dump));
        Dump->Adapter = Adapter;
        Dump->BytesPerSector = BytesPerSector;
        Dump->Lun = Lun;
        Dump->Tag = Adapter->ManagementTask.Tag;
        Dump->Usb.Version = ROS_USB_DUMP_INTERFACE_VERSION;
        Dump->Usb.Size = sizeof(Dump->Usb);
        Dump->Usb.InterfaceNumber = Adapter->Interface->InterfaceNumber;
        Dump->Usb.BulkOutPipe = Adapter->Pipe[UAS_PIPE_COMMAND];
        Dump->Usb.BulkInPipe = Adapter->Streams ? Adapter->StreamInfo[UAS_PIPE_STATUS][StreamIndex].PipeHandle
                                                : Adapter->Pipe[UAS_PIPE_STATUS];
        Dump->Usb.DataOutPipe = Adapter->Streams ? Adapter->StreamInfo[UAS_PIPE_DATA_OUT][StreamIndex].PipeHandle
                                                 : Adapter->Pipe[UAS_PIPE_DATA_OUT];
        Dump->Usb.BulkOutEndpointAddress = Adapter->Endpoint[UAS_PIPE_COMMAND];
        Dump->Usb.BulkInEndpointAddress = Adapter->Endpoint[UAS_PIPE_STATUS];
        Dump->Usb.DataOutEndpointAddress = Adapter->Endpoint[UAS_PIPE_DATA_OUT];
        Status = UasQueryUsbDump(Adapter, &Dump->Usb);
        if (NT_SUCCESS(Status) &&
            (Dump->Usb.Version != ROS_USB_DUMP_INTERFACE_VERSION || !Dump->Usb.Context || !Dump->Usb.Prepare ||
             !Dump->Usb.Transfer || !Dump->Usb.TransferPhysical || !Dump->Usb.StartStatusRead ||
             !Dump->Usb.FinishStatusRead))
        {
            Status = STATUS_REVISION_MISMATCH;
        }
        if (NT_SUCCESS(Status))
        {
            Dump->MaximumTransferLength = ALIGN_DOWN_BY(min(Dump->Usb.MaximumTransferLength, UAS_MAX_TRANSFER_LENGTH), BytesPerSector);
            if (Dump->MaximumTransferLength == 0)
                Status = STATUS_NOT_SUPPORTED;
        }
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Dump, UAS_POOL_TAG);
            return Status;
        }
        if (InterlockedCompareExchangePointer((PVOID *)&Adapter->Dump, Dump, NULL) != NULL)
        {
            ExFreePoolWithTag(Dump, UAS_POOL_TAG);
            Dump = Adapter->Dump;
        }
    }
    if (Dump->BytesPerSector != BytesPerSector || Dump->Lun != Lun)
        return STATUS_INVALID_DEVICE_STATE;

    RtlZeroMemory(Interface, sizeof(*Interface));
    Interface->Version = ROS_STORAGE_DUMP_INTERFACE_VERSION;
    Interface->Size = sizeof(*Interface);
    Interface->Context = Dump;
    Interface->BytesPerSector = BytesPerSector;
    ASSERT(Dump->MaximumTransferLength >= BytesPerSector);
    ASSERT((Dump->MaximumTransferLength % BytesPerSector) == 0);
    Interface->MaximumTransferLength = Dump->MaximumTransferLength;
    Interface->Prepare = UasDumpPrepare;
    Interface->WriteRoutine = UasDumpWrite;
    Interface->Flush = UasDumpFlush;
    return STATUS_SUCCESS;
}
