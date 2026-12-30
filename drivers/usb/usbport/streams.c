/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Closing of pipes and their static streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

static
VOID
USBPORT_FreeStream(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE StreamHandle)
{
    StreamHandle->BasePipe->StreamCount--;
    RemoveEntryList(&StreamHandle->StreamLink);
    USBPORT_RemovePipeHandle(DeviceHandle, StreamHandle);
    ExFreePoolWithTag(StreamHandle, USB_PORT_TAG);
}

VOID
NTAPI
USBPORT_CloseStaticStreamsInternal(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle,
    _In_ BOOLEAN ReconfigureMiniport)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_ENDPOINT Endpoint = PipeHandle->Endpoint;

    if (!PipeHandle->StreamCount)
        return;

    if (ReconfigureMiniport)
    {
        Endpoint->EndpointProperties.Reserved6 = 0;
        if (Packet->ReopenEndpoint)
            Packet->ReopenEndpoint(FdoExtension->MiniPortExt, &Endpoint->EndpointProperties, Endpoint + 1);
    }

    while (!IsListEmpty(&PipeHandle->StreamList))
    {
        USBPORT_FreeStream(DeviceHandle,
                           CONTAINING_RECORD(PipeHandle->StreamList.Flink, USBPORT_PIPE_HANDLE, StreamLink));
    }

    PipeHandle->StreamCount = 0;
}

static
BOOLEAN
USBPORT_IsEndpointIdle(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    BOOLEAN IsIdle;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &Endpoint->EndpointOldIrql);

    IsIdle = Endpoint->FlushPendingLock <= 1 &&
             IsListEmpty(&Endpoint->PendingTransferList) &&
             IsListEmpty(&Endpoint->MappingTransferList) &&
             IsListEmpty(&Endpoint->TransferList) &&
             IsListEmpty(&Endpoint->CancelList) &&
             IsListEmpty(&Endpoint->AbortList);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateChangeSpinLock);
    if (Endpoint->StateLast != Endpoint->StateNext)
        IsIdle = FALSE;
    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateChangeSpinLock);

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, Endpoint->EndpointOldIrql);

    if (InterlockedIncrement(&Endpoint->LockCounter))
        IsIdle = FALSE;
    USBPORT_ReleaseEndpointLock(Endpoint);

    return IsIdle;
}

static
VOID
USBPORT_ReleaseTt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSB2_TT_EXTENSION TtExtension;
    ULONG Frame;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TtSpinLock, &OldIrql);

    TtExtension = Endpoint->TtExtension;
    if (TtExtension)
    {
        RemoveEntryList(&Endpoint->TtLink);
        Endpoint->TtLink.Flink = NULL;
        Endpoint->TtLink.Blink = NULL;

        if ((TtExtension->Flags & USB2_TT_EXTENSION_FLAG_DELETED) && IsListEmpty(&TtExtension->EndpointList))
        {
            USBPORT_UpdateAllocatedBwTt(TtExtension);

            for (Frame = 0; Frame < USB2_FRAMES; Frame++)
                FdoExtension->Bandwidth[Frame] += TtExtension->MaxBandwidth;

            ExFreePoolWithTag(TtExtension, USB_PORT_TAG);
        }
    }

    KeReleaseSpinLock(&FdoExtension->TtSpinLock, OldIrql);
}

VOID
NTAPI
USBPORT_ClosePipe(
    _In_ PUSBPORT_DEVICE_HANDLE DeviceHandle,
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_PIPE_HANDLE PipeHandle)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension;
    PUSBPORT_ENDPOINT Endpoint = PipeHandle->Endpoint;
    KIRQL OldIrql;

    if (PipeHandle->Flags & PIPE_HANDLE_FLAG_CLOSED)
        return;

    if (PipeHandle->BasePipe)
    {
        USBPORT_FreeStream(DeviceHandle, PipeHandle);
        return;
    }

    USBPORT_RemovePipeHandle(DeviceHandle, PipeHandle);
    PipeHandle->Flags |= PIPE_HANDLE_FLAG_CLOSED;

    if (PipeHandle->Flags & PIPE_HANDLE_FLAG_NULL_PACKET_SIZE)
    {
        PipeHandle->Flags &= ~PIPE_HANDLE_FLAG_NULL_PACKET_SIZE;
        return;
    }

    if (!Endpoint || Endpoint == (PUSBPORT_ENDPOINT)-1)
        return;

    USBPORT_CloseStaticStreamsInternal(FdoDevice, DeviceHandle, PipeHandle, FALSE);

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    if (Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0)
    {
        PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
        if (PdoExtension && PdoExtension->Endpoint == Endpoint)
            PdoExtension->Endpoint = NULL;
    }

    USBPORT_DetachDumpEndpoint(FdoExtension->Aux.DumpContext, Endpoint);
    USBPORT_DetachDumpEndpoint(FdoExtension->Aux.KeyboardContext, Endpoint);

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    while (!USBPORT_IsEndpointIdle(Endpoint))
        USBPORT_Wait(FdoDevice, 1);

    Endpoint->DeviceHandle = NULL;

    if (FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB2)
    {
        USBPORT_FreeBandwidthUSB2(FdoDevice, Endpoint);
        USBPORT_ReleaseTt(FdoExtension, Endpoint);
    }
    else
    {
        USBPORT_FreeBandwidth(FdoDevice, Endpoint);
    }

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &Endpoint->EndpointOldIrql);
    USBPORT_SetEndpointState(Endpoint, USBPORT_ENDPOINT_REMOVE);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, Endpoint->EndpointOldIrql);

    USBPORT_SignalWorkerThread(FdoDevice);
}
