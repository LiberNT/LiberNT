/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     usbstor answers a control request only when the reply fits the output buffer, with every byte set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbstor/disk.c"
#include "drivers/usb/usbstor/usbstor.c"
#include <hostrt.h>
#include <pseh/pseh2.h>
#include <string.h>

#define FILL 0xa5

static FDO_DEVICE_EXTENSION Fdo;
static PDO_DEVICE_EXTENSION Pdo;
static DEVICE_OBJECT FdoObject, PdoObject;
static UCHAR Buffer[1024];
static ULONG_PTR Information;

static NTSTATUS Send(PDEVICE_OBJECT Device, ULONG Code, const VOID *Input, ULONG InputLength, ULONG OutputLength)
{
    ULONG Length = max(InputLength, OutputLength), Index;
    volatile NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PIO_STACK_LOCATION Stack;
    PIRP Irp = HostAllocateIrp(1);

    memset(Buffer, FILL, sizeof(Buffer));
    if (InputLength)
        memcpy(Buffer, Input, InputLength);
    Irp->AssociatedIrp.SystemBuffer = Length ? Buffer : NULL;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = Device;
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    _SEH2_TRY
    {
        Status = USBSTOR_DispatchDeviceControl(Device, Irp);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    Information = Irp->IoStatus.Information;

    for (Index = Length; Index < sizeof(Buffer) && Buffer[Index] == FILL; Index++);
    HOST_CHECK_MSG(Index == sizeof(Buffer), "code %#x, %u bytes in, %u bytes out: byte %u of the pool was written",
                   (unsigned)Code, (unsigned)InputLength, (unsigned)OutputLength, (unsigned)Index);
    if (NT_SUCCESS(Status))
        HOST_CHECK_MSG(Information <= OutputLength, "code %#x, %u bytes out: %lu bytes returned", (unsigned)Code,
                       (unsigned)OutputLength, (unsigned long)Information);
    return Status;
}

static VOID CheckReply(PDEVICE_OBJECT Device, ULONG Code, ULONG Size, PCSTR Name)
{
    ULONG Lengths[] = { 0, 1, sizeof(PVOID) - 1, sizeof(PVOID), Size - 1, Size, Size + 16 }, i, Index, Allocations;
    NTSTATUS Status;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        Allocations = HostPoolAllocations;
        Status = Send(Device, Code, NULL, 0, Lengths[i]);
        HOST_CHECK_MSG(HostPoolAllocations == Allocations, "%s, %u bytes: %u pool blocks were allocated", Name,
                       (unsigned)Lengths[i], (unsigned)(HostPoolAllocations - Allocations));
        if (Lengths[i] < Size)
        {
            HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "%s, %u bytes: status %#x", Name, (unsigned)Lengths[i], (unsigned)Status);
            HOST_CHECK_MSG(Information == 0, "%s, %u bytes: %lu bytes returned", Name, (unsigned)Lengths[i], (unsigned long)Information);
            continue;
        }
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s, %u bytes: status %#x", Name, (unsigned)Lengths[i], (unsigned)Status);
        HOST_CHECK_MSG(Information == Size, "%s, %u bytes: %lu bytes returned", Name, (unsigned)Lengths[i], (unsigned long)Information);
        for (Index = 0; Index < Information && Buffer[Index] != FILL; Index++);
        HOST_CHECK_MSG(Index == Information, "%s, %u bytes: byte %u was not set", Name, (unsigned)Lengths[i], (unsigned)Index);
    }
}

static VOID CheckQuery(VOID)
{
    STORAGE_PROPERTY_QUERY Query = { StorageAdapterProperty, PropertyStandardQuery };
    PSTORAGE_DESCRIPTOR_HEADER Header = (PVOID)Buffer;
    ULONG Length;
    NTSTATUS Status;

    for (Length = 0; Length < sizeof(Query); Length++)
    {
        Status = Send(&PdoObject, IOCTL_STORAGE_QUERY_PROPERTY, &Query, Length, 0);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "query of %u bytes: status %#x", (unsigned)Length, (unsigned)Status);
        Status = Send(&FdoObject, IOCTL_STORAGE_QUERY_PROPERTY, &Query, Length, 256);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "query of %u bytes: status %#x", (unsigned)Length, (unsigned)Status);
    }
    for (Length = 0; Length < sizeof(*Header); Length++)
    {
        Status = Send(&PdoObject, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), Length);
        HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "adapter reply of %u bytes: status %#x", (unsigned)Length, (unsigned)Status);
        HOST_CHECK(Information == 0);
    }
    for (Length = sizeof(*Header); Length < sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8); Length++)
    {
        Status = Send(&PdoObject, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), Length);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "adapter reply of %u bytes: status %#x", (unsigned)Length, (unsigned)Status);
        HOST_CHECK(Information == sizeof(*Header));
        HOST_CHECK(Header->Size == sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8));
    }
    Status = Send(&FdoObject, IOCTL_STORAGE_QUERY_PROPERTY, &Query, sizeof(Query), Length);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "whole adapter reply: status %#x", (unsigned)Status);
    HOST_CHECK(Information == sizeof(STORAGE_ADAPTER_DESCRIPTOR_WIN8));
    HOST_CHECK(((PSTORAGE_ADAPTER_DESCRIPTOR_WIN8)Buffer)->MaximumTransferLength == USBSTOR_USB2_MAX_TRANSFER_LENGTH);
}

int main(void)
{
    PSCSI_ADAPTER_BUS_INFO Bus = (PVOID)Buffer;
    PSCSI_INQUIRY_DATA Data = (PVOID)(Bus + 1);
    PIO_SCSI_CAPABILITIES Capabilities = (PVOID)Buffer;

    FdoObject.DeviceExtension = &Fdo;
    Fdo.Common.IsFDO = TRUE;
    Fdo.MaxTransferLength = USBSTOR_USB2_MAX_TRANSFER_LENGTH;
    PdoObject.DeviceExtension = &Pdo;
    Pdo.LowerDeviceObject = &FdoObject;
    Pdo.LUN = 3;
    memset(Pdo.InquiryData, 0x41, sizeof(Pdo.InquiryData));
    IoInitializeRemoveLock(&Pdo.RemoveLock, USB_STOR_TAG, 0, 0);

    CheckReply(&PdoObject, IOCTL_SCSI_GET_INQUIRY_DATA,
               sizeof(SCSI_ADAPTER_BUS_INFO) + FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + sizeof(INQUIRYDATA), "inquiry");
    HOST_CHECK(Bus->NumberOfBuses == 1 && Bus->BusData[0].InquiryDataOffset == sizeof(*Bus));
    HOST_CHECK(Data->Lun == 3 && Data->InquiryDataLength == sizeof(INQUIRYDATA));
    HOST_CHECK(((PINQUIRYDATA)Data->InquiryData)->VendorId[0] == 0x41);

    CheckReply(&PdoObject, IOCTL_SCSI_GET_ADDRESS, sizeof(SCSI_ADDRESS), "address");
    HOST_CHECK(((PSCSI_ADDRESS)Buffer)->Length == sizeof(SCSI_ADDRESS) && ((PSCSI_ADDRESS)Buffer)->Lun == 3);

    CheckReply(&PdoObject, IOCTL_SCSI_GET_CAPABILITIES, sizeof(IO_SCSI_CAPABILITIES), "capabilities");
    HOST_CHECK(Capabilities->Length == sizeof(*Capabilities));
    HOST_CHECK(Capabilities->MaximumTransferLength == USBSTOR_USB2_MAX_TRANSFER_LENGTH);
    CheckReply(&FdoObject, IOCTL_SCSI_GET_CAPABILITIES, sizeof(IO_SCSI_CAPABILITIES), "adapter capabilities");

    CheckQuery();
    return HOST_CHECK_DONE();
}
