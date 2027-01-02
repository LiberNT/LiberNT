/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The dump pointers of a SCSI adapter go to kernel callers only, with every member set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/ioctl.c"
#include <hostrt.h>
#include <string.h>

static SCSI_PORT_DEVICE_EXTENSION Adapter;
static DEVICE_OBJECT AdapterObject;
static UCHAR Buffer[sizeof(DUMP_POINTERS) + 16];
static ULONG_PTR Information;

static NTSTATUS Send(KPROCESSOR_MODE Mode, ULONG Length)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    memset(Buffer, 0xa5, sizeof(Buffer));
    Irp->RequestorMode = Mode;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = &AdapterObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_SCSI_GET_DUMP_POINTERS;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    Status = ScsiPortDeviceControl(&AdapterObject, Irp);
    Information = NT_ERROR(Status) ? 0 : Irp->IoStatus.Information;
    return Status;
}

static ULONG Written(VOID)
{
    ULONG Index, Count = 0;

    for (Index = 0; Index < sizeof(Buffer); Index++)
        Count += Buffer[Index] != 0xa5;
    return Count;
}

int main(void)
{
    DUMP_POINTERS Expected;
    NTSTATUS Status;

    AdapterObject.DeviceExtension = &Adapter;
    Adapter.Common.IsFDO = TRUE;
    memset(&Expected, 0, sizeof(Expected));
    Expected.DeviceObject = &AdapterObject;

    Status = Send(UserMode, sizeof(DUMP_POINTERS));
    HOST_CHECK_MSG(Status == STATUS_ACCESS_DENIED, "user mode: status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Written() == 0, "user mode: %u bytes were written", (unsigned)Written());

    Status = Send(KernelMode, sizeof(DUMP_POINTERS) - 1);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "short buffer: status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Written() == 0, "short buffer: %u bytes were written", (unsigned)Written());

    Status = Send(KernelMode, sizeof(DUMP_POINTERS));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "kernel mode: status %#x", (unsigned)Status);
    HOST_CHECK(Information == sizeof(DUMP_POINTERS));
    HOST_CHECK_MSG(memcmp(Buffer, &Expected, sizeof(Expected)) == 0, "kernel mode: a member was not set");
    HOST_CHECK(Buffer[sizeof(DUMP_POINTERS)] == 0xa5);
    return HOST_CHECK_DONE();
}
