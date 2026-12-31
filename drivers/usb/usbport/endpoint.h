/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the files that open, run and delete endpoints share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The miniport knows nothing of such an endpoint; hold MiniportSpinLock to call the miniport for any other one */
FORCEINLINE
BOOLEAN
USBPORT_IsEndpointLost(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    return (Endpoint->Flags & (USBPORT_ENDPOINT_LOST | USBPORT_ENDPOINT_IS_CLOSED)) != 0;
}

/* No frame and no answer of the miniport is waited for when the state of such an endpoint changes */
FORCEINLINE
BOOLEAN
USBPORT_IsEndpointGivenUp(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_REGISTRATION_PACKET Packet)
{
    return USBPORT_IsEndpointLost(Endpoint) ||
           ((Endpoint->Flags & USBPORT_ENDPOINT_ABORTING) && !USBPORT_EndpointHasAsyncState(Endpoint, Packet));
}

FORCEINLINE
BOOLEAN
USBPORT_IsPeriodicEndpoint(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    return Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS ||
           Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT;
}

FORCEINLINE
BOOLEAN
USBPORT_ReservesBandwidth(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    return USBPORT_IsPeriodicEndpoint(Endpoint) &&
           Endpoint->EndpointProperties.DeviceSpeed != UsbSuperSpeed &&
           !(Endpoint->Flags & USBPORT_ENDPOINT_HUB_CONTROL);
}

/* FrameNumber of an endpoint that waits for no frame */
#define USBPORT_FRAME_NONE MAXULONG

/* The frame number starts again at 0 after 2^32 frames */
FORCEINLINE
BOOLEAN
USBPORT_IsFrameOver(
    _In_ ULONG FrameNumber,
    _In_ ULONG CurrentFrame)
{
    return FrameNumber == USBPORT_FRAME_NONE || (LONG)(CurrentFrame - FrameNumber) > 0;
}

/* bandwidth.c */
ULONG USBPORT_GetOverhead(_In_ PUSBPORT_ENDPOINT_PROPERTIES Properties);
BOOLEAN USBPORT_AllocateBandwidth(_In_ PDEVICE_OBJECT FdoDevice, _In_ PUSBPORT_ENDPOINT Endpoint);

/* epstate.c */
VOID USBPORT_PurgeEndpointStateChange(_In_ PUSBPORT_ENDPOINT Endpoint);
KIRQL USBPORT_BlockStateChanges(_In_ PDEVICE_OBJECT FdoDevice);
BOOLEAN USBPORT_UnblockStateChanges(_In_ PDEVICE_OBJECT FdoDevice, _In_ KIRQL OldIrql);
VOID USBPORT_VisitAfterFrame(_In_ PUSBPORT_ENDPOINT Endpoint);
BOOLEAN USBPORT_AddToWorkerList(_In_ PUSBPORT_CONTROLLER FdoExtension, _In_ PUSBPORT_ENDPOINT Endpoint);
BOOLEAN USBPORT_ListMissedVisits(_In_ PUSBPORT_CONTROLLER FdoExtension);
