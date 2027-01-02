/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A function of a composite device fails a device control request it does not know
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/usb/usbccgp/pdo.c"
#include <hostrt.h>

static NTSTATUS Send(UCHAR MajorFunction, NTSTATUS Initial, NTSTATUS *Final)
{
    static PDO_DEVICE_EXTENSION Extension;
    static DEVICE_OBJECT Object;
    PIRP Irp = HostAllocateIrp(2);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Object.DeviceExtension = &Extension;
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = MajorFunction;
    Irp->IoStatus.Status = Initial;
    Status = PDO_Dispatch(&Object, Irp);
    HOST_CHECK_MSG(HostCompletedIrps == Completed + 1, "completed %u times", HostCompletedIrps - Completed);
    *Final = Irp->IoStatus.Status;
    return Status;
}

int main(void)
{
    NTSTATUS Status, Final;

    Status = Send(IRP_MJ_DEVICE_CONTROL, STATUS_SUCCESS, &Final);
    HOST_CHECK_MSG(!NT_SUCCESS(Final), "an unknown request succeeded with %08x", (unsigned)Final);
    HOST_CHECK(Status == Final);

    /* A bus driver completes a WMI request it does not handle without changing its status */
    Status = Send(IRP_MJ_SYSTEM_CONTROL, STATUS_NOT_SUPPORTED, &Final);
    HOST_CHECK(Final == STATUS_NOT_SUPPORTED && Status == Final);
    return HOST_CHECK_DONE();
}
