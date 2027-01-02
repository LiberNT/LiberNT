/*
 * PROJECT:     ReactOS ATA Port Driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     SCSI I/O queue and requests handling
 * COPYRIGHT:   Copyright 2026 Dmitry Borisov <di.sean@protonmail.com>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "ataqueue.h"

/* FUNCTIONS ******************************************************************/

/* One class driver has the device at a time. It gets the device object, to which it sends its requests */
static
DECLSPEC_NOINLINE_FROM_NOT_PAGED
CODE_SEG("PAGE")
NTSTATUS
AtaScsiClaim(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    BOOLEAN Claim = Srb->Function == SRB_FUNCTION_CLAIM_DEVICE;

    PAGED_CODE();

    if (Claim && DevExt->DeviceClaimed)
    {
        Srb->SrbStatus = SRB_STATUS_BUSY;
        return STATUS_DEVICE_BUSY;
    }

    DevExt->DeviceClaimed = Claim;
    if (Claim)
        Srb->DataBuffer = DevExt->Common.Self;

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
        AtaDevCompleteIrp(&DevExt->Device, Irp, Status, IO_NO_INCREMENT);

    return STATUS_PENDING;
}

static
DECLSPEC_NOINLINE_FROM_NOT_PAGED
CODE_SEG("PAGE")
NTSTATUS
AtaScsiIoControl(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Request)
{
    PSRB_IO_CONTROL Control = Request->DataBuffer;

    PAGED_CODE();

    switch (Control->ControlCode)
    {
        case IOCTL_SCSI_MINIPORT_SMART_VERSION:
            return AtaPdoHandleMiniportSmartVersion(DevExt, Request);

        case IOCTL_SCSI_MINIPORT_IDENTIFY:
            return AtaPdoHandleMiniportIdentify(DevExt, Request);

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
            return AtaScsiSubmit(DevExt, Irp, Request);

        default:
            Request->SrbStatus = SRB_STATUS_INVALID_REQUEST;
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

    AtaDevQuiesce(&DevExt->Device, Srb);
    return STATUS_PENDING;
}

/* A class driver locks the queue for a while. An error freezes it until the class driver has dealt with that */
static
NTSTATUS
AtaScsiControlQueue(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PSCSI_REQUEST_BLOCK Srb)
{
    if (Srb->Function == SRB_FUNCTION_FLUSH_QUEUE)
        AtaDevAbortWaiting(&DevExt->Device);

    if (Srb->Function == SRB_FUNCTION_LOCK_QUEUE)
        AtaReqFreezeQueue(DevExt, QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    else if (Srb->Function == SRB_FUNCTION_UNLOCK_QUEUE)
        AtaDevThaw(&DevExt->Device, QUEUE_FLAG_FROZEN_QUEUE_LOCK);
    else
        AtaDevThaw(&DevExt->Device, QUEUE_FLAG_FROZEN_QUEUE_FREEZE);

    Srb->SrbStatus = SRB_STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static
NTSTATUS
AtaScsiExecute(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Request)
{
    switch (Request->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_SHUTDOWN:
            return AtaScsiSubmit(DevExt, Irp, Request);

        case SRB_FUNCTION_IO_CONTROL:
            return AtaScsiIoControl(DevExt, Irp, Request);

        case SRB_FUNCTION_CLAIM_DEVICE:
        case SRB_FUNCTION_RELEASE_DEVICE:
            return AtaScsiClaim(DevExt, Request);

        case SRB_FUNCTION_LOCK_QUEUE:
        case SRB_FUNCTION_UNLOCK_QUEUE:
        case SRB_FUNCTION_FLUSH_QUEUE:
        case SRB_FUNCTION_RELEASE_QUEUE:
            return AtaScsiControlQueue(DevExt, Request);

        case SRB_FUNCTION_QUIESCE_DEVICE:
            return AtaScsiQuiesce(DevExt, Irp, Request);

        default:
            Request->SrbStatus = SRB_STATUS_INVALID_REQUEST;
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static
NTSTATUS
AtaScsiFail(
    _In_ PIRP Irp,
    _In_ PSCSI_REQUEST_BLOCK Request)
{
    Request->SrbStatus = SRB_STATUS_NO_DEVICE;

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
        AtaDevCompleteIrp(&DevExt->Device, Irp, Status, IO_NO_INCREMENT);

    return Status;
}
