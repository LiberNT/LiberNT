/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort isochronous transfer functions
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

/* A pipe that begins anew leaves this many frames for the way of the transfer to the controller */
#define USBPORT_ISO_START_DELAY 5

#define USBPORT_MAX_FULL_SPEED_PACKETS 255
#define USBPORT_MAX_HIGH_SPEED_PACKETS 1024

#define USBPORT_MICROFRAMES 8

/* The microframes from one packet to the next. USB 2.0, 9.6.6: from high speed on bInterval is an exponent */
static
ULONG
USBPORT_GetPacketInterval(
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    if (Properties->DeviceSpeed < UsbHighSpeed)
        return USBPORT_MICROFRAMES;

    return 1 << (min(max(Properties->Reserved4, 1), 16) - 1);
}

static
ULONG
USBPORT_GetPacketFrames(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG NumberOfPackets)
{
    return NumberOfPackets * USBPORT_GetPacketInterval(&Endpoint->EndpointProperties) / USBPORT_MICROFRAMES;
}

static
ULONG
USBPORT_GetMaxPackets(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    return Endpoint->EndpointProperties.DeviceSpeed < UsbHighSpeed ? USBPORT_MAX_FULL_SPEED_PACKETS
                                                                   : USBPORT_MAX_HIGH_SPEED_PACKETS;
}

/* How many packets belong to CurrentFrame or to earlier ones. A miniport for USB 3 chooses the frames itself */
static
ULONG
USBPORT_CountLatePackets(
    _In_ PUSBPORT_REGISTRATION_PACKET Packet,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG StartFrame,
    _In_ ULONG NumberOfPackets,
    _In_ ULONG CurrentFrame)
{
    ULONG Interval = USBPORT_GetPacketInterval(&Endpoint->EndpointProperties);
    LONG LateFrames = (LONG)(CurrentFrame - StartFrame) + 1;

    if ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) || LateFrames <= 0)
        return 0;

    if ((ULONG)LateFrames >= USBPORT_GetPacketFrames(Endpoint, NumberOfPackets))
        return NumberOfPackets;

    return (LateFrames * USBPORT_MICROFRAMES + Interval - 1) / Interval;
}

USBD_STATUS
USBPORT_CheckIsoTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ const struct _URB_ISOCH_TRANSFER *Request)
{
    ULONG Offset = 0;
    ULONG i;

    if (!Request->NumberOfPackets || Request->NumberOfPackets > USBPORT_GetMaxPackets(Endpoint))
        return USBD_STATUS_INVALID_PARAMETER;

    /* A transfer fills whole frames */
    if (Request->NumberOfPackets * USBPORT_GetPacketInterval(&Endpoint->EndpointProperties) % USBPORT_MICROFRAMES)
        return USBD_STATUS_INVALID_PARAMETER;

    if (!Request->TransferBuffer && !Request->TransferBufferMDL)
        return USBD_STATUS_INVALID_PARAMETER;

    for (i = 0; i < Request->NumberOfPackets; i++)
    {
        if (Request->IsoPacket[i].Offset < Offset || Request->IsoPacket[i].Offset > Request->TransferBufferLength)
            return USBD_STATUS_INVALID_PARAMETER;

        Offset = Request->IsoPacket[i].Offset;
    }

    return USBD_STATUS_SUCCESS;
}

/* Returns FALSE and MAXULONG while the controller sleeps or is started anew, its miniport has no frame number then */
BOOLEAN
USBPORT_GetCurrentFrame(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Out_ PULONG CurrentFrame)
{
    BOOLEAN IsRunning;
    KIRQL OldIrql;

    *CurrentFrame = MAXULONG;

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);

    IsRunning = (FdoExtension->Flags & (USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_HC_SUSPEND)) == USBPORT_FLAG_HC_STARTED;
    if (IsRunning)
        *CurrentFrame = FdoExtension->MiniPortInterface->Packet.Get32BitFrameNumber(FdoExtension->MiniPortExt);

    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    return IsRunning;
}

/*
 * The first frame for a transfer that shall begin as soon as possible. It follows the last one of its pipe, even when
 * that was a while ago, so that the client learns what it has missed. A miniport for USB 3 cannot leave out packets.
 */
static
ULONG
USBPORT_GetNextIsoFrame(
    _In_ PUSBPORT_REGISTRATION_PACKET Packet,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG CurrentFrame)
{
    LONG MaxDelay = Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3 ? -1 : (LONG)USBPORT_GetMaxPackets(Endpoint);

    if ((Endpoint->Flags & ENDPOINT_FLAG_QUEUENE_EMPTY) || (LONG)(CurrentFrame - Endpoint->NextIsoFrame) > MaxDelay)
        return CurrentFrame + USBPORT_ISO_START_DELAY;

    return Endpoint->NextIsoFrame;
}

/*
 * The transfer gets its frames, which the client can choose. Those that have begun by now are lost for it. A request
 * that is refused takes no frames from the next one.
 */
USBD_STATUS
USBPORT_ScheduleIsoTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ struct _URB_ISOCH_TRANSFER *Request)
{
    PUSBPORT_ENDPOINT Endpoint = ((PUSBPORT_PIPE_HANDLE)Request->PipeHandle)->Endpoint;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG NumberOfPackets = Request->NumberOfPackets;
    ULONG LatePackets = NumberOfPackets;
    USBD_STATUS Status = USBD_STATUS_BAD_START_FRAME;
    ULONG CurrentFrame;
    ULONG StartFrame;
    LONG Distance;
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);

    if (!USBPORT_GetCurrentFrame(FdoExtension, &CurrentFrame))
    {
        KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);
        return USBD_STATUS_DEVICE_GONE;
    }

    StartFrame = Request->StartFrame;
    if (Request->TransferFlags & USBD_START_ISO_TRANSFER_ASAP)
        StartFrame = USBPORT_GetNextIsoFrame(Packet, Endpoint, CurrentFrame);

    Distance = (LONG)(StartFrame - CurrentFrame);
    if (Distance >= -USBD_ISO_START_FRAME_RANGE && Distance <= USBD_ISO_START_FRAME_RANGE)
    {
        Endpoint->NextIsoFrame = StartFrame + USBPORT_GetPacketFrames(Endpoint, NumberOfPackets);
        LatePackets = USBPORT_CountLatePackets(Packet, Endpoint, StartFrame, NumberOfPackets, CurrentFrame);
        Status = USBD_STATUS_SUCCESS;
    }

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    Request->StartFrame = StartFrame;
    for (i = 0; i < NumberOfPackets; i++)
    {
        Request->IsoPacket[i].Status = i < LatePackets ? USBD_STATUS_ISO_NOT_ACCESSED_LATE
                                                       : USBD_STATUS_ISO_NOT_ACCESSED_BY_HW;
    }

    return Status;
}

/* What the miniport gets of the request. The memory is zeroed, and the rest of the transfer is filled in */
VOID
USBPORT_InitializeIsoBlock(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Transfer->Endpoint->EndpointProperties;
    struct _URB_ISOCH_TRANSFER *Request = &Transfer->Urb->UrbIsochronousTransfer;
    PUSBPORT_ISO_BLOCK Block = Transfer->IsoBlockPtr;
    ULONG End = Request->TransferBufferLength;
    PUSBPORT_ISO_BLOCK_PACKET Packet;
    ULONG i;

    Block->StartFrame = Request->StartFrame;
    Block->NumberOfPackets = Request->NumberOfPackets;
    Block->TransferFlags = Request->TransferFlags;
    Block->SgList = &Transfer->SgList;

    /* StartFrame says it already, and the miniport would take the frames of the transfer before */
    if (!(FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB3))
        Block->TransferFlags &= ~USBD_START_ISO_TRANSFER_ASAP;

    /* A packet reaches up to the next one */
    for (i = Request->NumberOfPackets; i--;)
    {
        Packet = &Block->Packets[i];
        Packet->Offset = Request->IsoPacket[i].Offset;
        Packet->Length = End - Packet->Offset;
        if (Properties->DeviceSpeed < UsbSuperSpeed)
            Packet->Length = min(Packet->Length, Properties->TotalMaxPacketSize);
        Packet->Status = Request->IsoPacket[i].Status;
        End = Packet->Offset;
    }
}

/* The first frame in which the controller is through with the transfer, whatever has become of its packets */
ULONG
USBPORT_GetIsoEndFrame(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_ISO_BLOCK Block = Transfer->IsoBlockPtr;

    return Block->StartFrame + USBPORT_GetPacketFrames(Transfer->Endpoint, Block->NumberOfPackets) + 1;
}

/*
 * The frame list of a controller has a place for each of the next frames, and a packet for a later one would be sent a
 * whole round too early. A transfer that is longer than the list goes when it is time for its first packet. A miniport
 * for USB 3 has no such list, and an endpoint that is lost waits for nothing. The caller holds EndpointSpinLock.
 */
BOOLEAN
USBPORT_FitsFrameList(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG CurrentFrame = 0;
    BOOLEAN IsLost;

    if (!(Transfer->Flags & TRANSFER_FLAG_ISO) || (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3))
        return TRUE;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
    IsLost = USBPORT_IsEndpointLost(Transfer->Endpoint);
    if (!IsLost)
        CurrentFrame = Packet->Get32BitFrameNumber(FdoExtension->MiniPortExt);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    return IsLost ||
           (LONG)(USBPORT_GetIsoEndFrame(Transfer) - CurrentFrame) <= USBD_ISO_START_FRAME_RANGE + 1 ||
           (LONG)(Transfer->IsoBlockPtr->StartFrame - CurrentFrame) <= USBPORT_ISO_START_DELAY;
}

/* The caller holds MiniportSpinLock. The packets whose frames have begun by now are left out, they can be all */
MPSTATUS
USBPORT_SubmitIsoTransfer(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBD_ISO_PACKET_DESCRIPTOR Results = Transfer->Urb->UrbIsochronousTransfer.IsoPacket;
    PUSBPORT_ISO_BLOCK Block = Transfer->IsoBlockPtr;
    ULONG LatePackets;
    ULONG i;

    LatePackets = USBPORT_CountLatePackets(Packet, Transfer->Endpoint, Block->StartFrame, Block->NumberOfPackets,
                                           Packet->Get32BitFrameNumber(FdoExtension->MiniPortExt));

    for (i = Transfer->LatePackets; i < Transfer->LatePackets + LatePackets; i++)
    {
        if (Results[i].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW)
            Results[i].Status = USBD_STATUS_ISO_NA_LATE_USBPORT;
    }

    Transfer->LatePackets += LatePackets;
    Block->StartFrame += USBPORT_GetPacketFrames(Transfer->Endpoint, LatePackets);
    Block->NumberOfPackets -= LatePackets;

    if (!Block->NumberOfPackets)
    {
        USBPORT_QueueDoneTransfer(Transfer, USBD_STATUS_SUCCESS);
        return MP_STATUS_SUCCESS;
    }

    if (LatePackets)
    {
        RtlMoveMemory(Block->Packets, &Block->Packets[LatePackets],
                      Block->NumberOfPackets * sizeof(Block->Packets[0]));
    }

    return Packet->SubmitIsoTransfer(FdoExtension->MiniPortExt,
                                     Transfer->Endpoint + 1,
                                     &Transfer->TransferParameters,
                                     Transfer->MiniportTransfer,
                                     Block);
}

/* Status is how the transfer has ended. Its packets get their results, and the status of the request is returned */
USBD_STATUS
USBPORT_EndIsoTransfer(
    _Inout_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS Status)
{
    struct _URB_ISOCH_TRANSFER *Request = &Transfer->Urb->UrbIsochronousTransfer;
    PUSBPORT_ISO_BLOCK_PACKET Packet;
    PUSBD_ISO_PACKET_DESCRIPTOR Result;
    ULONG Length;
    ULONG i;

    Request->ErrorCount = 0;
    Transfer->CompletedTransferLen = 0;

    for (i = 0; i < Request->NumberOfPackets; i++)
    {
        Result = &Request->IsoPacket[i];
        Length = 0;

        if (i >= Transfer->LatePackets)
        {
            Packet = &Transfer->IsoBlockPtr->Packets[i - Transfer->LatePackets];
            Length = Packet->ActualLength;

            /* A device may send less than there is room for */
            Result->Status = Packet->Status == USBD_STATUS_DATA_UNDERRUN ? USBD_STATUS_SUCCESS : Packet->Status;
        }

        if (Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE)
            Result->Length = Length;

        if (Result->Status != USBD_STATUS_SUCCESS)
            Request->ErrorCount++;

        Transfer->CompletedTransferLen += Length;
    }

    if (USBD_SUCCESS(Status) && Request->ErrorCount == Request->NumberOfPackets)
        return USBD_STATUS_ISOCH_REQUEST_FAILED;

    return Status;
}

/* The miniport has written the results into the USBPORT_ISO_BLOCK */
ULONG
NTAPI
USBPORT_CompleteIsoTransfer(
    _In_ PVOID MiniPortExtension,
    _In_ PVOID MiniPortEndpoint,
    _In_ PVOID TransferParameters,
    _In_ ULONG TransferLength)
{
    PUSBPORT_TRANSFER Transfer = CONTAINING_RECORD(TransferParameters, USBPORT_TRANSFER, TransferParameters);

    UNREFERENCED_PARAMETER(MiniPortExtension);
    UNREFERENCED_PARAMETER(MiniPortEndpoint);

    USBPORT_QueueDoneTransfer(Transfer, USBD_STATUS_SUCCESS);

    return TransferLength;
}
