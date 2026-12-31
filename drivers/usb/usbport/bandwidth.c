/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bus time that periodic endpoints reserve on USB 1.1 and USB 3 controllers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

/* USB 2.0, 5.6.3 to 5.7.4: what a transaction takes besides its data, in bytes. The low speed preamble is not in it. */
ULONG
USBPORT_GetOverhead(
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    BOOLEAN IsIsochronous = Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS;
    BOOLEAN IsOut = Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT;

    if (Properties->DeviceSpeed != UsbHighSpeed)
        return IsIsochronous ? 9 : 13;

    if (IsIsochronous)
        return IsOut ? 38 : 18;

    return IsOut ? 45 : 25;
}

/* USB 2.0, 5.11.3 and 7.1.9: a stuffed bit can follow every 6 bits */
static
ULONG
USBPORT_GetBusTime(
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    ULONG BusTime;

    if (Properties->TransferType != USBPORT_TRANSFER_TYPE_ISOCHRONOUS &&
        Properties->TransferType != USBPORT_TRANSFER_TYPE_INTERRUPT)
    {
        return 0;
    }

    BusTime = (Properties->TotalMaxPacketSize + USBPORT_GetOverhead(Properties)) * 8 * 7 / 6;
    return Properties->DeviceSpeed == UsbLowSpeed ? BusTime * 8 : BusTime;
}

static
BOOLEAN
USBPORT_ReservesBandwidth(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    return USBPORT_IsPeriodicEndpoint(Endpoint) &&
           Endpoint->EndpointProperties.DeviceSpeed != UsbSuperSpeed &&
           !(Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0);
}

/*
 * The schedule of a USB 1.1 controller is a tree with a leaf for each of the 32 frame list heads. An endpoint with a
 * period of P hangs on one of P branches, and the leaves of a branch are neighbours.
 */
static
ULONG
USBPORT_GetLeavesPerBranch(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    return RTL_NUMBER_OF(FdoExtension->Bandwidth) / Properties->Period;
}

BOOLEAN
USBPORT_AllocateBandwidth(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    ULONG MostFree = 0;
    ULONG Leaves;
    ULONG Free;
    ULONG Offset;
    ULONG Leaf;

    Properties->UsbBandwidth = USBPORT_GetBusTime(Properties);
    Properties->ScheduleOffset = 0;

    if (!USBPORT_ReservesBandwidth(Endpoint))
        return TRUE;

    Leaves = USBPORT_GetLeavesPerBranch(FdoExtension, Properties);

    for (Offset = 0; Offset < Properties->Period; Offset++)
    {
        Free = MAXULONG;
        for (Leaf = 0; Leaf < Leaves; Leaf++)
            Free = min(Free, FdoExtension->Bandwidth[Offset * Leaves + Leaf]);

        if (Free > MostFree)
        {
            MostFree = Free;
            Properties->ScheduleOffset = Offset;
        }
    }

    if (MostFree < Properties->UsbBandwidth)
        return FALSE;

    for (Leaf = 0; Leaf < Leaves; Leaf++)
        FdoExtension->Bandwidth[Properties->ScheduleOffset * Leaves + Leaf] -= Properties->UsbBandwidth;

    return TRUE;
}

VOID
NTAPI
USBPORT_FreeBandwidth(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    ULONG Leaves;
    ULONG Leaf;

    if (!USBPORT_ReservesBandwidth(Endpoint))
        return;

    Leaves = USBPORT_GetLeavesPerBranch(FdoExtension, Properties);
    for (Leaf = 0; Leaf < Leaves; Leaf++)
        FdoExtension->Bandwidth[Properties->ScheduleOffset * Leaves + Leaf] += Properties->UsbBandwidth;
}

/* The bus time of the busiest frame. The part of a USB 1.1 frame that periodic pipes cannot get counts as used */
ULONG
USBPORT_GetConsumedBandwidth(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    ULONG Total = FdoExtension->TotalBusBandwidth;
    ULONG Consumed = 0;
    ULONG Used;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(FdoExtension->Bandwidth); i++)
    {
        if (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
            Used = FdoExtension->Usb2Extension->UsedBandwidth[i];
        else
            Used = Total - min(Total, FdoExtension->Bandwidth[i]);

        Consumed = max(Consumed, Used);
    }

    return Consumed;
}
