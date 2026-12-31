/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The memory of a transfer: how it is made for a request and what an interrupt endpoint keeps of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* The structure has the elements of a short buffer, a longer one continues behind it */
static
SIZE_T
USBPORT_GetPortTransferLength(
    _In_ PURB Urb)
{
    struct _URB_CONTROL_TRANSFER *Request = &Urb->UrbControlTransfer;
    ULONG PageCount;

    if (!Request->TransferBufferLength || !Request->TransferBufferMDL)
        return sizeof(USBPORT_TRANSFER);

    PageCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Request->TransferBufferMDL),
                                               Request->TransferBufferLength);

    return max(sizeof(USBPORT_TRANSFER),
               FIELD_OFFSET(USBPORT_TRANSFER, SgList.SgElement) + PageCount * sizeof(USBPORT_SCATTER_GATHER_ELEMENT));
}

static
PUSBPORT_TRANSFER
USBPORT_TakeReusableTransfer(
    _Inout_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_TRANSFER Transfer;
    KIRQL OldIrql;

    if (Endpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_INTERRUPT)
        return NULL;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    Transfer = Endpoint->ReusableTransfer;
    Endpoint->ReusableTransfer = NULL;
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return Transfer;
}

VOID
NTAPI
USBPORT_FreeReusableTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_TRANSFER Transfer = USBPORT_TakeReusableTransfer(Endpoint);

    if (Transfer)
        ExFreePoolWithTag(Transfer, USB_PORT_TAG);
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
           !(Transfer->Flags & TRANSFER_FLAG_PARENT) &&
           !(Endpoint->Flags & (ENDPOINT_FLAG_NUKE | ENDPOINT_FLAG_ABORTING | ENDPOINT_FLAG_CLOSED));
}

/* Returns FALSE when the endpoint does not take the transfer */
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
        Endpoint->ReusableTransfer = Transfer;

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return IsKept;
}

/* The client gets its request back without what the driver has put into it */
VOID
USBPORT_ReleaseUrb(
    _Inout_ PURB Urb)
{
    if (Urb->UrbHeader.UsbdFlags & USBD_FLAG_ALLOCATED_MDL)
    {
        IoFreeMdl(Urb->UrbControlTransfer.TransferBufferMDL);
        Urb->UrbControlTransfer.TransferBufferMDL = NULL;
    }

    Urb->UrbHeader.UsbdFlags &= ~(USBD_FLAG_ALLOCATED_MDL | USBD_FLAG_ALLOCATED_TRANSFER);
}

/* For a request that is not queued */
VOID
USBPORT_DiscardTransfer(
    _Inout_ PURB Urb)
{
    PUSBPORT_TRANSFER Transfer;

    if (Urb->UrbHeader.UsbdFlags & USBD_FLAG_ALLOCATED_TRANSFER)
    {
        Transfer = Urb->UrbControlTransfer.hca.Reserved8[0];
        Urb->UrbControlTransfer.hca.Reserved8[0] = NULL;

        USBPORT_ReleaseBounceBuffer(Transfer, 0);
        ExFreePoolWithTag(Transfer, USB_PORT_TAG);
    }

    USBPORT_ReleaseUrb(Urb);
}

/*
 * All transfer requests start with the same members. A request that gets no transfer loses its MDL too when the driver
 * has made that.
 */
USBD_STATUS
NTAPI
USBPORT_AllocateTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PURB Urb,
    _In_opt_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_opt_ PIRP Irp,
    _In_opt_ PRKEVENT Event)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    struct _URB_CONTROL_TRANSFER *Request = &Urb->UrbControlTransfer;
    PUSBPORT_PIPE_HANDLE PipeHandle = Request->PipeHandle;
    PUSBPORT_ENDPOINT Endpoint = PipeHandle->Endpoint;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    BOOLEAN IsIso = Urb->UrbHeader.Function == URB_FUNCTION_ISOCH_TRANSFER;
    SIZE_T PortLength = USBPORT_GetPortTransferLength(Urb);
    SIZE_T IsoOffset = PortLength;
    PUSBPORT_TRANSFER Transfer;
    SIZE_T FullLength;

    UNREFERENCED_PARAMETER(DeviceHandle);

    if (IsIso)
        PortLength += USBPORT_ISO_BLOCK_SIZE((SIZE_T)Urb->UrbIsochronousTransfer.NumberOfPackets);

    FullLength = PortLength + sizeof(USBPORT_MINIPORT_TRANSFER_HEADER) +
                 FdoExtension->MiniPortInterface->Packet.MiniPortTransferSize;

    Transfer = USBPORT_TakeReusableTransfer(Endpoint);
    if (Transfer && Transfer->FullTransferLength < FullLength)
    {
        ExFreePoolWithTag(Transfer, USB_PORT_TAG);
        Transfer = NULL;
    }

    if (Transfer)
        FullLength = Transfer->FullTransferLength;
    else
        Transfer = ExAllocatePoolWithTag(NonPagedPool, FullLength, USB_PORT_TAG);

    if (!Transfer)
    {
        USBPORT_ReleaseUrb(Urb);
        return USBD_STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(Transfer, FullLength);

    Transfer->Irp = Irp;
    Transfer->Urb = Urb;
    Transfer->Event = Event;
    Transfer->Endpoint = Endpoint;
    Transfer->FdoDevice = FdoDevice;
    Transfer->ParentTransfer = Transfer;
    Transfer->PortTransferLength = PortLength;
    Transfer->FullTransferLength = FullLength;
    Transfer->TransferBufferMDL = Request->TransferBufferMDL;
    Transfer->Direction = Request->TransferFlags & USBD_TRANSFER_DIRECTION_IN ? USBPORT_DMA_DIRECTION_FROM_DEVICE
                                                                              : USBPORT_DMA_DIRECTION_TO_DEVICE;
    KeInitializeSpinLock(&Transfer->TransferSpinLock);
    InitializeListHead(&Transfer->DoubleBufferList);
    USBPORT_InitializeMiniportTransfer(Transfer);

    Transfer->TransferParameters.TransferFlags = Request->TransferFlags;
    Transfer->TransferParameters.TransferBufferLength = Request->TransferBufferLength;
    Transfer->TransferParameters.TransferCounter = InterlockedIncrement(&FdoExtension->TransferCounter);

    if (Properties->TransferType == USBPORT_TRANSFER_TYPE_BULK && Properties->DeviceSpeed == UsbSuperSpeed)
        Transfer->TransferParameters.Reserved2 = PipeHandle->StreamId;

    if ((Request->TransferFlags & USBD_DEFAULT_PIPE_TRANSFER) || Urb->UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER)
        Transfer->TimeOut = USBPORT_CONTROL_TRANSFER_TIMEOUT;

    if (IsIso)
    {
        Transfer->Flags = TRANSFER_FLAG_ISO;
        Transfer->Period = Properties->Period;
        Transfer->IsoBlockPtr = (PVOID)((PUCHAR)Transfer + IsoOffset);
    }

    if (!USBPORT_SetUpBounceBuffer(Transfer))
    {
        ExFreePoolWithTag(Transfer, USB_PORT_TAG);
        USBPORT_ReleaseUrb(Urb);
        return USBD_STATUS_INSUFFICIENT_RESOURCES;
    }

    Request->hca.Reserved8[0] = Transfer;
    Urb->UrbHeader.UsbdFlags |= USBD_FLAG_ALLOCATED_TRANSFER;

    return USBD_STATUS_SUCCESS;
}
