/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request comes to a device object, goes on to the driver below, or ends here
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A request holds its device object until it is completed. For a device that was removed it is completed at once */
FORCEINLINE
NTSTATUS
AtaIrpBegin(
    _In_ PATAPORT_COMMON_EXTENSION Common,
    _Inout_ PIRP Irp)
{
    NTSTATUS Status = IoAcquireRemoveLock(&Common->RemoveLock, Irp);

    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    return Status;
}

FORCEINLINE
NTSTATUS
AtaIrpEnd(
    _In_ PATAPORT_COMMON_EXTENSION Common,
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ CCHAR PriorityBoost)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, PriorityBoost);

    IoReleaseRemoveLock(&Common->RemoveLock, Irp);
    return Status;
}

/* Only a channel has a driver below. Power requests go the same way as all others */
FORCEINLINE
NTSTATUS
AtaIrpPassDown(
    _In_ PATAPORT_COMMON_EXTENSION Common,
    _Inout_ PIRP Irp)
{
    PDEVICE_OBJECT Lower = Common->LowerDeviceObject;
    NTSTATUS Status;

    ASSERT(IS_FDO(Common));

    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Lower, Irp);

    IoReleaseRemoveLock(&Common->RemoveLock, Irp);
    return Status;
}
