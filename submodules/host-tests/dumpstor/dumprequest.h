/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The crash dump interface of a storage driver goes to kernel callers only
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostrt.h>
#include <string.h>

static NTSTATUS SendDumpRequest(PDRIVER_DISPATCH Dispatch, PDEVICE_OBJECT Device, KPROCESSOR_MODE Mode, ULONG Length)
{
    static ROS_STORAGE_DUMP_INTERFACE Interface;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack;

    memset(&Interface, 0, sizeof(Interface));
    Irp->RequestorMode = Mode;
    Irp->AssociatedIrp.SystemBuffer = &Interface;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->DeviceObject = Device;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_REACTOS_STORAGE_GET_DUMP_INTERFACE;
    Stack->Parameters.DeviceIoControl.InputBufferLength = Length;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    return Dispatch(Device, Irp);
}

static int CheckDumpRequest(PDRIVER_DISPATCH Dispatch, PDEVICE_OBJECT Device, NTSTATUS KernelStatus)
{
    NTSTATUS Status;

    Status = SendDumpRequest(Dispatch, Device, UserMode, sizeof(ROS_STORAGE_DUMP_INTERFACE));
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "user mode: status %#x", (unsigned)Status);
    Status = SendDumpRequest(Dispatch, Device, UserMode, 1);
    HOST_CHECK_MSG(Status == STATUS_INVALID_DEVICE_REQUEST, "user mode, one byte: status %#x", (unsigned)Status);
    Status = SendDumpRequest(Dispatch, Device, KernelMode, sizeof(ROS_STORAGE_DUMP_INTERFACE));
    HOST_CHECK_MSG(Status == KernelStatus, "kernel mode: status %#x", (unsigned)Status);
    Status = SendDumpRequest(Dispatch, Device, KernelMode, 1);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL, "kernel mode, one byte: status %#x", (unsigned)Status);
    return HOST_CHECK_DONE();
}
