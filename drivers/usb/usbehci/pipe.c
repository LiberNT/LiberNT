/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Endpoints
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

/* A device that has nothing to say is asked again only after so many turns of the ring */
#define NAK_RELOAD 4

/* The address of the translator in the controller itself, for which the port driver gives no hub */
#define NO_HUB MAXUSHORT

static const struct
{
    ULONG Slots;
    ULONG LongestTransfer;
} Kinds[] =
{
    [USBPORT_TRANSFER_TYPE_CONTROL] = { 26, 0x10000 },
    [USBPORT_TRANSFER_TYPE_BULK] = { 510, 0x400000 },
    [USBPORT_TRANSFER_TYPE_INTERRUPT] = { 30, 0x10000 }
};

static ULONG MemorySize(ULONG Type)
{
    const ULONG PerSlot = sizeof(EHCI_QTD) + (Type == USBPORT_TRANSFER_TYPE_CONTROL ? sizeof(USB_DEFAULT_PIPE_SETUP_PACKET) : 0);

    return sizeof(EHCI_QH) + Kinds[Type].Slots * PerSlot;
}

static BOOLEAN IsKnownType(ULONG Type)
{
    return Type < RTL_NUMBER_OF(Kinds) && Kinds[Type].Slots;
}

VOID NTAPI EhciQueryEndpointRequirements(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PUSBPORT_ENDPOINT_REQUIREMENTS Requirements)
{
    const ULONG Type = Properties->TransferType;

    UNREFERENCED_PARAMETER(Extension);

    Requirements->HeaderBufferSize = IsKnownType(Type) ? MemorySize(Type) : 0;
    Requirements->MaxTransferSize = IsKnownType(Type) ? Kinds[Type].LongestTransfer : 0;
}

/* EHCI 3.6.2. FALSE, and nothing has changed, when the controller cannot work with the endpoint */
static BOOLEAN Describe(PEHCI_PIPE Pipe, PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    const BOOLEAN IsInterrupt = Pipe->Type == USBPORT_TRANSFER_TYPE_INTERRUPT, HasStages = Pipe->Type == USBPORT_TRANSFER_TYPE_CONTROL;
    ULONG Endpoint, Schedule, Burst = 1;

    if (!Properties->MaxPacketSize || Properties->MaxPacketSize > 1024)
        return FALSE;

    Endpoint = Properties->DeviceAddress | QH_ENDPOINT(Properties->EndpointAddress & 15u) | QH_PACKET(Properties->MaxPacketSize);
    if (HasStages)
        Endpoint |= QH_DTC;

    if (Properties->DeviceSpeed == UsbHighSpeed)
    {
        Endpoint |= QH_HIGH_SPEED | QH_RL(IsInterrupt ? 0 : NAK_RELOAD);
        if (IsInterrupt && Properties->TransactionPerMicroframe)
            Burst = min(Properties->TransactionPerMicroframe, 3);
        Schedule = QH_MULT(Burst);
    }
    else
    {
        Endpoint |= (Properties->DeviceSpeed == UsbLowSpeed ? QH_LOW_SPEED : QH_FULL_SPEED) | (HasStages ? QH_C : 0);
        Schedule = QH_MULT(Burst) | QH_PORT((ULONG)Properties->TtPortNumber);
        if (Properties->HubAddr != NO_HUB)
            Schedule |= QH_HUB((ULONG)Properties->HubAddr);
    }

    if (IsInterrupt && !EhciPlaceInFrames(Pipe, Properties, &Schedule))
        return FALSE;
    Pipe->PacketSize = Properties->MaxPacketSize;
    Pipe->Head->Endpoint = Endpoint;
    Pipe->Head->Schedule = Schedule;
    return TRUE;
}

MPSTATUS NTAPI EhciOpenEndpoint(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID Endpoint)
{
    const ULONG Type = Properties->TransferType;
    PEHCI_PIPE Pipe = Endpoint;

    UNREFERENCED_PARAMETER(Extension);

    if (!IsKnownType(Type))
        return MP_STATUS_NOT_SUPPORTED;
    if (!Properties->BufferVA || Properties->BufferLength < MemorySize(Type))
        return MP_STATUS_NO_RESOURCES;

    RtlZeroMemory(Pipe, sizeof(*Pipe));
    RtlZeroMemory((PVOID)Properties->BufferVA, MemorySize(Type));
    InitializeListHead(&Pipe->Jobs);
    Pipe->Type = Type;
    Pipe->IsIn = Properties->Direction != USBPORT_TRANSFER_DIRECTION_OUT;
    Pipe->SlotCount = Kinds[Type].Slots;
    Pipe->Address = Properties->BufferPA + Pipe->SlotCount * sizeof(EHCI_QTD);
    Pipe->Slots = (PEHCI_QTD)Properties->BufferVA;
    Pipe->Head = (PEHCI_QH)(Pipe->Slots + Pipe->SlotCount);
    if (Type == USBPORT_TRANSFER_TYPE_CONTROL)
        Pipe->Setups = (PUSB_DEFAULT_PIPE_SETUP_PACKET)(Pipe->Head + 1);
    if (!Describe(Pipe, Properties))
        return MP_STATUS_FAILURE;
    EhciMakeSlots(Pipe);
    return MP_STATUS_SUCCESS;
}

/* A queue head in the frames is taken out of them first. One in the ring takes another address between two transactions */
static MPSTATUS Change(PEHCI_HOST Host, PEHCI_PIPE Pipe, PUSBPORT_ENDPOINT_PROPERTIES Properties)
{
    const BOOLEAN IsInFrames = Pipe->Type == USBPORT_TRANSFER_TYPE_INTERRUPT && Pipe->Place == EhciScheduled;
    BOOLEAN IsGood;

    if (IsInFrames)
    {
        EhciLeaveFrames(Host, Pipe);
        EhciAwaitNextFrame(Host);
    }
    IsGood = Describe(Pipe, Properties);
    if (IsInFrames)
        EhciEnterFrames(Host, Pipe);
    return IsGood ? MP_STATUS_SUCCESS : MP_STATUS_FAILURE;
}

MPSTATUS NTAPI EhciReopenEndpoint(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID Endpoint)
{
    return Change(Extension, Endpoint, Properties);
}

VOID NTAPI EhciRebalanceEndpoint(PVOID Extension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID Endpoint)
{
    Change(Extension, Endpoint, Properties);
}

/* At once, and not before the controller is through with the queue head */
static VOID TakeAway(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    if (!Host->IsRunning || Pipe->Place == EhciOutside)
        return;
    if (Pipe->Type == USBPORT_TRANSFER_TYPE_INTERRUPT)
    {
        EhciLeaveFrames(Host, Pipe);
        EhciAwaitNextFrame(Host);
    }
    else
    {
        EhciForceOut(Host, Pipe);
    }
}

VOID NTAPI EhciCloseEndpoint(PVOID Extension, PVOID Endpoint, BOOLEAN IsLastPeriodic)
{
    UNREFERENCED_PARAMETER(IsLastPeriodic);

    TakeAway(Extension, Endpoint);
}

static VOID BringBack(PEHCI_HOST Host, PEHCI_PIPE Pipe)
{
    if (Pipe->Type == USBPORT_TRANSFER_TYPE_INTERRUPT)
    {
        EhciEnterFrames(Host, Pipe);
        return;
    }
    EhciEnterRing(Host, Pipe);
    if (!IsListEmpty(&Pipe->Jobs))
        EhciUseSchedule(Host, USBCMD_ASE);
}

VOID NTAPI EhciSetEndpointState(PVOID Extension, PVOID Endpoint, ULONG State)
{
    PEHCI_HOST Host = Extension;
    PEHCI_PIPE Pipe = Endpoint;

    Pipe->IsActive = State == USBPORT_ENDPOINT_ACTIVE;
    Pipe->IsRemoved = State == USBPORT_ENDPOINT_REMOVE;
    if (!Host->IsRunning)
        return;
    if (Pipe->IsActive)
        BringBack(Host, Pipe);
    else if (Pipe->Type == USBPORT_TRANSFER_TYPE_INTERRUPT)
        EhciLeaveFrames(Host, Pipe);
    else
        EhciLeaveRing(Host, Pipe);
}

ULONG NTAPI EhciGetEndpointState(PVOID Extension, PVOID Endpoint)
{
    PEHCI_PIPE Pipe = Endpoint;

    if (Pipe->Place == EhciLeaving)
        EhciServeSchedules(Extension);
    if (Pipe->Place == EhciLeaving)
        return USBPORT_ENDPOINT_UNKNOWN;
    if (Pipe->IsRemoved)
        return USBPORT_ENDPOINT_REMOVE;
    return Pipe->IsActive ? USBPORT_ENDPOINT_ACTIVE : USBPORT_ENDPOINT_PAUSED;
}

/* The next request of a control endpoint ends its error, so that one never halts */
ULONG NTAPI EhciGetEndpointStatus(PVOID Extension, PVOID Endpoint)
{
    PEHCI_PIPE Pipe = Endpoint;

    UNREFERENCED_PARAMETER(Extension);

    if (Pipe->Type == USBPORT_TRANSFER_TYPE_CONTROL || !(Pipe->Head->Work.Token & QTD_HALTED))
        return USBPORT_ENDPOINT_RUN;
    return USBPORT_ENDPOINT_HALT;
}

/* The crash dump gives up a transfer like this, and needs the memory of it */
static VOID DropDumpTransfer(PEHCI_HOST Host, PEHCI_PIPE Pipe, PEHCI_JOB Job)
{
    const BOOLEAN WasScheduled = Pipe->Place == EhciScheduled;
    PUSBPORT_TRANSFER_PARAMETERS Ticket = Job->Ticket;
    ULONG Length = 0;

    TakeAway(Host, Pipe);
    EhciAbortTransfer(Host, Pipe, Job, &Length);
    if (WasScheduled && Host->IsRunning)
        BringBack(Host, Pipe);
    EhciPacket.UsbPortCompleteTransfer(Host, Pipe, Ticket, USBD_STATUS_CANCELED, Length);
}

VOID NTAPI EhciSetEndpointStatus(PVOID Extension, PVOID Endpoint, ULONG Status)
{
    PEHCI_PIPE Pipe = Endpoint;
    PEHCI_JOB Job;

    if (Status != USBPORT_ENDPOINT_RUN)
        return;
    Job = EhciFindCurrentJob(Pipe);
    if (Job && (Job->Ticket->TransferFlags & USBPORT_TRANSFER_FLAG_DUMP))
        DropDumpTransfer(Extension, Pipe, Job);
    if (Pipe->Head->Work.Token & QTD_HALTED)
        Pipe->Head->Work.Token &= ~QTD_HALTED;
}

/* The slots of a control endpoint bring their own */
VOID NTAPI EhciSetEndpointDataToggle(PVOID Extension, PVOID Endpoint, ULONG Toggle)
{
    PEHCI_PIPE Pipe = Endpoint;
    const ULONG Token = Pipe->Head->Work.Token & ~QTD_TOGGLE;

    UNREFERENCED_PARAMETER(Extension);

    Pipe->Head->Work.Token = Token | (Toggle ? QTD_TOGGLE : 0);
}
