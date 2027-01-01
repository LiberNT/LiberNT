/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power requests
 * COPYRIGHT:   Copyright 2023 Dmitry Borisov <di.sean@protonmail.com>
 *              Copyright 2026 LiberNT
 */

#include "channels.h"

/* The driver has nothing to do for them: the PCI bus switches the controller, and a channel has no power of its own */
NTSTATUS
NTAPI
PciIdeXDispatchPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PCOMMON_DEVICE_EXTENSION Device = DeviceObject->DeviceExtension;
    UCHAR Request = IoGetCurrentIrpStackLocation(Irp)->MinorFunction;
    NTSTATUS Status = IoAcquireRemoveLock(&Device->Users, Irp);

    PoStartNextPowerIrp(Irp);

    if (!NT_SUCCESS(Status))
        return PciIdeXCompleteIrp(Irp, Status);

    if (IS_FDO(Device))
    {
        IoSkipCurrentIrpStackLocation(Irp);
        Status = PoCallDriver(Device->LowerDeviceObject, Irp);
    }
    else
    {
        BOOLEAN IsKnown = Request == IRP_MN_QUERY_POWER || Request == IRP_MN_SET_POWER;

        Status = PciIdeXCompleteIrp(Irp, IsKnown ? STATUS_SUCCESS : Irp->IoStatus.Status);
    }

    IoReleaseRemoveLock(&Device->Users, Irp);
    return Status;
}
