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

/* USB 2.0, 5.11.3 and 7.1.9: a stuffed bit can follow every 6 bits */
static
ULONG
USBPORT_GetBusTime(
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    BOOLEAN IsOut = Properties->Direction == USBPORT_TRANSFER_DIRECTION_OUT;
    BOOLEAN IsHighSpeed = Properties->DeviceSpeed == UsbHighSpeed;
    ULONG Overhead;
    ULONG BusTime;

    if (Properties->TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS)
    {
        Overhead = USB2_FS_ISOCHRONOUS_OVERHEAD;
        if (IsHighSpeed)
            Overhead = IsOut ? USB2_HS_ISOCHRONOUS_OUT_OVERHEAD : USB2_HS_ISOCHRONOUS_IN_OVERHEAD;
    }
    else if (Properties->TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT)
    {
        Overhead = USB2_FS_INTERRUPT_OVERHEAD;
        if (IsHighSpeed)
            Overhead = IsOut ? USB2_HS_INTERRUPT_OUT_OVERHEAD : USB2_HS_INTERRUPT_IN_OVERHEAD;
    }
    else
    {
        return 0;
    }

    BusTime = (Properties->TotalMaxPacketSize + Overhead) * 8 * 7 / 6;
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
