/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     usbstor refuses on its adapter object the requests that only a disk object can serve
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbstor/disk.c"
#include "drivers/usb/usbstor/usbstor.c"
#include <hostrt.h>
#include <string.h>

static FDO_DEVICE_EXTENSION Fdo;
static PDO_DEVICE_EXTENSION Pdo;
static DEVICE_OBJECT FdoObject, PdoObject;
static ULONG Assertions, PassThroughs, Queued;
static ULONG_PTR Information;

VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    fprintf(stderr, "ASSERT(%s)\n", (PCSTR)FailedAssertion);
    Assertions++;
}

NTSTATUS SptiHandleScsiPassthru(PDEVICE_OBJECT DeviceObject, PIRP Irp, ULONG MaximumTransferLength, ULONG MaximumPhysicalPages)
{
    PassThroughs++;
    return STATUS_SUCCESS;
}

BOOLEAN USBSTOR_QueueAddIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Queued++;
    return TRUE;
}

static NTSTATUS Send(PDEVICE_OBJECT Device, UCHAR Major, ULONG Code, PVOID Buffer, ULONG Length)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Irp->AssociatedIrp.SystemBuffer = Buffer;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = Major;
    Stack->DeviceObject = Device;
    if (Major == IRP_MJ_SCSI)
    {
        Stack->Parameters.Others.Argument1 = Buffer;
        Status = USBSTOR_DispatchScsi(Device, Irp);
    }
    else
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = Code;
        Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
        Status = USBSTOR_DispatchDeviceControl(Device, Irp);
    }
    Information = Irp->IoStatus.Information;
    HOST_CHECK_MSG(HostCompletedIrps - Completed == (Status != STATUS_PENDING), "major %u, code %#x: completed %u times",
                   Major, (unsigned)Code, (unsigned)(HostCompletedIrps - Completed));
    return Status;
}

int main(void)
{
    static const ULONG DiskCodes[] = { IOCTL_SCSI_PASS_THROUGH, IOCTL_SCSI_PASS_THROUGH_DIRECT, IOCTL_SCSI_GET_INQUIRY_DATA, IOCTL_SCSI_GET_ADDRESS };
    static const UCHAR Functions[] = { SRB_FUNCTION_EXECUTE_SCSI, SRB_FUNCTION_CLAIM_DEVICE, SRB_FUNCTION_RELEASE_DEVICE, SRB_FUNCTION_RELEASE_QUEUE, SRB_FUNCTION_FLUSH };
    union { UCHAR Bytes[512]; STORAGE_PROPERTY_QUERY Query; SCSI_REQUEST_BLOCK Srb; } Buffer;
    static FDO_DEVICE_EXTENSION Before;
    ULONG i;
    NTSTATUS Status;

    FdoObject.DeviceExtension = &Fdo;
    Fdo.Common.IsFDO = TRUE;
    Fdo.FunctionalDeviceObject = &FdoObject;
    Fdo.MaxTransferLength = USBSTOR_USB2_MAX_TRANSFER_LENGTH;
    PdoObject.DeviceExtension = &Pdo;
    Pdo.LowerDeviceObject = &FdoObject;
    IoInitializeRemoveLock(&Pdo.RemoveLock, USB_STOR_TAG, 0, 0);
    Before = Fdo;

    for (i = 0; i < RTL_NUMBER_OF(DiskCodes); i++)
    {
        memset(&Buffer, 0, sizeof(Buffer));
        Status = Send(&FdoObject, IRP_MJ_DEVICE_CONTROL, DiskCodes[i], &Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "code %#x on the adapter: status %#x", (unsigned)DiskCodes[i], (unsigned)Status);
        HOST_CHECK(Information == 0);
        Status = Send(&PdoObject, IRP_MJ_DEVICE_CONTROL, DiskCodes[i], &Buffer, sizeof(Buffer));
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "code %#x on the disk: status %#x", (unsigned)DiskCodes[i], (unsigned)Status);
    }
    HOST_CHECK_MSG(PassThroughs == 2, "%u pass-through requests ran", (unsigned)PassThroughs);

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Query.PropertyId = StorageDeviceProperty;
    Status = Send(&FdoObject, IRP_MJ_DEVICE_CONTROL, IOCTL_STORAGE_QUERY_PROPERTY, &Buffer, sizeof(Buffer));
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "device property on the adapter: status %#x", (unsigned)Status);
    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Query.PropertyId = StorageAdapterProperty;
    Status = Send(&FdoObject, IRP_MJ_DEVICE_CONTROL, IOCTL_STORAGE_QUERY_PROPERTY, &Buffer, sizeof(Buffer));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "adapter property on the adapter: status %#x", (unsigned)Status);

    for (i = 0; i < RTL_NUMBER_OF(Functions); i++)
    {
        memset(&Buffer, 0, sizeof(Buffer));
        Buffer.Srb.Length = sizeof(Buffer.Srb);
        Buffer.Srb.Function = Functions[i];
        Status = Send(&FdoObject, IRP_MJ_SCSI, 0, &Buffer, 0);
        HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "SRB function %u on the adapter: status %#x", Functions[i], (unsigned)Status);
    }
    HOST_CHECK_MSG(Queued == 0, "%u requests were queued", (unsigned)Queued);

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Srb.Function = SRB_FUNCTION_EXECUTE_SCSI;
    Buffer.Srb.SrbFlags = SRB_FLAGS_NO_DATA_TRANSFER;
    Status = Send(&PdoObject, IRP_MJ_SCSI, 0, &Buffer, 0);
    HOST_CHECK_MSG(Status == STATUS_PENDING && Queued == 1, "command on the disk: status %#x, %u queued", (unsigned)Status, (unsigned)Queued);

    HOST_CHECK(memcmp(&Fdo, &Before, sizeof(Fdo)) == 0);
    HOST_CHECK_MSG(Assertions == 0, "%u assertions failed", (unsigned)Assertions);
    return HOST_CHECK_DONE();
}
