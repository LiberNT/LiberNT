/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a SuperSpeed device says about the power states of its link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/* The caller frees the block, *Length becomes the size of what the device has sent */
static
PUSB_BOS_DESCRIPTOR
USBPORT_ReadBos(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _Inout_ PULONG Length)
{
    PUSB_BOS_DESCRIPTOR Bos;
    NTSTATUS Status;

    Bos = ExAllocatePoolWithTag(NonPagedPool, *Length, USB_PORT_TAG);
    if (!Bos)
        return NULL;

    Status = USBPORT_GetUsbDescriptor(DeviceHandle, FdoDevice, USB_BOS_DESCRIPTOR_TYPE, Bos, Length);
    if (NT_SUCCESS(Status) &&
        *Length >= sizeof(*Bos) &&
        Bos->bLength >= sizeof(*Bos) &&
        Bos->bDescriptorType == USB_BOS_DESCRIPTOR_TYPE)
    {
        return Bos;
    }

    ExFreePoolWithTag(Bos, USB_PORT_TAG);
    return NULL;
}

/* A device that does not say how long it needs to leave U1 and U2 is kept in U0 */
VOID
USBPORT_ReadLinkPolicy(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DEVICE_HANDLE DeviceHandle)
{
    PUSB_DEVICE_CAPABILITY_SUPERSPEED_USB_DESCRIPTOR Capability;
    PUSB_COMMON_DESCRIPTOR Descriptor;
    PUSB_BOS_DESCRIPTOR Bos;
    ULONG Length;
    PUCHAR End;

    DeviceHandle->LpmPolicyComputed = TRUE;

    /* The descriptor itself tells the size of the whole set */
    Length = sizeof(*Bos);
    Bos = USBPORT_ReadBos(FdoDevice, DeviceHandle, &Length);
    if (!Bos)
        return;

    Length = Bos->wTotalLength;
    ExFreePoolWithTag(Bos, USB_PORT_TAG);
    if (Length <= sizeof(*Bos))
        return;

    Bos = USBPORT_ReadBos(FdoDevice, DeviceHandle, &Length);
    if (!Bos)
        return;

    End = (PUCHAR)Bos + Length;
    for (Descriptor = USBPORT_NextDescriptor(Bos, End);
         Descriptor;
         Descriptor = USBPORT_NextDescriptor(Descriptor, End))
    {
        Capability = (PUSB_DEVICE_CAPABILITY_SUPERSPEED_USB_DESCRIPTOR)Descriptor;

        if (Descriptor->bDescriptorType != USB_DEVICE_CAPABILITY_DESCRIPTOR_TYPE ||
            Descriptor->bLength < sizeof(*Capability) ||
            Capability->bDevCapabilityType != USB_DEVICE_CAPABILITY_SUPERSPEED_USB)
        {
            continue;
        }

        DeviceHandle->SsU1ExitLatency = Capability->bU1DevExitLat;
        DeviceHandle->SsU2ExitLatency = Capability->wU2DevExitLat;
        DeviceHandle->LpmAllowU1 =
            Capability->bU1DevExitLat <= USB_DEVICE_CAPABILITY_SUPERSPEED_U1_DEVICE_EXIT_MAX_VALUE;
        DeviceHandle->LpmAllowU2 =
            Capability->wU2DevExitLat <= USB_DEVICE_CAPABILITY_SUPERSPEED_U2_DEVICE_EXIT_MAX_VALUE;
        break;
    }

    ExFreePoolWithTag(Bos, USB_PORT_TAG);
}
