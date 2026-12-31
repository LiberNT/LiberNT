/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device goes on with its configuration and its pipes after a reset of its port
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/*
 * The hub driver has reset the port, NewDeviceHandle is what it found there. The old handle is freed in any case, once
 * both handles are valid.
 */
NTSTATUS
NTAPI
USBPORT_RestoreDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DEVICE OldDeviceHandle,
    _Inout_ PUSBPORT_DEVICE NewDeviceHandle)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsSameDevice;

    if (!USBPORT_HoldDeviceHandle(FdoDevice, NewDeviceHandle))
        return STATUS_DEVICE_NOT_CONNECTED;

    if (!USBPORT_RetireDevice(FdoDevice, OldDeviceHandle))
    {
        InterlockedDecrement(&NewDeviceHandle->DeviceUsers);
        return STATUS_DEVICE_NOT_CONNECTED;
    }

    KeWaitForSingleObject(&FdoExtension->DeviceSemaphore, Executive, KernelMode, FALSE, NULL);

    IsSameDevice = RtlEqualMemory(&NewDeviceHandle->DeviceDescriptor,
                                  &OldDeviceHandle->DeviceDescriptor,
                                  sizeof(NewDeviceHandle->DeviceDescriptor));

    if (IsSameDevice)
    {
        NewDeviceHandle->Configured = OldDeviceHandle->Configured;
        OldDeviceHandle->Configured = NULL;
        USBPORT_SelectConfigurationAgain(FdoDevice, NewDeviceHandle);

        if (NewDeviceHandle->Flags & USBPORT_DEVICE_USB2_HUB)
            USBPORT_MoveTts(FdoExtension, OldDeviceHandle, NewDeviceHandle);

        USBPORT_MovePipes(FdoDevice, OldDeviceHandle, NewDeviceHandle);
    }

    /* FIXME: the old handle of another device should stay valid, but the hub driver does not remove it then */
    USBPORT_DeleteDevice(FdoDevice, OldDeviceHandle, IsSameDevice ? NewDeviceHandle : NULL);

    KeReleaseSemaphore(&FdoExtension->DeviceSemaphore, LOW_REALTIME_PRIORITY, 1, FALSE);

    InterlockedDecrement(&NewDeviceHandle->DeviceUsers);

    return IsSameDevice ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
