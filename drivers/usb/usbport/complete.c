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

/* A read that reports no data can have written some, so all of the buffer is flushed then */
static
ULONG
USBPORT_GetFlushLength(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    if (!Transfer->CompletedTransferLen && Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE)
        return Transfer->TransferParameters.TransferBufferLength;

    return Transfer->CompletedTransferLen;
}

static
VOID
USBPORT_UnmapTransfer(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PDMA_ADAPTER DmaAdapter = FdoExtension->DmaAdapter;
    KIRQL OldIrql;

    DmaAdapter->DmaOperations->FlushAdapterBuffers(DmaAdapter,
                                                   Transfer->TransferBufferMDL,
                                                   Transfer->MapRegisterBase,
                                                   MmGetMdlVirtualAddress(Transfer->TransferBufferMDL),
                                                   USBPORT_GetFlushLength(Transfer),
                                                   Transfer->Direction == USBPORT_DMA_DIRECTION_TO_DEVICE);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    DmaAdapter->DmaOperations->FreeMapRegisters(DmaAdapter, Transfer->MapRegisterBase, Transfer->NumberOfMapRegisters);
    KeLowerIrql(OldIrql);
}

/* Gives the client its own buffer back, with what was read */
static
VOID
USBPORT_ReleaseBounceBuffer(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PURB Urb = Transfer->Urb;

    if (Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE)
    {
        RtlCopyMemory(Transfer->BounceOriginalVa,
                      (PVOID)Transfer->BounceBuffer->VirtualAddress,
                      min(USBPORT_GetFlushLength(Transfer), Transfer->BounceBufferLength));
    }

    /* FIXME: a common buffer is only to be freed at PASSIVE_LEVEL */
    USBPORT_FreeCommonBuffer(Transfer->FdoDevice, Transfer->BounceBuffer);
    IoFreeMdl(Transfer->BounceMdl);

    Urb->UrbControlTransfer.TransferBufferMDL = Transfer->BounceOriginalMdl;
    Urb->UrbControlTransfer.TransferBuffer = Transfer->BounceOriginalBuffer;
    Transfer->TransferBufferMDL = Transfer->BounceOriginalMdl;

    Transfer->BounceBuffer = NULL;
    Transfer->BounceMdl = NULL;
    Transfer->BounceOriginalMdl = NULL;
    Transfer->BounceOriginalBuffer = NULL;
    Transfer->BounceOriginalVa = NULL;
    Transfer->BounceBufferLength = 0;
    InterlockedAnd((PLONG)&Transfer->Flags, ~TRANSFER_FLAG_BOUNCE);
}

/* A client polls an interrupt pipe all the time, so the endpoint keeps the memory of a read for the next one */
static
BOOLEAN
USBPORT_IsReusable(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    return Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT &&
           Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE &&
           !(Endpoint->Flags & (ENDPOINT_FLAG_ROOTHUB_EP0 | ENDPOINT_FLAG_NUKE | ENDPOINT_FLAG_ABORTING | ENDPOINT_FLAG_CLOSED)) &&
           !(Transfer->Flags & (TRANSFER_FLAG_CANCELED | TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_DEVICE_GONE |
                                TRANSFER_FLAG_ISO | TRANSFER_FLAG_PARENT));
}

/* Returns FALSE when the endpoint does not take the transfer */
static
BOOLEAN
USBPORT_KeepTransfer(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_ENDPOINT Endpoint = Transfer->Endpoint;
    BOOLEAN IsKept;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);

    IsKept = !Endpoint->ReusableTransfer && USBPORT_IsReusable(Endpoint, Transfer);
    if (IsKept)
    {
        InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_REUSABLE);
        InterlockedAnd((PLONG)&Transfer->Flags, ~TRANSFER_FLAG_COMPLETED);
        Transfer->Irp = NULL;
        Transfer->Urb = NULL;
        Transfer->Event = NULL;
        Endpoint->ReusableTransfer = Transfer;
    }

    if (Transfer->Flags & TRANSFER_FLAG_REUSABLE)
        InterlockedExchange(&Endpoint->ReusableTransferInFlight, 0);

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return IsKept;
}

VOID
NTAPI
USBPORT_FreeReusableTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_TRANSFER Transfer;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    Transfer = Endpoint->ReusableTransfer;
    Endpoint->ReusableTransfer = NULL;
    InterlockedExchange(&Endpoint->ReusableTransferInFlight, 0);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    if (Transfer)
        ExFreePoolWithTag(Transfer, USB_PORT_TAG);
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
    PURB Urb = Transfer->Urb;
    PKEVENT Event = Transfer->Event;
    PIRP Irp = Transfer->Irp;
    NTSTATUS Status;
    KIRQL OldIrql;

    if (InterlockedCompareExchangePointer(&Urb->UrbControlTransfer.hca.Reserved8[0], NULL, Transfer) != Transfer)
        return;

    if (TransferStatus == USBD_STATUS_CANCELED && (Transfer->Flags & TRANSFER_FLAG_TIMED_OUT))
        TransferStatus = USBD_STATUS_TIMEOUT;

    Transfer->USBDStatus = TransferStatus;
    Status = USBPORT_USBDStatusToNtStatus(Urb, TransferStatus);

    /* FIXME: a control read that the device answers without data is reported as a full one */
    if (NT_SUCCESS(Status) && Urb->UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER)
        Transfer->CompletedTransferLen = USBPORT_GetFlushLength(Transfer);

    Urb->UrbControlTransfer.TransferBufferLength = Transfer->CompletedTransferLen;

    if (Transfer->Flags & TRANSFER_FLAG_DMA_MAPPED)
        USBPORT_UnmapTransfer(Transfer);

    if (Transfer->Flags & TRANSFER_FLAG_BOUNCE)
        USBPORT_ReleaseBounceBuffer(Transfer);

    if (Urb->UrbHeader.UsbdFlags & USBD_FLAG_ALLOCATED_MDL)
    {
        IoFreeMdl(Transfer->TransferBufferMDL);
        InterlockedAnd((PLONG)&Transfer->Flags, ~TRANSFER_FLAG_ALLOCATED_MDL);
    }

    Urb->UrbHeader.UsbdFlags &= ~(USBD_FLAG_ALLOCATED_MDL | USBD_FLAG_ALLOCATED_TRANSFER);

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
