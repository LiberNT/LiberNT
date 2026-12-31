/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests for a pipe without data: abort, reset and the end of a halt, and the number of the frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

/*
 * The client may be told about a transfer that is still on the list, so only one that has not ended keeps the pipe from
 * being reset.
 */
static
BOOLEAN
USBPORT_HasUnfinishedTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PLIST_ENTRY Entry;

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        if (!(CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink)->Flags & TRANSFER_FLAG_COMPLETED))
            return TRUE;
    }

    return FALSE;
}

static
USBD_STATUS
USBPORT_ResetEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ BOOLEAN IsToggleReset)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    USBD_STATUS Status = USBD_STATUS_ERROR_BUSY;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);

    if (!USBPORT_HasUnfinishedTransfer(Endpoint))
    {
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_QUEUENE_EMPTY);

        /* An endpoint that is lost begins anew when the miniport opens it again */
        KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
        if (!USBPORT_IsEndpointLost(Endpoint))
        {
            if (IsToggleReset)
                Packet->SetEndpointDataToggle(FdoExtension->MiniPortExt, Endpoint + 1, 0);
            Packet->SetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_RUN);
        }
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

        Status = USBD_STATUS_SUCCESS;
    }

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return Status;
}

static
USBD_STATUS
USBPORT_ClearHalt(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    USBD_STATUS Status;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    SetupPacket.bmRequestType.Recipient = BMREQUEST_TO_ENDPOINT;
    SetupPacket.bRequest = USB_REQUEST_CLEAR_FEATURE;
    SetupPacket.wIndex.W = Endpoint->EndpointProperties.EndpointAddress;

    USBPORT_SendSetupPacket(DeviceHandle, FdoDevice, &SetupPacket, NULL, 0, NULL, &Status);

    return Status;
}

/* Neither a pipe without bandwidth nor one of the root hub has an endpoint at the controller */
static
PUSBPORT_ENDPOINT
USBPORT_GetControllerEndpoint(
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    if ((PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE) ||
        (PipeHandle->Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0))
    {
        return NULL;
    }

    return PipeHandle->Endpoint;
}

/*
 * The controller comes first: an endpoint of xHCI has to be ready when the device resumes its flow control. An
 * isochronous pipe has no halt and no data toggle.
 */
USBD_STATUS
USBPORT_ResetPipeAndClearStall(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    PUSBPORT_ENDPOINT Endpoint = USBPORT_GetControllerEndpoint(PipeHandle);
    USBD_STATUS Status;
    BOOLEAN HasHalt;

    if (!Endpoint)
        return USBD_STATUS_SUCCESS;

    HasHalt = Endpoint->EndpointProperties.TransferType != USBPORT_TRANSFER_TYPE_ISOCHRONOUS;

    Status = USBPORT_ResetEndpoint(FdoDevice, Endpoint, HasHalt);
    if (USBD_SUCCESS(Status) && HasHalt)
        Status = USBPORT_ClearHalt(FdoDevice, DeviceHandle, Endpoint);

    return Status;
}

NTSTATUS
NTAPI
USBPORT_HandleResetPipeAndClearStall(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle = Urb->UrbHeader.UsbdDeviceHandle;
    PUSBPORT_PIPE_HANDLE PipeHandle = Urb->UrbPipeRequest.PipeHandle;
    USBD_STATUS Status = USBD_STATUS_INVALID_PIPE_HANDLE;

    UNREFERENCED_PARAMETER(Irp);

    if (USBPORT_ValidatePipeHandle(DeviceHandle, PipeHandle))
        Status = USBPORT_ResetPipeAndClearStall(FdoDevice, DeviceHandle, PipeHandle);

    return USBPORT_USBDStatusToNtStatus(Urb, Status);
}

NTSTATUS
NTAPI
USBPORT_HandleResetPipe(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    PUSBPORT_PIPE_HANDLE PipeHandle = Urb->UrbPipeRequest.PipeHandle;
    USBD_STATUS Status = USBD_STATUS_SUCCESS;
    PUSBPORT_ENDPOINT Endpoint;

    UNREFERENCED_PARAMETER(Irp);

    if (!USBPORT_ValidatePipeHandle(Urb->UrbHeader.UsbdDeviceHandle, PipeHandle))
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PIPE_HANDLE);

    Endpoint = USBPORT_GetControllerEndpoint(PipeHandle);
    if (Endpoint)
        Status = USBPORT_ResetEndpoint(FdoDevice, Endpoint, FALSE);

    return USBPORT_USBDStatusToNtStatus(Urb, Status);
}

NTSTATUS
NTAPI
USBPORT_HandleClearStall(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle = Urb->UrbHeader.UsbdDeviceHandle;
    PUSBPORT_PIPE_HANDLE PipeHandle = Urb->UrbPipeRequest.PipeHandle;
    USBD_STATUS Status = USBD_STATUS_SUCCESS;
    PUSBPORT_ENDPOINT Endpoint;

    UNREFERENCED_PARAMETER(Irp);

    if (!USBPORT_ValidatePipeHandle(DeviceHandle, PipeHandle))
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PIPE_HANDLE);

    Endpoint = USBPORT_GetControllerEndpoint(PipeHandle);
    if (Endpoint)
        Status = USBPORT_ClearHalt(FdoDevice, DeviceHandle, Endpoint);

    return USBPORT_USBDStatusToNtStatus(Urb, Status);
}

/* The request ends after the last transfer of the pipe, also for a pipe of the root hub */
NTSTATUS
NTAPI
USBPORT_HandleAbortPipe(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    PUSBPORT_PIPE_HANDLE PipeHandle = Urb->UrbPipeRequest.PipeHandle;

    if (!USBPORT_ValidatePipeHandle(Urb->UrbHeader.UsbdDeviceHandle, PipeHandle))
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_INVALID_PIPE_HANDLE);

    if (PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE)
        return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_SUCCESS);

    IoMarkIrpPending(Irp);
    USBPORT_AbortEndpoint(FdoDevice, PipeHandle->Endpoint, Irp);

    return STATUS_PENDING;
}

NTSTATUS
NTAPI
USBPORT_HandleGetCurrentFrame(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _Inout_ PURB Urb)
{
    UNREFERENCED_PARAMETER(Irp);

    USBPORT_GetCurrentFrame(FdoDevice->DeviceExtension, &Urb->UrbGetCurrentFrameNumber.FrameNumber);

    return USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_SUCCESS);
}
