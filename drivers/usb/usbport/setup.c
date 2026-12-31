/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Control requests of the port driver itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/* The transfer has a time limit, so the wait always ends */
static
USBD_STATUS
USBPORT_RunSetupRequest(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PURB Urb)
{
    USBD_STATUS Status;
    KEVENT Event;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    Status = USBPORT_AllocateTransfer(FdoDevice, Urb, DeviceHandle, NULL, &Event);
    if (!USBD_SUCCESS(Status))
    {
        Urb->UrbControlTransfer.TransferBufferLength = 0;
        return Status;
    }

    /* This hold ends when the transfer is mapped */
    InterlockedIncrement(&DeviceHandle->DeviceHandleLock);
    USBPORT_QueueTransferUrb(Urb);

    KeWaitForSingleObject(&Event, Suspended, KernelMode, FALSE, NULL);

    return Urb->UrbHeader.Status;
}

/* Buffer has Length bytes of nonpaged memory. A device may send less, TransferredLength says how much it was. */
NTSTATUS
NTAPI
USBPORT_SendSetupPacket(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSB_DEFAULT_PIPE_SETUP_PACKET SetupPacket,
    _Inout_updates_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _Out_opt_ PULONG TransferredLength,
    _Out_opt_ PUSBD_STATUS UsbdStatus)
{
    USBD_STATUS Status = USBD_STATUS_INSUFFICIENT_RESOURCES;
    struct _URB_CONTROL_TRANSFER *Request;

    if (TransferredLength)
        *TransferredLength = 0;

    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), USB_PORT_TAG);
    if (Request)
    {
        RtlZeroMemory(Request, sizeof(*Request));
        Request->Hdr.Length = sizeof(*Request);
        Request->Hdr.Function = URB_FUNCTION_CONTROL_TRANSFER;
        Request->Hdr.UsbdDeviceHandle = DeviceHandle;
        Request->PipeHandle = &DeviceHandle->PipeHandle;
        Request->TransferFlags = USBD_SHORT_TRANSFER_OK;
        if (SetupPacket->bmRequestType.Dir == BMREQUEST_DEVICE_TO_HOST)
            Request->TransferFlags |= USBD_TRANSFER_DIRECTION_IN;
        Request->TransferBuffer = Buffer;
        Request->TransferBufferLength = Length;
        RtlCopyMemory(Request->SetupPacket, SetupPacket, sizeof(*SetupPacket));

        /* It is freed together with the transfer */
        if (Length)
            Request->TransferBufferMDL = IoAllocateMdl(Buffer, Length, FALSE, FALSE, NULL);

        if (Request->TransferBufferMDL)
        {
            MmBuildMdlForNonPagedPool(Request->TransferBufferMDL);
            Request->Hdr.UsbdFlags |= USBD_FLAG_ALLOCATED_MDL;
        }

        if (!Length || Request->TransferBufferMDL)
        {
            Status = USBPORT_RunSetupRequest(FdoDevice, DeviceHandle, (PURB)Request);

            if (TransferredLength)
                *TransferredLength = min(Request->TransferBufferLength, Length);
        }

        ExFreePoolWithTag(Request, USB_PORT_TAG);
    }

    if (UsbdStatus)
        *UsbdStatus = Status;

    return USBPORT_USBDStatusToNtStatus(NULL, Status);
}

/* Length is the size of the buffer, it becomes the size of what the device has sent */
NTSTATUS
NTAPI
USBPORT_GetUsbDescriptor(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ UCHAR Type,
    _Out_writes_bytes_(*Length) PVOID Buffer,
    _Inout_ PULONG Length)
{
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    SetupPacket.bmRequestType.Dir = BMREQUEST_DEVICE_TO_HOST;
    SetupPacket.bRequest = USB_REQUEST_GET_DESCRIPTOR;
    SetupPacket.wValue.HiByte = Type;
    SetupPacket.wLength = (USHORT)min(*Length, MAXUSHORT);

    return USBPORT_SendSetupPacket(DeviceHandle, FdoDevice, &SetupPacket, Buffer, SetupPacket.wLength, Length, NULL);
}
