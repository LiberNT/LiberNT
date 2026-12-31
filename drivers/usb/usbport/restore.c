/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device goes on with its configuration and its pipes after a reset of its port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

static
NTSTATUS
USBPORT_SendSelectRequest(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ UCHAR Recipient,
    _In_ UCHAR Request,
    _In_ USHORT Value,
    _In_ USHORT Index)
{
    USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket;

    RtlZeroMemory(&SetupPacket, sizeof(SetupPacket));
    SetupPacket.bmRequestType.Recipient = Recipient;
    SetupPacket.bmRequestType.Type = BMREQUEST_STANDARD;
    SetupPacket.bmRequestType.Dir = BMREQUEST_HOST_TO_DEVICE;
    SetupPacket.bRequest = Request;
    SetupPacket.wValue.W = Value;
    SetupPacket.wIndex.W = Index;

    return USBPORT_SendSetupPacket(DeviceHandle, FdoDevice, &SetupPacket, NULL, 0, NULL, NULL);
}

/* A device that does not take its configuration again answers the next requests of its driver with an error */
static
VOID
USBPORT_SelectConfigurationAgain(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSBPORT_CONFIGURATION_HANDLE ConfigHandle = DeviceHandle->ConfigHandle;
    PUSBPORT_INTERFACE_HANDLE InterfaceHandle;
    PLIST_ENTRY Entry;
    NTSTATUS Status;

    if (!ConfigHandle)
        return;

    Status = USBPORT_SendSelectRequest(FdoDevice,
                                       DeviceHandle,
                                       BMREQUEST_TO_DEVICE,
                                       USB_REQUEST_SET_CONFIGURATION,
                                       ConfigHandle->ConfigurationDescriptor->bConfigurationValue,
                                       0);
    if (!NT_SUCCESS(Status))
        return;

    for (Entry = ConfigHandle->InterfaceHandleList.Flink;
         Entry != &ConfigHandle->InterfaceHandleList;
         Entry = Entry->Flink)
    {
        InterfaceHandle = CONTAINING_RECORD(Entry, USBPORT_INTERFACE_HANDLE, InterfaceLink);

        if (InterfaceHandle->AlternateSetting)
        {
            USBPORT_SendSelectRequest(FdoDevice,
                                      DeviceHandle,
                                      BMREQUEST_TO_INTERFACE,
                                      USB_REQUEST_SET_INTERFACE,
                                      InterfaceHandle->InterfaceDescriptor.bAlternateSetting,
                                      InterfaceHandle->InterfaceDescriptor.bInterfaceNumber);
        }
    }
}

/*
 * The hub driver has reset the port, NewDeviceHandle is what it found there. The old handle is freed in any case, once
 * both handles are valid.
 */
NTSTATUS
NTAPI
USBPORT_RestoreDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DEVICE_HANDLE OldDeviceHandle,
    _Inout_ PUSBPORT_DEVICE_HANDLE NewDeviceHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsSameDevice;

    if (!USBPORT_HoldDeviceHandle(FdoDevice, NewDeviceHandle))
        return STATUS_DEVICE_NOT_CONNECTED;

    if (!USBPORT_RetireDevice(FdoDevice, OldDeviceHandle))
    {
        InterlockedDecrement(&NewDeviceHandle->DeviceHandleLock);
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);

    IsSameDevice = RtlEqualMemory(&NewDeviceHandle->DeviceDescriptor,
                                  &OldDeviceHandle->DeviceDescriptor,
                                  sizeof(NewDeviceHandle->DeviceDescriptor));

    if (IsSameDevice)
    {
        NewDeviceHandle->ConfigHandle = OldDeviceHandle->ConfigHandle;
        OldDeviceHandle->ConfigHandle = NULL;
        USBPORT_SelectConfigurationAgain(FdoDevice, NewDeviceHandle);

        if (NewDeviceHandle->Flags & DEVICE_HANDLE_FLAG_USB2HUB)
            USBPORT_MoveTts(FdoExtension, OldDeviceHandle, NewDeviceHandle);

        USBPORT_MovePipes(FdoDevice, OldDeviceHandle, NewDeviceHandle);
    }

    /* FIXME: the old handle of another device should stay valid, but the hub driver does not remove it then */
    USBPORT_DeleteDevice(FdoDevice, OldDeviceHandle, IsSameDevice ? NewDeviceHandle : NULL);

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    InterlockedDecrement(&NewDeviceHandle->DeviceHandleLock);

    return IsSameDevice ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
