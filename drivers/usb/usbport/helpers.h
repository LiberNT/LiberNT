/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Steps that several files take in the same way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Links without a neighbour tell that the entry is on no list */
FORCEINLINE
VOID
USBPORT_Unlink(
    _Inout_ PLIST_ENTRY Link)
{
    RemoveEntryList(Link);
    RtlZeroMemory(Link, sizeof(*Link));
}

FORCEINLINE
PLIST_ENTRY
USBPORT_TakeFirst(
    _Inout_ PLIST_ENTRY List)
{
    PLIST_ENTRY Link = List->Flink;

    ASSERT(!IsListEmpty(List));
    USBPORT_Unlink(Link);
    return Link;
}

FORCEINLINE
VOID
USBPORT_CompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    RtlZeroMemory(&Irp->IoStatus, sizeof(Irp->IoStatus));
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* Returns FALSE for a request that is cancelled already and whose cancel routine will not run. The caller ends it then */
FORCEINLINE
BOOLEAN
USBPORT_SetCancelRoutine(
    _Inout_ PIRP Irp,
    _In_ PDRIVER_CANCEL Routine)
{
    IoSetCancelRoutine(Irp, Routine);
    return !Irp->Cancel || !IoSetCancelRoutine(Irp, NULL);
}

FORCEINLINE
VOID
USBPORT_ReturnBandwidth(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_CONTROLLER Controller = FdoDevice->DeviceExtension;

    if (!(Controller->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2))
        USBPORT_FreeBandwidth(FdoDevice, Endpoint);
    else
        USBPORT_FreeBandwidthUSB2(FdoDevice, Endpoint);
}
