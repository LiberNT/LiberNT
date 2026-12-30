/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the class drivers ask of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

/* FUNCTIONS ******************************************************************/

static
DECLSPEC_NOINLINE_FROM_NOT_PAGED
CODE_SEG("PAGE")
NTSTATUS
AtaScsiClaimDevice(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PAGED_CODE();

    if (DevExt->DeviceClaimed)
    {
        Srb->SrbStatus = SRB_STATUS_BUSY;
        return STATUS_DEVICE_BUSY;
    }

    DevExt->DeviceClaimed = TRUE;

    Srb->DataBuffer = DevExt->Common.Self;
    Srb->SrbStatus = SRB_STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static
DECLSPEC_NOINLINE_FROM_NOT_PAGED
CODE_SEG("PAGE")
NTSTATUS
AtaScsiReleaseDevice(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PAGED_CODE();

    DevExt->DeviceClaimed = FALSE;

    Srb->SrbStatus = SRB_STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaScsiSubmit(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    ATA_SCSI_ADDRESS Address = DevExt->Device.AtaScsiAddress;
    NTSTATUS Status;

    Srb->PathId = Address.PathId;
    Srb->TargetId = Address.TargetId;
    Srb->Lun = Address.Lun;
    Srb->SrbExtension = NULL;

    IoMarkIrpPending(Irp);

    Status = AtaDevSubmitSrb(&DevExt->Device, Srb);
    if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    return STATUS_PENDING;
}

static
DECLSPEC_NOINLINE_FROM_NOT_PAGED
CODE_SEG("PAGE")
NTSTATUS
AtaScsiIoControl(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PSRB_IO_CONTROL Control = Srb->DataBuffer;

    PAGED_CODE();

    switch (Control->ControlCode)
    {
        case IOCTL_SCSI_MINIPORT_SMART_VERSION:
            return AtaPdoHandleMiniportSmartVersion(DevExt, Srb);

        case IOCTL_SCSI_MINIPORT_IDENTIFY:
            return AtaPdoHandleMiniportIdentify(DevExt, Srb);

        case IOCTL_SCSI_MINIPORT_READ_SMART_ATTRIBS:
        case IOCTL_SCSI_MINIPORT_READ_SMART_THRESHOLDS:
        case IOCTL_SCSI_MINIPORT_ENABLE_SMART:
        case IOCTL_SCSI_MINIPORT_DISABLE_SMART:
        case IOCTL_SCSI_MINIPORT_RETURN_STATUS:
        case IOCTL_SCSI_MINIPORT_ENABLE_DISABLE_AUTOSAVE:
        case IOCTL_SCSI_MINIPORT_SAVE_ATTRIBUTE_VALUES:
        case IOCTL_SCSI_MINIPORT_EXECUTE_OFFLINE_DIAGS:
        case IOCTL_SCSI_MINIPORT_ENABLE_DISABLE_AUTO_OFFLINE:
        case IOCTL_SCSI_MINIPORT_READ_SMART_LOG:
        case IOCTL_SCSI_MINIPORT_WRITE_SMART_LOG:
            return AtaScsiSubmit(DevExt, Irp, Srb);

        default:
            Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static
NTSTATUS
AtaScsiQuiesce(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    ASSERT(DevExt->Device.QueueFlags & QUEUE_FLAG_FROZEN_QUEUE_LOCK);

    Srb->SrbStatus = SRB_STATUS_PENDING;
    IoMarkIrpPending(Irp);

    AtaReqWaitForOutstandingIoToComplete(&DevExt->Device, Srb);
    return STATUS_PENDING;
}

static
NTSTATUS
AtaScsiThaw(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PSCSI_REQUEST_BLOCK Srb,
    _In_ ULONG ReasonFlags)
{
    AtaReqThawQueue(DevExt, ReasonFlags);

    Srb->SrbStatus = SRB_STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaScsiExecute(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    switch (Srb->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_SHUTDOWN:
            return AtaScsiSubmit(DevExt, Irp, Srb);

        case SRB_FUNCTION_IO_CONTROL:
            return AtaScsiIoControl(DevExt, Irp, Srb);

        case SRB_FUNCTION_CLAIM_DEVICE:
            return AtaScsiClaimDevice(DevExt, Srb);

        case SRB_FUNCTION_RELEASE_DEVICE:
            return AtaScsiReleaseDevice(DevExt, Srb);

        case SRB_FUNCTION_LOCK_QUEUE:
            AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_QUEUE_LOCK);
            Srb->SrbStatus = SRB_STATUS_SUCCESS;
            return STATUS_SUCCESS;

        case SRB_FUNCTION_UNLOCK_QUEUE:
            return AtaScsiThaw(DevExt, Srb, QUEUE_FLAG_FROZEN_QUEUE_LOCK);

        case SRB_FUNCTION_QUIESCE_DEVICE:
            return AtaScsiQuiesce(DevExt, Irp, Srb);

        case SRB_FUNCTION_FLUSH_QUEUE:
            AtaReqFlushDeviceQueue(&DevExt->Device);
            return AtaScsiThaw(DevExt, Srb, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);

        case SRB_FUNCTION_RELEASE_QUEUE:
            return AtaScsiThaw(DevExt, Srb, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);

        default:
            Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static
NTSTATUS
AtaScsiFail(
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Srb)
{
    Srb->SrbStatus = SRB_STATUS_NO_DEVICE;

    Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NO_SUCH_DEVICE;
}

NTSTATUS
NTAPI
AtaDispatchScsi(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PATAPORT_DEVICE_EXTENSION DevExt = DeviceObject->DeviceExtension;
    PSCSI_REQUEST_BLOCK Srb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb;
    NTSTATUS Status;

    ASSERT(Srb && Srb->OriginalRequest == Irp);

    if (IS_FDO(DevExt))
        return AtaScsiFail(Irp, Srb);

    if (!NT_SUCCESS(IoAcquireRemoveLock(&DevExt->Common.RemoveLock, Irp)))
        return AtaScsiFail(Irp, Srb);

    Status = AtaScsiExecute(DevExt, Irp, Srb);
    if (Status != STATUS_PENDING)
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    IoReleaseRemoveLock(&DevExt->Common.RemoveLock, Irp);
    return Status;
}
