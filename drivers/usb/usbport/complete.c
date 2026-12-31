/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of a request: its buffer goes back to the client, then the request itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

NTSTATUS
NTAPI
USBPORT_USBDStatusToNtStatus(
    _Inout_opt_ PURB Urb,
    _In_ USBD_STATUS USBDStatus)
{
    if (Urb)
        Urb->UrbHeader.Status = USBDStatus;

    switch (USBDStatus)
    {
        case USBD_STATUS_INVALID_URB_FUNCTION:
        case USBD_STATUS_INVALID_PARAMETER:
        case USBD_STATUS_INVALID_PIPE_HANDLE:
        case USBD_STATUS_BAD_START_FRAME:
            return STATUS_INVALID_PARAMETER;

        case USBD_STATUS_NOT_SUPPORTED:
            return STATUS_NOT_SUPPORTED;

        case USBD_STATUS_INSUFFICIENT_RESOURCES:
            return STATUS_INSUFFICIENT_RESOURCES;

        case USBD_STATUS_DEVICE_GONE:
            return STATUS_DEVICE_NOT_CONNECTED;

        case USBD_STATUS_CANCELED:
            return STATUS_CANCELLED;

        default:
            return USBD_ERROR(USBDStatus) ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    }
}

/* A read that reports no data can have written some, and between isochronous packets there are gaps */
static
ULONG
USBPORT_GetFlushLength(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    if ((Transfer->Flags & TRANSFER_FLAG_ISO) ||
        (!Transfer->CompletedTransferLen && Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE))
    {
        return Transfer->TransferParameters.TransferBufferLength;
    }

    return Transfer->CompletedTransferLen;
}

/*
 * The transfer is on no list any more. The caller of a transfer that succeeded keeps the endpoint from being deleted;
 * after any other one the endpoint can be gone as soon as the request has ended.
 */
VOID
NTAPI
USBPORT_CompleteTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS TransferStatus)
{
    ULONG FlushLength;
    PURB Urb = Transfer->Urb;
    PKEVENT Event = Transfer->Event;
    PIRP Irp = Transfer->Irp;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (InterlockedCompareExchangePointer(&Urb->UrbControlTransfer.hca.Reserved8[0], NULL, Transfer) != Transfer)
        return;

    if (TransferStatus == USBD_STATUS_CANCELED && (Transfer->Flags & TRANSFER_FLAG_TIMED_OUT))
        TransferStatus = USBD_STATUS_TIMEOUT;

    if (Transfer->Flags & TRANSFER_FLAG_ISO)
        TransferStatus = USBPORT_EndIsoTransfer(Transfer, TransferStatus);

    FlushLength = USBPORT_GetFlushLength(Transfer);
    Transfer->USBDStatus = TransferStatus;
    Status = USBPORT_USBDStatusToNtStatus(Urb, TransferStatus);

    /* FIXME: a control read that the device answers without data is reported as a full one */
    if (NT_SUCCESS(Status) && Urb->UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER)
        Transfer->CompletedTransferLen = FlushLength;

    Urb->UrbControlTransfer.TransferBufferLength = Transfer->CompletedTransferLen;

    USBPORT_UnmapTransfer(Transfer, FlushLength);
    USBPORT_ReleaseBounceBuffer(Transfer, FlushLength);
    USBPORT_ReleaseUrb(Urb);

    if (Irp)
    {
        if (!NT_SUCCESS(Status))
            USBPORT_DumpingURB(Urb);

        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;

        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        KeLowerIrql(OldIrql);
    }

    if (Event)
        KeSetEvent(Event, EVENT_INCREMENT, FALSE);

    if (!NT_SUCCESS(Status) || !USBPORT_KeepTransfer(Transfer))
        ExFreePoolWithTag(Transfer, USB_PORT_TAG);
}
