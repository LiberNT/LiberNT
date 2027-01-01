/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Endpoints and their queue heads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

/* EHCI 3.6 and 4.12.2: how far a split transaction is, in the overlay of the queue head */
#define EHCI_SPLIT_STATE_TOKEN   0x00000002
#define EHCI_SPLIT_STATE_BUFFER1 0x000000FF
#define EHCI_SPLIT_STATE_BUFFER2 0x00000FFF

/* Longest wait for the next frame, in microframes */
#define EHCI_FRAME_WAITS 20

VOID
NTAPI
EHCI_QueryEndpointRequirements(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Out_ PUSBPORT_ENDPOINT_REQUIREMENTS Requirements)
{
    UNREFERENCED_PARAMETER(MiniportExtension);

    switch (Properties->TransferType)
    {
        case USBPORT_TRANSFER_TYPE_CONTROL:
            Requirements->HeaderBufferSize = (1 + EHCI_SHORT_QUEUE_TDS) * EHCI_BLOCK_SIZE;
            Requirements->MaxTransferSize = EHCI_MAX_CONTROL_TRANSFER;
            break;

        case USBPORT_TRANSFER_TYPE_BULK:
            Requirements->HeaderBufferSize = (1 + EHCI_BULK_QUEUE_TDS) * EHCI_BLOCK_SIZE;
            Requirements->MaxTransferSize = EHCI_MAX_BULK_TRANSFER;
            break;

        case USBPORT_TRANSFER_TYPE_INTERRUPT:
            Requirements->HeaderBufferSize = (1 + EHCI_SHORT_QUEUE_TDS) * EHCI_BLOCK_SIZE;
            Requirements->MaxTransferSize = EHCI_MAX_INTERRUPT_TRANSFER;
            break;

        /* TODO: isochronous endpoints, EHCI_OpenEndpoint refuses them */
        default:
            Requirements->HeaderBufferSize = 0;
            Requirements->MaxTransferSize = 0;
            break;
    }
}

/*
 * The offset tells the frame that the port driver has booked, for high speed the frame in its lowest bits and then the
 * microframe, and the period is in microframes. Returns NULL when there is no such place.
 */
static
PEHCI_QH
EHCI_FindPeriodicHead(
    _In_ PEHCI_EXTENSION Extension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Out_ PULONG Masks)
{
    ULONG Period = min(Properties->Period, EHCI_PERIODIC_LEAVES);
    ULONG Offset = Properties->ScheduleOffset;
    ULONG Frames = Period;
    ULONG StartMask = 0;
    ULONG Microframe;
    ULONG Shift;

    *Masks = 0;
    if ((Period & (Period - 1)) || Offset >= Period)
        return NULL;

    if (Properties->DeviceSpeed == UsbHighSpeed)
    {
        Frames = max(Period / EHCI_MICROFRAMES, 1);
        Period = min(Period, EHCI_MICROFRAMES);

        BitScanForward(&Shift, Period);
        for (Microframe = EHCI_ReverseBits(Offset / Frames, Shift); Microframe < EHCI_MICROFRAMES; Microframe += Period)
            StartMask |= 1u << Microframe;
        *Masks = EHCI_QH_START_MASK(StartMask);
    }
    else if (Properties->InterruptScheduleMask)
    {
        *Masks = EHCI_QH_START_MASK(Properties->InterruptScheduleMask) |
                 EHCI_QH_COMPLETE_MASK(Properties->SplitCompletionMask);
    }
    else
    {
        return NULL;
    }

    /* The heads of a level lie in the bit-reversed order of their frames */
    BitScanForward(&Shift, Frames);
    return &Extension->Resources->PeriodicHeads[Frames - 1 + EHCI_ReverseBits(Offset % Frames, Shift)];
}

/* What the queue head tells about the device and the endpoint */
static
VOID
EHCI_DescribeEndpoint(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _In_ ULONG Masks)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->Properties;
    PEHCI_QUEUE_HEAD Hw = &Endpoint->QH->Hw;
    ULONG Capabilities = EHCI_QH_ONE_TRANSACTION | Masks;
    ULONG Description;

    Description = EHCI_QH_DEVICE_ADDRESS(Properties->DeviceAddress) |
                  EHCI_QH_ENDPOINT_NUMBER(Properties->EndpointAddress) |
                  EHCI_QH_MAX_PACKET(Properties->MaxPacketSize);

    if (EHCI_IsControlEndpoint(Endpoint))
        Description |= EHCI_QH_TOGGLE_FROM_TD;

    if (Properties->DeviceSpeed == UsbHighSpeed)
    {
        Description |= EHCI_QH_HIGH_SPEED;
    }
    else
    {
        Description |= Properties->DeviceSpeed == UsbLowSpeed ? EHCI_QH_LOW_SPEED : EHCI_QH_FULL_SPEED;
        if (EHCI_IsControlEndpoint(Endpoint))
            Description |= EHCI_QH_SPLIT_CONTROL;

        Capabilities |= EHCI_QH_HUB(Properties->HubAddr) |
                        EHCI_QH_PORT(Properties->TtPortNumber ? Properties->TtPortNumber : Properties->PortNumber);
    }

    Hw->Endpoint = Description;
    Hw->Capabilities = Capabilities;
}

MPSTATUS
NTAPI
EHCI_OpenEndpoint(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Out_ PVOID MiniportEndpoint)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;
    ULONG TdCount;
    ULONG Masks = 0;

    Endpoint->Properties = *Properties;

    switch (Properties->TransferType)
    {
        case USBPORT_TRANSFER_TYPE_CONTROL:
            TdCount = EHCI_SHORT_QUEUE_TDS;
            break;

        case USBPORT_TRANSFER_TYPE_BULK:
            TdCount = EHCI_BULK_QUEUE_TDS;
            break;

        case USBPORT_TRANSFER_TYPE_INTERRUPT:
            TdCount = EHCI_SHORT_QUEUE_TDS;
            Endpoint->PeriodicHead = EHCI_FindPeriodicHead(Extension, Properties, &Masks);
            if (!Endpoint->PeriodicHead)
                return MP_STATUS_FAILURE;
            break;

        /* TODO: isochronous endpoints */
        default:
            return MP_STATUS_NOT_SUPPORTED;
    }

    if (!Properties->BufferVA || Properties->BufferLength < (1 + TdCount) * EHCI_BLOCK_SIZE)
        return MP_STATUS_NO_RESOURCES;

    Endpoint->QH = (PEHCI_QH)Properties->BufferVA;
    RtlZeroMemory(Endpoint->QH, sizeof(*Endpoint->QH));
    Endpoint->QH->PhysicalAddress = Properties->BufferPA;
    Endpoint->QH->Endpoint = Endpoint;
    EHCI_DescribeEndpoint(Endpoint, Masks);
    EHCI_InitializeQueue(Endpoint, TdCount);

    Endpoint->State = USBPORT_ENDPOINT_PAUSED;

    return MP_STATUS_SUCCESS;
}

/* The queue head is out of the schedule, but the controller can be at it until the frame ends */
static
VOID
EHCI_WaitForNextFrame(
    _In_ PEHCI_EXTENSION Extension)
{
    PEHCI_OPERATIONAL_REGISTERS Registers = Extension->Registers;
    ULONG Frame = READ_REGISTER_ULONG(&Registers->FrameIndex) / EHCI_MICROFRAMES;
    ULONG Waits;

    for (Waits = 0; Waits < EHCI_FRAME_WAITS; Waits++)
    {
        if (READ_REGISTER_ULONG(&Registers->FrameIndex) / EHCI_MICROFRAMES != Frame ||
            (READ_REGISTER_ULONG(&Registers->Status) & EHCI_STS_HALTED))
        {
            return;
        }

        KeStallExecutionProcessor(125);
    }
}

/* The transfers of the endpoint stay in its queue */
static
MPSTATUS
EHCI_ChangeEndpoint(
    _Inout_ PEHCI_EXTENSION Extension,
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    PEHCI_QUEUE_TD Overlay = &Endpoint->QH->Hw.Overlay;
    BOOLEAN IsInSchedule = Endpoint->IsInSchedule;
    PEHCI_QH Head;
    ULONG Masks;

    if (!EHCI_IsPeriodicEndpoint(Endpoint))
    {
        Endpoint->Properties = *Properties;
        EHCI_DescribeEndpoint(Endpoint, 0);
        return MP_STATUS_SUCCESS;
    }

    Head = EHCI_FindPeriodicHead(Extension, Properties, &Masks);
    if (!Head)
        return MP_STATUS_FAILURE;

    if (IsInSchedule)
    {
        EHCI_RemoveEndpoint(Extension, Endpoint);
        EHCI_WaitForNextFrame(Extension);
    }

    /* A split transaction that has begun with the old masks begins again */
    if (Properties->DeviceSpeed != UsbHighSpeed)
    {
        Overlay->Token = (Overlay->Token & ~EHCI_SPLIT_STATE_TOKEN) | EHCI_TOKEN_THREE_ERRORS;
        Overlay->Buffer[1] &= ~EHCI_SPLIT_STATE_BUFFER1;
        Overlay->Buffer[2] &= ~EHCI_SPLIT_STATE_BUFFER2;
    }

    Endpoint->Properties = *Properties;
    Endpoint->PeriodicHead = Head;
    EHCI_DescribeEndpoint(Endpoint, Masks);

    if (IsInSchedule)
        EHCI_InsertEndpoint(Extension, Endpoint);

    return MP_STATUS_SUCCESS;
}

/* The device has come back with another address, or the endpoint 0 has got its packet size */
MPSTATUS
NTAPI
EHCI_ReopenEndpoint(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Inout_ PVOID MiniportEndpoint)
{
    return EHCI_ChangeEndpoint(MiniportExtension, MiniportEndpoint, Properties);
}

VOID
NTAPI
EHCI_CloseEndpoint(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ BOOLEAN DisablePeriodic)
{
    PEHCI_EXTENSION Extension = MiniportExtension;

    UNREFERENCED_PARAMETER(DisablePeriodic);

    /* The port driver removes an endpoint first, this is for one that it could not wait for */
    EHCI_RemoveEndpoint(Extension, MiniportEndpoint);
}

/* The port driver has moved the endpoint to other microframes of the translator */
VOID
NTAPI
EHCI_RebalanceEndpoint(
    _In_ PVOID MiniportExtension,
    _In_ PUSBPORT_ENDPOINT_PROPERTIES Properties,
    _Inout_ PVOID MiniportEndpoint)
{
    EHCI_ChangeEndpoint(MiniportExtension, MiniportEndpoint, Properties);
}

/* A control or bulk endpoint gets to a state once the controller has let go of its queue head */
ULONG
NTAPI
EHCI_GetEndpointState(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;

    if (Endpoint->State != USBPORT_ENDPOINT_UNKNOWN)
        return Endpoint->State;

    if (!EHCI_IsPeriodicEndpoint(Endpoint) && !EHCI_IsReclaimed(Extension, Endpoint))
        return USBPORT_ENDPOINT_UNKNOWN;

    if (Endpoint->WantedState == USBPORT_ENDPOINT_ACTIVE)
        EHCI_InsertEndpoint(Extension, Endpoint);

    Endpoint->State = Endpoint->WantedState;
    return Endpoint->State;
}

VOID
NTAPI
EHCI_SetEndpointState(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ ULONG State)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;

    switch (State)
    {
        case USBPORT_ENDPOINT_ACTIVE:
            if (Endpoint->IsInSchedule)
                return;
            break;

        case USBPORT_ENDPOINT_PAUSED:
        case USBPORT_ENDPOINT_REMOVE:
            EHCI_RemoveEndpoint(Extension, Endpoint);
            break;

        default:
            ASSERT(FALSE);
            return;
    }

    Endpoint->WantedState = State;
    Endpoint->State = USBPORT_ENDPOINT_UNKNOWN;
    EHCI_GetEndpointState(Extension, Endpoint);
}

ULONG
NTAPI
EHCI_GetEndpointStatus(
    _In_ PVOID MiniportExtension,
    _In_ PVOID MiniportEndpoint)
{
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;

    UNREFERENCED_PARAMETER(MiniportExtension);

    return Endpoint->IsHalted ? USBPORT_ENDPOINT_HALT : USBPORT_ENDPOINT_RUN;
}

VOID
NTAPI
EHCI_SetEndpointStatus(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ ULONG Status)
{
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;

    UNREFERENCED_PARAMETER(MiniportExtension);

    if (Status == USBPORT_ENDPOINT_RUN &&
        (Endpoint->IsHalted || (Endpoint->QH->Hw.Overlay.Token & EHCI_TOKEN_HALTED)))
    {
        EHCI_RestartQueue(Endpoint);
    }
}

/* The descriptors of a control endpoint bring their toggle */
VOID
NTAPI
EHCI_SetEndpointDataToggle(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ ULONG DataToggle)
{
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;
    PEHCI_QUEUE_TD Overlay;

    UNREFERENCED_PARAMETER(MiniportExtension);

    if (EHCI_IsControlEndpoint(Endpoint))
        return;

    Overlay = &Endpoint->QH->Hw.Overlay;
    Overlay->Token = (Overlay->Token & ~EHCI_TOKEN_DATA1) | (DataToggle ? EHCI_TOKEN_DATA1 : 0);
}
