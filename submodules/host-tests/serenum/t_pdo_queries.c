/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check completion of optional PnP requests on a serial child
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/serial/serenum/serenum.h"
#include <hostrt.h>

static VOID
CheckQuery(UCHAR Minor, NTSTATUS Status, ULONG_PTR Information)
{
    PDO_DEVICE_EXTENSION Extension = {0};
    DEVICE_OBJECT Device = {0};
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    ULONG Completed = HostCompletedIrps;

    Device.DeviceExtension = &Extension;
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    if (Minor == IRP_MN_QUERY_ID)
        Stack->Parameters.QueryId.IdType = BusQueryContainerID;
    if (Minor == IRP_MN_QUERY_DEVICE_RELATIONS)
        Stack->Parameters.QueryDeviceRelations.Type = BusRelations;
    if (Minor == IRP_MN_QUERY_DEVICE_TEXT)
        Stack->Parameters.QueryDeviceText.DeviceTextType = DeviceTextLocationInformation;

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    HOST_CHECK(SerenumPdoPnp(&Device, Irp) == Status);
    HOST_CHECK(Irp->IoStatus.Status == Status);
    HOST_CHECK(Irp->IoStatus.Information == Information);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
}

int main(void)
{
    static const UCHAR Queries[] = {
        IRP_MN_QUERY_ID, IRP_MN_QUERY_PNP_DEVICE_STATE,
        IRP_MN_QUERY_DEVICE_RELATIONS, IRP_MN_QUERY_DEVICE_TEXT
    };
    ULONG_PTR Previous = 123;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Queries); ++Index)
    {
        CheckQuery(Queries[Index], STATUS_NOT_SUPPORTED, 0);
        CheckQuery(Queries[Index], STATUS_SUCCESS, (ULONG_PTR)&Previous);
    }
    return HOST_CHECK_DONE();
}
