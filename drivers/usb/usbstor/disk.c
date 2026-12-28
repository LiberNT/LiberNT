/*
 * PROJECT:     ReactOS Universal Serial Bus Bulk Storage Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB block storage device driver.
 * COPYRIGHT:   2005-2006 James Tabor
 *              2011-2012 Michael Martin (michael.martin@reactos.org)
 *              2011-2013 Johannes Anderwald (johannes.anderwald@reactos.org)
 *              2017 Vadim Galyant
 */

#include "usbstor.h"
#include <sptilib.h>

#define NDEBUG
#include <debug.h>

// See CORE-10515 and CORE-10755
static
PFDO_DEVICE_EXTENSION
USBSTOR_FdoFromDevice(
    IN PDEVICE_OBJECT DeviceObject)
{
    PUSBSTOR_COMMON_DEVICE_EXTENSION Common = DeviceObject->DeviceExtension;
    PFDO_DEVICE_EXTENSION FdoExtension;

    if (Common->IsFDO)
        FdoExtension = (PFDO_DEVICE_EXTENSION)Common;
    else
        FdoExtension = ((PPDO_DEVICE_EXTENSION)Common)->LowerDeviceObject->DeviceExtension;
    ASSERT(FdoExtension->Common.IsFDO);
    ASSERT(FdoExtension->MaxTransferLength == USBSTOR_USB2_MAX_TRANSFER_LENGTH ||
           FdoExtension->MaxTransferLength == USBSTOR_USB3_MAX_TRANSFER_LENGTH);
    return FdoExtension;
}

static
ULONG
USBSTOR_MaxPhysicalPages(
    IN PFDO_DEVICE_EXTENSION FdoExtension)
{
    return FdoExtension->MaxTransferLength / PAGE_SIZE + 1;
}

static NTSTATUS USBSTOR_DumpResetRecovery(_In_ PUSBSTOR_DUMP_CONTEXT DumpContext, _In_ NTSTATUS Status)
{
    NTSTATUS ResetStatus;

    ASSERT(!NT_SUCCESS(Status));

    ResetStatus = DumpContext->UsbInterface.Prepare(DumpContext->UsbInterface.Context);
    if (!NT_SUCCESS(ResetStatus))
        DPRINT1("USBSTOR: dump reset recovery failed 0x%08lx\n", ResetStatus);

    return Status;
}

static NTSTATUS USBSTOR_DumpReadStatus(_In_ PUSBSTOR_DUMP_CONTEXT DumpContext)
{
    NTSTATUS Status;

    Status = DumpContext->UsbInterface.Transfer(DumpContext->UsbInterface.Context, TRUE, &DumpContext->Csw, sizeof(DumpContext->Csw));
    if (!NT_SUCCESS(Status) && (Status != STATUS_IO_TIMEOUT))
    {
        RtlZeroMemory(&DumpContext->Csw, sizeof(DumpContext->Csw));
        Status = DumpContext->UsbInterface.Transfer(DumpContext->UsbInterface.Context, TRUE, &DumpContext->Csw, sizeof(DumpContext->Csw));
    }

    return Status;
}

static NTSTATUS USBSTOR_DumpCommand(_In_ PUSBSTOR_DUMP_CONTEXT DumpContext, _In_reads_bytes_(CdbLength) PUCHAR Cdb, _In_ UCHAR CdbLength, _Inout_updates_bytes_opt_(DataLength) PVOID DataBuffer, _In_ PHYSICAL_ADDRESS DataPhysicalAddress, _In_ BOOLEAN DataIsPhysical, _In_ ULONG DataLength, _In_ BOOLEAN DataIn)
{
    NTSTATUS DataStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    if (DataIsPhysical && DataIn && (DataLength != 0))
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(&DumpContext->Cbw, sizeof(DumpContext->Cbw));
    RtlZeroMemory(&DumpContext->Csw, sizeof(DumpContext->Csw));
    DumpContext->Cbw.Signature = CBW_SIGNATURE;
    DumpContext->Cbw.Tag = ++DumpContext->Tag;
    DumpContext->Cbw.DataTransferLength = DataLength;
    DumpContext->Cbw.Flags = DataIn ? 0x80 : 0;
    DumpContext->Cbw.LUN = DumpContext->PdoExtension->LUN & MAX_LUN;
    DumpContext->Cbw.CommandBlockLength = CdbLength;
    RtlCopyMemory(DumpContext->Cbw.CommandBlock, Cdb, CdbLength);

    Status = DumpContext->UsbInterface.Transfer(DumpContext->UsbInterface.Context, FALSE, &DumpContext->Cbw, sizeof(DumpContext->Cbw));
    if (!NT_SUCCESS(Status))
        return USBSTOR_DumpResetRecovery(DumpContext, Status);

    if (DataLength != 0)
    {
        if (DataIsPhysical)
            DataStatus = DumpContext->UsbInterface.TransferPhysical(DumpContext->UsbInterface.Context, DataPhysicalAddress, DataLength);
        else
            DataStatus = DumpContext->UsbInterface.Transfer(DumpContext->UsbInterface.Context, DataIn, DataBuffer, DataLength);

        /* BOT 6.7.2 and 6.7.3: a data stage the device stalled still ends with its status block; only a lost one needs a reset */
        if (DataStatus == STATUS_IO_TIMEOUT)
            return USBSTOR_DumpResetRecovery(DumpContext, DataStatus);
    }

    Status = USBSTOR_DumpReadStatus(DumpContext);
    if (!NT_SUCCESS(Status))
        return USBSTOR_DumpResetRecovery(DumpContext, Status);

    if ((DumpContext->Csw.Signature != CSW_SIGNATURE) || (DumpContext->Csw.Tag != DumpContext->Cbw.Tag) || (DumpContext->Csw.Status == CSW_STATUS_PHASE_ERROR))
    {
        DPRINT1("USBSTOR: dump command 0x%02x: status block signature 0x%08lx tag 0x%08lx (sent 0x%08lx) status %u, resetting\n", Cdb[0], DumpContext->Csw.Signature, DumpContext->Csw.Tag, DumpContext->Cbw.Tag, DumpContext->Csw.Status);
        return USBSTOR_DumpResetRecovery(DumpContext, STATUS_IO_DEVICE_ERROR);
    }

    if (!NT_SUCCESS(DataStatus) || (DumpContext->Csw.DataResidue != 0) || (DumpContext->Csw.Status != CSW_STATUS_COMMAND_PASSED))
    {
        DPRINT1("USBSTOR: dump command 0x%02x: data stage 0x%08lx, residue %lu status %u\n", Cdb[0], DataStatus, DumpContext->Csw.DataResidue, DumpContext->Csw.Status);
        return NT_SUCCESS(DataStatus) ? STATUS_IO_DEVICE_ERROR : DataStatus;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI USBSTOR_DumpPrepare(_In_ PVOID Context)
{
    PUSBSTOR_DUMP_CONTEXT DumpContext = Context;

    DumpContext->Tag = 0;
    return DumpContext->UsbInterface.Prepare(DumpContext->UsbInterface.Context);
}

static NTSTATUS NTAPI USBSTOR_DumpWrite(_In_ PVOID Context, _In_ ULONG64 DiskByteOffset, _In_ PHYSICAL_ADDRESS Buffer, _In_ ULONG Length)
{
    PUSBSTOR_DUMP_CONTEXT DumpContext = Context;
    ULONG64 BlockAddress;
    ULONG BlockCount;
    CDB Cdb;
    UCHAR CdbLength;

    if ((((DiskByteOffset | Length) % DumpContext->BytesPerSector) != 0) || (Length == 0) || (Length > PAGE_SIZE))
    {
        return STATUS_INVALID_PARAMETER;
    }

    BlockAddress = DiskByteOffset / DumpContext->BytesPerSector;
    BlockCount = Length / DumpContext->BytesPerSector;
    RtlZeroMemory(&Cdb, sizeof(Cdb));
    CdbLength = RosDumpBuildWriteCdb(&Cdb, BlockAddress, BlockCount);

    return USBSTOR_DumpCommand(DumpContext, (PUCHAR)&Cdb, CdbLength, NULL, Buffer, TRUE, Length, FALSE);
}

static BOOLEAN USBSTOR_DumpCommandFailed(_In_ PUSBSTOR_DUMP_CONTEXT DumpContext)
{
    return (DumpContext->Csw.Signature == CSW_SIGNATURE) && (DumpContext->Csw.Tag == DumpContext->Cbw.Tag) && (DumpContext->Csw.Status == CSW_STATUS_COMMAND_FAILED);
}

static NTSTATUS USBSTOR_DumpRequestSense(_In_ PUSBSTOR_DUMP_CONTEXT DumpContext)
{
    CDB Cdb;
    PHYSICAL_ADDRESS PhysicalAddress;
    NTSTATUS Status;

    C_ASSERT(sizeof(DumpContext->Sense) <= MAXUCHAR);

    RtlZeroMemory(&Cdb, sizeof(Cdb));
    RtlZeroMemory(&DumpContext->Sense, sizeof(DumpContext->Sense));
    PhysicalAddress.QuadPart = 0;
    Cdb.CDB6GENERIC.OperationCode = SCSIOP_REQUEST_SENSE;
    Cdb.AsByte[4] = (UCHAR)sizeof(DumpContext->Sense);
    Status = USBSTOR_DumpCommand(DumpContext, (PUCHAR)&Cdb, 6, &DumpContext->Sense, PhysicalAddress, FALSE, sizeof(DumpContext->Sense), TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    if ((DumpContext->Sense.ErrorCode != SCSI_SENSE_ERRORCODE_FIXED_CURRENT) && (DumpContext->Sense.ErrorCode != SCSI_SENSE_ERRORCODE_FIXED_DEFERRED))
        return STATUS_DEVICE_PROTOCOL_ERROR;

    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI USBSTOR_DumpFlush(_In_ PVOID Context)
{
    PUSBSTOR_DUMP_CONTEXT DumpContext = Context;
    CDB Cdb;
    PHYSICAL_ADDRESS PhysicalAddress;
    NTSTATUS Status;

    ASSERT(DumpContext != NULL);

    if (DumpContext->NoSynchronizeCache)
        return STATUS_SUCCESS;

    RtlZeroMemory(&Cdb, sizeof(Cdb));
    PhysicalAddress.QuadPart = 0;
    Cdb.CDB10.OperationCode = SCSIOP_SYNCHRONIZE_CACHE;
    Status = USBSTOR_DumpCommand(DumpContext, (PUCHAR)&Cdb, 10, NULL, PhysicalAddress, FALSE, 0, FALSE);
    if (NT_SUCCESS(Status) || !USBSTOR_DumpCommandFailed(DumpContext))
        return Status;

    /* A device without SYNCHRONIZE CACHE has no write cache to commit: its completed writes are already on the medium. */
    if (NT_SUCCESS(USBSTOR_DumpRequestSense(DumpContext)) &&
        (DumpContext->Sense.SenseKey == SCSI_SENSE_ILLEGAL_REQUEST) &&
        (DumpContext->Sense.AdditionalSenseCode == SCSI_ADSENSE_ILLEGAL_COMMAND))
    {
        DumpContext->NoSynchronizeCache = TRUE;
        return STATUS_SUCCESS;
    }

    return Status;
}

static NTSTATUS USBSTOR_GetDumpInterface(_In_ PPDO_DEVICE_EXTENSION PdoExtension, _Inout_ PROS_STORAGE_DUMP_INTERFACE Interface)
{
    PFDO_DEVICE_EXTENSION FdoExtension;
    PUSBSTOR_DUMP_CONTEXT DumpContext;
    ROS_USB_DUMP_INTERFACE UsbInterface;
    PUSBD_PIPE_INFORMATION BulkInPipe;
    PUSBD_PIPE_INFORMATION BulkOutPipe;
    ULONG BytesPerSector;
    NTSTATUS Status;

    BytesPerSector = Interface->BytesPerSector;
    if (!RosDumpIsValidSectorSize(BytesPerSector))
    {
        DPRINT1("USBSTOR: dump interface rejected sector size %lu\n", BytesPerSector);
        return STATUS_INVALID_PARAMETER;
    }

    DumpContext = PdoExtension->DumpContext;
    if (DumpContext == NULL)
    {
        FdoExtension = PdoExtension->LowerDeviceObject->DeviceExtension;
        if ((FdoExtension->InterfaceInformation == NULL) || (FdoExtension->LowerDeviceObject == NULL))
        {
            return STATUS_DEVICE_NOT_READY;
        }

        BulkInPipe = &FdoExtension->InterfaceInformation->Pipes[FdoExtension->BulkInPipeIndex];
        BulkOutPipe = &FdoExtension->InterfaceInformation->Pipes[FdoExtension->BulkOutPipeIndex];
        RtlZeroMemory(&UsbInterface, sizeof(UsbInterface));
        UsbInterface.Version = ROS_USB_DUMP_INTERFACE_VERSION;
        UsbInterface.Size = sizeof(UsbInterface);
        UsbInterface.BulkInPipe = BulkInPipe->PipeHandle;
        UsbInterface.BulkOutPipe = BulkOutPipe->PipeHandle;
        UsbInterface.InterfaceNumber = FdoExtension->InterfaceInformation->InterfaceNumber;
        UsbInterface.BulkInEndpointAddress = BulkInPipe->EndpointAddress;
        UsbInterface.BulkOutEndpointAddress = BulkOutPipe->EndpointAddress;
        Status = USBSTOR_SyncInternalRequest(FdoExtension->LowerDeviceObject, IOCTL_INTERNAL_REACTOS_USB_GET_DUMP_INTERFACE, &UsbInterface);
        if (!NT_SUCCESS(Status))
        {
            DPRINT("USBSTOR: USB dump interface request failed (0x%08lx)\n", Status);
            return Status;
        }
        if ((UsbInterface.Version != ROS_USB_DUMP_INTERFACE_VERSION) || (UsbInterface.Size < sizeof(UsbInterface)) || (UsbInterface.Context == NULL) || (UsbInterface.Prepare == NULL) || (UsbInterface.Transfer == NULL) || (UsbInterface.TransferPhysical == NULL))
        {
            return STATUS_REVISION_MISMATCH;
        }

        DumpContext = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DumpContext), USBSTOR_DUMP_CONTEXT_TAG);
        if (DumpContext == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(DumpContext, sizeof(*DumpContext));
        DumpContext->FdoExtension = FdoExtension;
        DumpContext->PdoExtension = PdoExtension;
        DumpContext->UsbInterface = UsbInterface;
        DumpContext->BytesPerSector = BytesPerSector;
        PdoExtension->DumpContext = DumpContext;
    }
    else if (DumpContext->BytesPerSector != BytesPerSector)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }

    RtlZeroMemory(Interface, sizeof(*Interface));
    Interface->Version = ROS_STORAGE_DUMP_INTERFACE_VERSION;
    Interface->Size = sizeof(*Interface);
    Interface->Context = DumpContext;
    Interface->BytesPerSector = DumpContext->BytesPerSector;
    Interface->MaximumTransferLength = PAGE_SIZE;
    Interface->Prepare = USBSTOR_DumpPrepare;
    Interface->WriteRoutine = USBSTOR_DumpWrite;
    Interface->Flush = USBSTOR_DumpFlush;
    return STATUS_SUCCESS;
}

static
BOOLEAN
IsRequestValid(PIRP Irp)
{
    ULONG TransferLength;
    PIO_STACK_LOCATION IoStack;
    PSCSI_REQUEST_BLOCK Srb;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    Srb = IoStack->Parameters.Scsi.Srb;

    if (Srb->SrbFlags & (SRB_FLAGS_DATA_IN | SRB_FLAGS_DATA_OUT))
    {
        if ((Srb->SrbFlags & SRB_FLAGS_UNSPECIFIED_DIRECTION) == SRB_FLAGS_UNSPECIFIED_DIRECTION)
        {
            DPRINT1("IsRequestValid: Invalid Srb. Srb->SrbFlags - %X\n", Srb->SrbFlags);
            return FALSE;
        }

        TransferLength = Srb->DataTransferLength;

        if (Irp->MdlAddress == NULL)
        {
            DPRINT1("IsRequestValid: Invalid Srb. Irp->MdlAddress == NULL\n");
            return FALSE;
        }

        if (TransferLength == 0)
        {
            DPRINT1("IsRequestValid: Invalid Srb. TransferLength == 0\n");
            return FALSE;
        }

        if (TransferLength > USBSTOR_FdoFromDevice(IoStack->DeviceObject)->MaxTransferLength)
        {
            DPRINT1("IsRequestValid: Invalid Srb. TransferLength %lu is too long\n", TransferLength);
            return FALSE;
        }
    }
    else
    {
        if (Srb->DataTransferLength)
        {
            DPRINT1("IsRequestValid: Invalid Srb. Srb->DataTransferLength != 0\n");
            return FALSE;
        }

        if (Srb->DataBuffer)
        {
            DPRINT1("IsRequestValid: Invalid Srb. Srb->DataBuffer != NULL\n");
            return FALSE;
        }

        if (Irp->MdlAddress)
        {
            DPRINT1("IsRequestValid: Invalid Srb. Irp->MdlAddress != NULL\n");
            return FALSE;
        }
    }

    return TRUE;
}

NTSTATUS
USBSTOR_HandleInternalDeviceControl(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PSCSI_REQUEST_BLOCK Request;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    NTSTATUS Status;

    PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
    if (PDODeviceExtension->Common.IsFDO)
    {
        Irp->IoStatus.Information = 0;
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    Request = (PSCSI_REQUEST_BLOCK)IoStack->Parameters.Others.Argument1;
    ASSERT(Request);

    Status = IoAcquireRemoveLock(&PDODeviceExtension->RemoveLock, Irp);
    if (NT_SUCCESS(Status) && PDODeviceExtension->Removed)
    {
        IoReleaseRemoveLock(&PDODeviceExtension->RemoveLock, Irp);
        Status = STATUS_DEVICE_DOES_NOT_EXIST;
    }
    if (!NT_SUCCESS(Status))
    {
        Request->SrbStatus = SRB_STATUS_NO_DEVICE;
        Request->DataTransferLength = 0;
        Irp->IoStatus.Information = 0;
        Irp->IoStatus.Status = STATUS_DEVICE_DOES_NOT_EXIST;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_DEVICE_DOES_NOT_EXIST;
    }

    switch(Request->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
        {
            DPRINT("SRB_FUNCTION_EXECUTE_SCSI\n");

            if (!IsRequestValid(Irp))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            if (Request->Cdb[0] == SCSIOP_MODE_SENSE)
            {
                DPRINT("USBSTOR_Scsi: SRB_FUNCTION_EXECUTE_SCSI - FIXME SCSIOP_MODE_SENSE\n");
                // FIXME Get from registry WriteProtect for StorageDevicePolicies;
                // L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\StorageDevicePolicies"
                // QueryTable[0].Name = L"WriteProtect"
            }

            IoMarkIrpPending(Irp);
            Request->SrbStatus = SRB_STATUS_PENDING;

            // add the request
            if (!USBSTOR_QueueAddIrp(PDODeviceExtension->LowerDeviceObject, Irp))
            {
                IoStartPacket(PDODeviceExtension->LowerDeviceObject, Irp, &Request->QueueSortKey, NULL);
            }

            IoReleaseRemoveLock(&PDODeviceExtension->RemoveLock, Irp);
            return STATUS_PENDING;
        }
        case SRB_FUNCTION_RELEASE_DEVICE:
        {
            DPRINT1("SRB_FUNCTION_RELEASE_DEVICE\n");
            ASSERT(PDODeviceExtension->Claimed == TRUE);

            // release claim
            PDODeviceExtension->Claimed = FALSE;
            Status = STATUS_SUCCESS;
            break;
        }
        case SRB_FUNCTION_CLAIM_DEVICE:
        {
            DPRINT("SRB_FUNCTION_CLAIM_DEVICE\n");

            // check if the device has been claimed
            if (PDODeviceExtension->Claimed)
            {
                // device has already been claimed
                Status = STATUS_DEVICE_BUSY;
                Request->SrbStatus = SRB_STATUS_BUSY;
                break;
            }

            // claim device
            PDODeviceExtension->Claimed = TRUE;

            // output device object
            Request->DataBuffer = DeviceObject;

            Status = STATUS_SUCCESS;
            break;
        }
        case SRB_FUNCTION_RELEASE_QUEUE:
        {
            DPRINT1("SRB_FUNCTION_RELEASE_QUEUE\n");

            USBSTOR_QueueRelease(PDODeviceExtension->LowerDeviceObject);

            Request->SrbStatus = SRB_STATUS_SUCCESS;
            Status = STATUS_SUCCESS;
            break;
        }

        case SRB_FUNCTION_SHUTDOWN:
        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_FLUSH_QUEUE:
        {
            // wait for pending requests to finish
            USBSTOR_QueueWaitForPendingRequests(PDODeviceExtension->LowerDeviceObject);

            Request->SrbStatus = SRB_STATUS_SUCCESS;
            Status = STATUS_SUCCESS;
            break;
        }
        default:
        {
            //
            // not supported
            //
            Status = STATUS_NOT_SUPPORTED;
            Request->SrbStatus = SRB_STATUS_ERROR;
        }
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&PDODeviceExtension->RemoveLock, Irp);
    return Status;
}

ULONG
USBSTOR_GetFieldLength(
    IN PUCHAR Name,
    IN ULONG MaxLength)
{
    ULONG Index;
    ULONG LastCharacterPosition = 0;

    // scan the field and return last position which contains a valid character
    for(Index = 0; Index < MaxLength; Index++)
    {
        if (Name[Index] != ' ')
        {
            // trim white spaces from field
            LastCharacterPosition = Index;
        }
    }

    // convert from zero based index to length
    return LastCharacterPosition + 1;
}

NTSTATUS
USBSTOR_HandleQueryProperty(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    PSTORAGE_PROPERTY_QUERY PropertyQuery;
    PSTORAGE_DESCRIPTOR_HEADER DescriptorHeader;
    PSTORAGE_ADAPTER_DESCRIPTOR_WIN8 AdapterDescriptor;
    ULONG FieldLengthVendor, FieldLengthProduct, FieldLengthRevision, TotalLength, FieldLengthSerialNumber;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    PINQUIRYDATA InquiryData;
    PSTORAGE_DEVICE_DESCRIPTOR DeviceDescriptor;
    PUCHAR Buffer;
    PFDO_DEVICE_EXTENSION FDODeviceExtension;
    UNICODE_STRING SerialNumber;
    ANSI_STRING AnsiString;
    NTSTATUS Status;

    DPRINT("USBSTOR_HandleQueryProperty\n");

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    if (IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(STORAGE_PROPERTY_QUERY))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    ASSERT(Irp->AssociatedIrp.SystemBuffer);

    PropertyQuery = (PSTORAGE_PROPERTY_QUERY)Irp->AssociatedIrp.SystemBuffer;

    // check property type
    if (PropertyQuery->PropertyId != StorageDeviceProperty &&
        PropertyQuery->PropertyId != StorageAdapterProperty)
    {
        // only device property / adapter property are supported
        return STATUS_INVALID_PARAMETER_1;
    }

    // check query type
    if (PropertyQuery->QueryType == PropertyExistsQuery)
    {
        // device property / adapter property is supported
        return STATUS_SUCCESS;
    }

    if (PropertyQuery->QueryType != PropertyStandardQuery)
    {
        // only standard query and exists query are supported
        return STATUS_INVALID_PARAMETER_2;
    }

    // check if it is a device property
    if (PropertyQuery->PropertyId == StorageDeviceProperty)
    {
        DPRINT("USBSTOR_HandleQueryProperty StorageDeviceProperty OutputBufferLength %lu\n", IoStack->Parameters.DeviceIoControl.OutputBufferLength);

        PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
        ASSERT(PDODeviceExtension);
        if (PDODeviceExtension->Common.IsFDO)
        {
            return STATUS_INVALID_DEVICE_REQUEST;
        }

        FDODeviceExtension = (PFDO_DEVICE_EXTENSION)PDODeviceExtension->LowerDeviceObject->DeviceExtension;
        ASSERT(FDODeviceExtension);
        ASSERT(FDODeviceExtension->Common.IsFDO);

        InquiryData = (PINQUIRYDATA)&PDODeviceExtension->InquiryData;

        // compute extra parameters length
        FieldLengthVendor = USBSTOR_GetFieldLength(InquiryData->VendorId, 8);
        FieldLengthProduct = USBSTOR_GetFieldLength(InquiryData->ProductId, 16);
        FieldLengthRevision = USBSTOR_GetFieldLength(InquiryData->ProductRevisionLevel, 4);

        if (FDODeviceExtension->SerialNumber)
        {
            FieldLengthSerialNumber = wcslen(FDODeviceExtension->SerialNumber->bString);
        }
        else
        {
            FieldLengthSerialNumber = 0;
        }

        TotalLength = FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties) + INQUIRYDATABUFFERSIZE +
                      FieldLengthVendor + FieldLengthProduct + FieldLengthRevision + 3 +
                      (FieldLengthSerialNumber > 0 ? FieldLengthSerialNumber + 1 : 0);

        // initialize the device descriptor
        DeviceDescriptor = ExAllocatePoolZero(NonPagedPool, TotalLength, USB_STOR_TAG);
        if (!DeviceDescriptor)
        {
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        DeviceDescriptor->Version = sizeof(STORAGE_DEVICE_DESCRIPTOR);
        DeviceDescriptor->Size = TotalLength;
        DeviceDescriptor->DeviceType = InquiryData->DeviceType;
        DeviceDescriptor->DeviceTypeModifier = InquiryData->DeviceTypeModifier;
        DeviceDescriptor->RemovableMedia = InquiryData->RemovableMedia;
        DeviceDescriptor->CommandQueueing = FALSE;
        DeviceDescriptor->BusType = BusTypeUsb;
        DeviceDescriptor->VendorIdOffset = FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties) + INQUIRYDATABUFFERSIZE;
        DeviceDescriptor->ProductIdOffset = DeviceDescriptor->VendorIdOffset + FieldLengthVendor + 1;
        DeviceDescriptor->ProductRevisionOffset = DeviceDescriptor->ProductIdOffset + FieldLengthProduct + 1;
        DeviceDescriptor->SerialNumberOffset = (FieldLengthSerialNumber > 0 ? DeviceDescriptor->ProductRevisionOffset + FieldLengthRevision + 1 : 0);
        DeviceDescriptor->RawPropertiesLength = INQUIRYDATABUFFERSIZE;
        RtlCopyMemory(DeviceDescriptor->RawDeviceProperties, InquiryData, INQUIRYDATABUFFERSIZE);

        // copy descriptors
        Buffer = (PUCHAR)DeviceDescriptor + DeviceDescriptor->VendorIdOffset;

        RtlCopyMemory(Buffer, InquiryData->VendorId, FieldLengthVendor);
        Buffer[FieldLengthVendor] = '\0';
        Buffer += FieldLengthVendor + 1;

        RtlCopyMemory(Buffer, InquiryData->ProductId, FieldLengthProduct);
        Buffer[FieldLengthProduct] = '\0';
        Buffer += FieldLengthProduct + 1;

        RtlCopyMemory(Buffer, InquiryData->ProductRevisionLevel, FieldLengthRevision);
        Buffer[FieldLengthRevision] = '\0';
        Buffer += FieldLengthRevision + 1;

        if (FieldLengthSerialNumber)
        {
            RtlInitUnicodeString(&SerialNumber, FDODeviceExtension->SerialNumber->bString);

            AnsiString.Buffer = (PCHAR)Buffer;
            AnsiString.Length = 0;
            AnsiString.MaximumLength = (USHORT)(FieldLengthSerialNumber + 1);

            Status = RtlUnicodeStringToAnsiString(&AnsiString, &SerialNumber, FALSE);
            ASSERT(Status == STATUS_SUCCESS);
        }

        DPRINT("Vendor %s\n", (LPCSTR)((ULONG_PTR)DeviceDescriptor + DeviceDescriptor->VendorIdOffset));
        DPRINT("Product %s\n", (LPCSTR)((ULONG_PTR)DeviceDescriptor + DeviceDescriptor->ProductIdOffset));
        DPRINT("Revision %s\n", (LPCSTR)((ULONG_PTR)DeviceDescriptor + DeviceDescriptor->ProductRevisionOffset));
        DPRINT("Serial %s\n", (LPCSTR)((ULONG_PTR)DeviceDescriptor + DeviceDescriptor->SerialNumberOffset));

        TotalLength = min(TotalLength, IoStack->Parameters.DeviceIoControl.OutputBufferLength);
        if (TotalLength < DeviceDescriptor->VendorIdOffset)
        {
            DeviceDescriptor->RawPropertiesLength =
                (TotalLength > FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties)) ?
                TotalLength - FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties) : 0;
        }
        RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, DeviceDescriptor, TotalLength);
        ExFreePoolWithTag(DeviceDescriptor, USB_STOR_TAG);

        Irp->IoStatus.Information = TotalLength;
        return STATUS_SUCCESS;
    }
    else
    {
        // adapter property query request

        DPRINT("USBSTOR_HandleQueryProperty StorageAdapterProperty OutputBufferLength %lu\n", IoStack->Parameters.DeviceIoControl.OutputBufferLength);

        if (IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(STORAGE_DESCRIPTOR_HEADER))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }

        if (IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8))
        {
            // buffer too small
            DescriptorHeader = (PSTORAGE_DESCRIPTOR_HEADER)Irp->AssociatedIrp.SystemBuffer;

            // return required size
            DescriptorHeader->Version = sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8);
            DescriptorHeader->Size = sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8);

            Irp->IoStatus.Information = sizeof(STORAGE_DESCRIPTOR_HEADER);
            return STATUS_SUCCESS;
        }

        // get adapter descriptor, information is returned in the same buffer
        AdapterDescriptor = Irp->AssociatedIrp.SystemBuffer;
        FDODeviceExtension = USBSTOR_FdoFromDevice(DeviceObject);

        // fill out descriptor
        // NOTE: STORAGE_ADAPTER_DESCRIPTOR_WIN8 may vary in size, so it's important to zero out
        // all unused fields
        *AdapterDescriptor = (STORAGE_ADAPTER_DESCRIPTOR_WIN8) {
            .Version = sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8),
            .Size = sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8),
            .MaximumTransferLength = FDODeviceExtension->MaxTransferLength,
            .MaximumPhysicalPages = USBSTOR_MaxPhysicalPages(FDODeviceExtension),
            .BusType = BusTypeUsb,
            .BusMajorVersion = 2,
            .BusMinorVersion = 0
        };

        // __debugbreak();

        // store returned length
        Irp->IoStatus.Information = sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8);

        return STATUS_SUCCESS;
    }
}

NTSTATUS
USBSTOR_HandleDeviceControl(
    IN PDEVICE_OBJECT DeviceObject,
    IN PIRP Irp)
{
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;
    PPDO_DEVICE_EXTENSION PDODeviceExtension;
    PSCSI_ADAPTER_BUS_INFO BusInfo;
    PSCSI_INQUIRY_DATA ScsiInquiryData;
    PINQUIRYDATA InquiryData;

    IoStack = IoGetCurrentIrpStackLocation(Irp);

    switch (IoStack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_REACTOS_STORAGE_GET_DUMP_INTERFACE:
            PDODeviceExtension = DeviceObject->DeviceExtension;
            if (PDODeviceExtension->Common.IsFDO || Irp->RequestorMode != KernelMode)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }
            if ((Irp->AssociatedIrp.SystemBuffer == NULL) || (IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(ROS_STORAGE_DUMP_INTERFACE)))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Status = USBSTOR_GetDumpInterface(PDODeviceExtension, Irp->AssociatedIrp.SystemBuffer);
            if (NT_SUCCESS(Status))
            {
                Irp->IoStatus.Information = sizeof(ROS_STORAGE_DUMP_INTERFACE);
            }
            break;

        case IOCTL_STORAGE_QUERY_PROPERTY:
            Status = USBSTOR_HandleQueryProperty(DeviceObject, Irp);
            break;
        case IOCTL_SCSI_PASS_THROUGH:
        case IOCTL_SCSI_PASS_THROUGH_DIRECT:
        {
            PDODeviceExtension = DeviceObject->DeviceExtension;

            ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
            ASSERT(PDODeviceExtension);
            if (PDODeviceExtension->Common.IsFDO)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            /* Skip requests that bypassed the class driver. See also cdrom!RequestHandleScsiPassThrough */
            if ((IoGetCurrentIrpStackLocation(Irp)->MinorFunction == 0) && PDODeviceExtension->Claimed)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            Status = SptiHandleScsiPassthru(DeviceObject,
                                            Irp,
                                            USBSTOR_FdoFromDevice(DeviceObject)->MaxTransferLength,
                                            USBSTOR_MaxPhysicalPages(USBSTOR_FdoFromDevice(DeviceObject)));
            break;
        }
        case IOCTL_STORAGE_GET_MEDIA_SERIAL_NUMBER:
            DPRINT1("USBSTOR_HandleDeviceControl IOCTL_STORAGE_GET_MEDIA_SERIAL_NUMBER NOT implemented\n");
            Status = STATUS_NOT_SUPPORTED;
            break;
        case IOCTL_SCSI_GET_CAPABILITIES:
        {
            PIO_SCSI_CAPABILITIES Capabilities = Irp->AssociatedIrp.SystemBuffer;

            if (IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Capabilities))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            RtlZeroMemory(Capabilities, sizeof(*Capabilities));
            Capabilities->Length = sizeof(*Capabilities);
            Capabilities->MaximumTransferLength = USBSTOR_FdoFromDevice(DeviceObject)->MaxTransferLength;
            Capabilities->MaximumPhysicalPages = USBSTOR_MaxPhysicalPages(USBSTOR_FdoFromDevice(DeviceObject));
            Irp->IoStatus.Information = sizeof(*Capabilities);
            Status = STATUS_SUCCESS;

            break;
        }
        case IOCTL_SCSI_GET_INQUIRY_DATA:
        {
            const ULONG ReplyLength = sizeof(SCSI_ADAPTER_BUS_INFO) + FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + sizeof(INQUIRYDATA);

            PDODeviceExtension = (PPDO_DEVICE_EXTENSION)DeviceObject->DeviceExtension;
            ASSERT(PDODeviceExtension);
            if (PDODeviceExtension->Common.IsFDO)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            if (IoStack->Parameters.DeviceIoControl.OutputBufferLength < ReplyLength)
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            // get parameters
            BusInfo = Irp->AssociatedIrp.SystemBuffer;
            ScsiInquiryData = (PSCSI_INQUIRY_DATA)(BusInfo + 1);
            InquiryData = (PINQUIRYDATA)ScsiInquiryData->InquiryData;

            RtlZeroMemory(BusInfo, ReplyLength);

            BusInfo->NumberOfBuses = 1;
            BusInfo->BusData[0].NumberOfLogicalUnits = 1; //FIXME
            BusInfo->BusData[0].InitiatorBusId = 0;
            BusInfo->BusData[0].InquiryDataOffset = sizeof(SCSI_ADAPTER_BUS_INFO);

            ScsiInquiryData->PathId = 0;
            ScsiInquiryData->TargetId = 0;
            ScsiInquiryData->Lun = PDODeviceExtension->LUN & MAX_LUN;
            ScsiInquiryData->DeviceClaimed = PDODeviceExtension->Claimed;
            ScsiInquiryData->InquiryDataLength = sizeof(INQUIRYDATA);
            ScsiInquiryData->NextInquiryDataOffset = 0;

            // Note: INQUIRYDATA structure is larger than INQUIRYDATABUFFERSIZE
            RtlCopyMemory(InquiryData, &PDODeviceExtension->InquiryData, sizeof(PDODeviceExtension->InquiryData));

            InquiryData->Versions = 0x04;
            InquiryData->ResponseDataFormat = 0x02; // some devices set this to 1

            Irp->IoStatus.Information = ReplyLength;
            Status = STATUS_SUCCESS;

            break;
        }
        case IOCTL_SCSI_GET_ADDRESS:
        {
            PSCSI_ADDRESS Address = Irp->AssociatedIrp.SystemBuffer;

            PDODeviceExtension = DeviceObject->DeviceExtension;
            if (PDODeviceExtension->Common.IsFDO)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }

            if (IoStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Address))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Address->Length = sizeof(SCSI_ADDRESS);
            Address->PortNumber = 0;
            Address->PathId = 0;
            Address->TargetId = 0;
            Address->Lun = PDODeviceExtension->LUN & MAX_LUN;
            Irp->IoStatus.Information = sizeof(SCSI_ADDRESS);

            Status = STATUS_SUCCESS;

            break;
        }
        default:
            DPRINT("USBSTOR_HandleDeviceControl IoControl %x not supported\n", IoStack->Parameters.DeviceIoControl.IoControlCode);
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    return Status;
}
