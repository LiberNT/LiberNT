/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A storage property query of a SCSI device never reports more than the output buffer holds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/ioctl.c"
#include <hostrt.h>
#include <string.h>

static SCSI_PORT_DEVICE_EXTENSION Adapter;
static SCSI_PORT_LUN_EXTENSION Unit;
static DEVICE_OBJECT AdapterObject, UnitObject;
static UCHAR Buffer[256];
static ULONG_PTR Information;
static ULONG Assertions;

VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    Assertions++;
}

static VOID CheckProperty(PDEVICE_OBJECT Device, STORAGE_PROPERTY_ID Property, PCSTR Name)
{
    PSTORAGE_PROPERTY_QUERY Query = (PVOID)Buffer;
    PSTORAGE_DESCRIPTOR_HEADER Header = (PVOID)Buffer;
    PIO_STACK_LOCATION Stack;
    ULONG Length, Index, Size = 0;
    NTSTATUS Status;
    PIRP Irp;

    for (Length = 0; Length < sizeof(Buffer); Length++)
    {
        Irp = HostAllocateIrp(1);
        memset(Buffer, 0xa5, sizeof(Buffer));
        Query->PropertyId = Property;
        Query->QueryType = PropertyStandardQuery;
        Irp->AssociatedIrp.SystemBuffer = Buffer;
        IoSetNextIrpStackLocation(Irp);
        Stack = IoGetCurrentIrpStackLocation(Irp);
        Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
        Stack->DeviceObject = Device;
        Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_STORAGE_QUERY_PROPERTY;
        Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(*Query);
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
        Status = ScsiPortDeviceControl(Device, Irp);
        Information = Irp->IoStatus.Information;

        if (Length < sizeof(*Header))
        {
            HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "%s, %u bytes: status %#x", Name, (unsigned)Length, (unsigned)Status);
            continue;
        }
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s, %u bytes: status %#x", Name, (unsigned)Length, (unsigned)Status);
        HOST_CHECK_MSG(Information <= Length, "%s, %u bytes: %lu bytes returned", Name, (unsigned)Length, (unsigned long)Information);
        for (Index = 0; Index < Information && Buffer[Index] != 0xa5; Index++);
        HOST_CHECK_MSG(Index == Information, "%s, %u bytes: byte %u was not set", Name, (unsigned)Length, (unsigned)Index);
        Size = Header->Size;
        HOST_CHECK_MSG(Information == (Length < Size ? sizeof(*Header) : Size), "%s, %u bytes: %lu of %u bytes returned", Name,
                       (unsigned)Length, (unsigned long)Information, (unsigned)Size);
    }
    HOST_CHECK_MSG(Size > sizeof(*Header) && Size < sizeof(Buffer), "%s: size %u", Name, (unsigned)Size);
}

int main(void)
{
    AdapterObject.DeviceExtension = &Adapter;
    Adapter.Common.IsFDO = TRUE;
    UnitObject.DeviceExtension = &Unit;
    Unit.Common.LowerDevice = &AdapterObject;
    memcpy(Unit.InquiryData.VendorId, "VENDOR  ", 8);
    memcpy(Unit.InquiryData.ProductId, "PRODUCT         ", 16);
    memcpy(Unit.InquiryData.ProductRevisionLevel, "1.0 ", 4);

    CheckProperty(&AdapterObject, StorageAdapterProperty, "adapter");
    CheckProperty(&UnitObject, StorageDeviceProperty, "device");
    HOST_CHECK_MSG(Assertions == 0, "%u assertions failed", (unsigned)Assertions);
    return HOST_CHECK_DONE();
}
