/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first requests to a device: its descriptor and its address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/* USB 2.0, 5.5.3 and USB 3.2, 8.12.2 */
#define USBPORT_MIN_CONTROL_PACKET        8
#define USBPORT_MAX_CONTROL_PACKET        64
#define USBPORT_SUPERSPEED_CONTROL_PACKET 512

/* USB 3.2, 9.6.1: bMaxPacketSize0 is an exponent */
#define USBPORT_SUPERSPEED_PACKET_EXPONENT 9

/* What a device sends in one packet of any size */
#define USBPORT_FIRST_DESCRIPTOR_LENGTH RTL_SIZEOF_THROUGH_FIELD(USB_DEVICE_DESCRIPTOR, bMaxPacketSize0)

#define USBPORT_ADDRESS_RECOVERY 10 /* ms */

/* A SuperSpeed device can need some time after it got its address */
#define USBPORT_SUPERSPEED_ATTEMPTS 3

static
ULONG
USBPORT_GetPortSpeed(
    _In_ PUSBPORT_REGISTRATION_PACKET Packet,
    _In_ USHORT PortStatus)
{
    USB_PORT_STATUS Status;

    /* The bits of a USB 3.0 port overlap those of a USB 2.0 port, so only the values that this one cannot have count */
    Status.AsUshort16 = PortStatus;
    if ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) && Status.Usb30PortStatus.NegotiatedDeviceSpeed >= 4)
        return UsbSuperSpeed;

    if (PortStatus & USB_PORT_STATUS_LOW_SPEED)
        return UsbLowSpeed;

    return PortStatus & USB_PORT_STATUS_HIGH_SPEED ? UsbHighSpeed : UsbFullSpeed;
}

/* The hub has reset the port, a miniport that keeps state for the device behind a root port follows here */
static
BOOLEAN
USBPORT_ResetInMiniport(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_opt_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT Port)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;

    if (!Packet->ResetDevice || !HubDeviceHandle || !HubDeviceHandle->IsRootHub)
        return TRUE;

    return Packet->ResetDevice(FdoExtension->MiniPortExt, Port) == MP_STATUS_SUCCESS;
}

/* The caller holds DeviceSemaphore. The new device is on the list, but has no address. */
static
NTSTATUS
USBPORT_AddNewDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT PortStatus,
    _In_ USHORT Port,
    _Out_ PUSBPORT_DEVICE_HANDLE *NewDeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_DEVICE_HANDLE DeviceHandle, TtHubDeviceHandle;
    PUSB_ENDPOINT_DESCRIPTOR Descriptor;
    USHORT TtPort = Port;
    NTSTATUS Status;

    *NewDeviceHandle = NULL;

    if (!USBPORT_ValidateDeviceHandle(FdoDevice, HubDeviceHandle))
        return STATUS_DEVICE_NOT_CONNECTED;

    if (!USBPORT_ResetInMiniport(FdoExtension, HubDeviceHandle, Port))
        return STATUS_DEVICE_DATA_ERROR;

    DeviceHandle = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceHandle), USB_PORT_TAG);
    if (!DeviceHandle)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(DeviceHandle, sizeof(*DeviceHandle));
    InitializeListHead(&DeviceHandle->PipeHandleList);
    InitializeListHead(&DeviceHandle->TtList);
    DeviceHandle->HubDeviceHandle = HubDeviceHandle;
    DeviceHandle->PortNumber = Port;
    DeviceHandle->DeviceSpeed = USBPORT_GetPortSpeed(Packet, PortStatus);

    /* A controller without this flag looks after the translators itself */
    if ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB2) && DeviceHandle->DeviceSpeed < UsbHighSpeed)
        DeviceHandle->TtExtension = USBPORT_GetTt(FdoDevice, HubDeviceHandle, &TtPort, &TtHubDeviceHandle);

    Descriptor = &DeviceHandle->PipeHandle.EndpointDescriptor;
    Descriptor->bLength = sizeof(*Descriptor);
    Descriptor->bDescriptorType = USB_ENDPOINT_DESCRIPTOR_TYPE;

    /* Only low and full speed devices have a choice, and 8 bytes are right for all of them until it is known */
    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed)
        Descriptor->wMaxPacketSize = USBPORT_SUPERSPEED_CONTROL_PACKET;
    else if (DeviceHandle->DeviceSpeed == UsbHighSpeed)
        Descriptor->wMaxPacketSize = USBPORT_MAX_CONTROL_PACKET;
    else
        Descriptor->wMaxPacketSize = USBPORT_MIN_CONTROL_PACKET;

    Status = USBPORT_OpenPipe(FdoDevice, DeviceHandle, &DeviceHandle->PipeHandle, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(DeviceHandle, USB_PORT_TAG);
        return Status;
    }

    USBPORT_AddDeviceHandle(FdoDevice, DeviceHandle);
    *NewDeviceHandle = DeviceHandle;

    return STATUS_SUCCESS;
}

/* Returns 0 when the descriptor of the device is no good */
static
USHORT
USBPORT_GetControlPacketSize(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSB_DEVICE_DESCRIPTOR Descriptor = &DeviceHandle->DeviceDescriptor;
    UCHAR Size = Descriptor->bMaxPacketSize0;

    if (Descriptor->bLength < sizeof(*Descriptor) || Descriptor->bDescriptorType != USB_DEVICE_DESCRIPTOR_TYPE)
        return 0;

    if (DeviceHandle->DeviceSpeed == UsbSuperSpeed)
        return Size == USBPORT_SUPERSPEED_PACKET_EXPONENT ? USBPORT_SUPERSPEED_CONTROL_PACKET : 0;

    if (Size < USBPORT_MIN_CONTROL_PACKET || Size > USBPORT_MAX_CONTROL_PACKET || (Size & (Size - 1)))
        return 0;

    return Size;
}

/* The controller gives up the device and the hub forgets what it still has for it. The caller has no semaphore. */
static
VOID
USBPORT_DropNewDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSB_DEVICE_DESCRIPTOR Descriptor = &DeviceHandle->DeviceDescriptor;

    DPRINT1("Port %u, address %u: a device of speed %u is refused, descriptor type %u, %u bytes, packet size %u\n",
            DeviceHandle->PortNumber,
            DeviceHandle->DeviceAddress,
            DeviceHandle->DeviceSpeed,
            Descriptor->bDescriptorType,
            Descriptor->bLength,
            Descriptor->bMaxPacketSize0);

    USBPORT_ClearTtOfEndpoint(FdoDevice, DeviceHandle->PipeHandle.Endpoint);
    USBPORT_RemoveDevice(FdoDevice, DeviceHandle, 0);
}

NTSTATUS
NTAPI
USBPORT_CreateDevice(
    _Out_ PUSB_DEVICE_HANDLE *UsbdDeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE HubDeviceHandle,
    _In_ USHORT PortStatus,
    _In_ USHORT Port)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG Length = USBPORT_FIRST_DESCRIPTOR_LENGTH;
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    USHORT PacketSize;
    NTSTATUS Status;

    *UsbdDeviceHandle = NULL;

    /* The hub and its transaction translators stay until this is given back */
    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);

    Status = USBPORT_AddNewDevice(FdoDevice, HubDeviceHandle, PortStatus, Port, &DeviceHandle);
    if (NT_SUCCESS(Status))
    {
        /* An error after the last byte does not matter here, and what has not arrived is 0 */
        USBPORT_GetUsbDescriptor(DeviceHandle,
                                 FdoDevice,
                                 USB_DEVICE_DESCRIPTOR_TYPE,
                                 &DeviceHandle->DeviceDescriptor,
                                 &Length);
        PacketSize = USBPORT_GetControlPacketSize(DeviceHandle);

        /* USBPORT_InitializeDevice opens the pipe with this size, SET_ADDRESS has no data */
        DeviceHandle->PipeHandle.EndpointDescriptor.wMaxPacketSize = PacketSize;

        if (!PacketSize)
            Status = STATUS_DEVICE_DATA_ERROR;
    }

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    if (NT_SUCCESS(Status))
        *UsbdDeviceHandle = DeviceHandle;
    else if (DeviceHandle)
        USBPORT_DropNewDevice(FdoDevice, DeviceHandle);

    return Status;
}

/* The caller holds DeviceSemaphore */
static
NTSTATUS
USBPORT_AddressDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_ENDPOINT Endpoint = DeviceHandle->PipeHandle.Endpoint;
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;
    USHORT DeviceAddress;
    NTSTATUS Status;

    if (!USBPORT_ResetInMiniport(FdoDevice->DeviceExtension, DeviceHandle->HubDeviceHandle, DeviceHandle->PortNumber))
        return STATUS_DEVICE_DATA_ERROR;

    DeviceAddress = USBPORT_AllocateUsbAddress(FdoDevice);
    if (!DeviceAddress)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    SetupPacket.bRequest = USB_REQUEST_SET_ADDRESS;
    SetupPacket.wValue.W = DeviceAddress;

    Status = USBPORT_SendSetupPacket(DeviceHandle, FdoDevice, &SetupPacket, NULL, 0, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        USBPORT_FreeUsbAddress(FdoDevice, DeviceAddress);
        return Status;
    }

    DeviceHandle->DeviceAddress = DeviceAddress;
    Endpoint->EndpointProperties.DeviceAddress = DeviceAddress;
    Endpoint->EndpointProperties.MaxPacketSize = DeviceHandle->PipeHandle.EndpointDescriptor.wMaxPacketSize;
    Endpoint->EndpointProperties.TotalMaxPacketSize = DeviceHandle->PipeHandle.EndpointDescriptor.wMaxPacketSize;

    Status = USBPORT_ReopenPipe(FdoDevice, Endpoint);
    if (NT_SUCCESS(Status))
        USBPORT_Wait(FdoDevice, USBPORT_ADDRESS_RECOVERY);

    return Status;
}

/* The caller holds DeviceSemaphore. Returns FALSE when the device does not send a good descriptor from its address. */
static
BOOLEAN
USBPORT_ReadDeviceDescriptor(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    ULONG Attempts = DeviceHandle->DeviceSpeed == UsbSuperSpeed ? USBPORT_SUPERSPEED_ATTEMPTS : 1;
    NTSTATUS Status;
    ULONG Length;

    for (;;)
    {
        Length = sizeof(DeviceHandle->DeviceDescriptor);
        Status = USBPORT_GetUsbDescriptor(DeviceHandle,
                                          FdoDevice,
                                          USB_DEVICE_DESCRIPTOR_TYPE,
                                          &DeviceHandle->DeviceDescriptor,
                                          &Length);
        if (NT_SUCCESS(Status) && Length == sizeof(DeviceHandle->DeviceDescriptor))
            return USBPORT_GetControlPacketSize(DeviceHandle) != 0;

        if (!--Attempts)
            return FALSE;

        USBPORT_Wait(FdoDevice, USBPORT_ADDRESS_RECOVERY);
    }
}

/* The device ends when this fails */
NTSTATUS
NTAPI
USBPORT_InitializeDevice(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status;

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);

    if (!USBPORT_ValidateDeviceHandle(FdoDevice, DeviceHandle))
    {
        KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    Status = USBPORT_AddressDevice(FdoDevice, DeviceHandle);
    if (NT_SUCCESS(Status) && !USBPORT_ReadDeviceDescriptor(FdoDevice, DeviceHandle))
        Status = STATUS_DEVICE_DATA_ERROR;

    if (NT_SUCCESS(Status))
    {
        if (DeviceHandle->DeviceSpeed == UsbHighSpeed &&
            DeviceHandle->DeviceDescriptor.bDeviceClass == USB_DEVICE_CLASS_HUB)
        {
            DeviceHandle->Flags |= DEVICE_HANDLE_FLAG_USB2HUB;
        }

        if (DeviceHandle->DeviceSpeed == UsbSuperSpeed)
            USBPORT_ReadLinkPolicy(FdoDevice, DeviceHandle);
    }

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    if (!NT_SUCCESS(Status))
        USBPORT_DropNewDevice(FdoDevice, DeviceHandle);

    return Status;
}
