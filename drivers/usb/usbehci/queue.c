/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfers in the queue of an endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

typedef struct _EHCI_DATA_POSITION
{
    PUSBPORT_SCATTER_GATHER_LIST SgList;
    ULONG Element;
    ULONG Offset;
} EHCI_DATA_POSITION, *PEHCI_DATA_POSITION;

static
VOID
EHCI_ClearTD(
    _Inout_ PEHCI_TD TD)
{
    TD->Hw.Token = 0;
    TD->Hw.NextTD = EHCI_LINK_TERMINATE;
    TD->Hw.AlternateNextTD = EHCI_LINK_TERMINATE;
    RtlZeroMemory(TD->Hw.Buffer, sizeof(TD->Hw.Buffer));
    RtlZeroMemory(TD->Hw.BufferHigh, sizeof(TD->Hw.BufferHigh));
    TD->Next = NULL;
    TD->Length = 0;
}

static
PEHCI_TD
EHCI_AllocateTD(
    _Inout_ PEHCI_ENDPOINT Endpoint)
{
    PEHCI_TD TD = Endpoint->FreeTDs;

    if (TD)
    {
        Endpoint->FreeTDs = TD->Next;
        EHCI_ClearTD(TD);
    }

    return TD;
}

/* From the first to the last one, which follow each other */
static
VOID
EHCI_FreeTDs(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _In_ PEHCI_TD FirstTD,
    _In_ PEHCI_TD LastTD)
{
    LastTD->Next = Endpoint->FreeTDs;
    Endpoint->FreeTDs = FirstTD;
}

/* The controller takes the queue up at this descriptor. It must not be at work on the queue head */
static
VOID
EHCI_PointQueueTo(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _In_ PEHCI_TD TD,
    _In_ ULONG KeptBits)
{
    PEHCI_QUEUE_TD Overlay = &Endpoint->QH->Hw.Overlay;

    Overlay->NextTD = TD->PhysicalAddress;
    Overlay->AlternateNextTD = EHCI_LINK_TERMINATE;
    KeMemoryBarrier();
    Overlay->Token &= KeptBits;
}

static
PEHCI_TD
EHCI_GetPendingTD(
    _In_ PEHCI_ENDPOINT Endpoint)
{
    if (IsListEmpty(&Endpoint->Transfers))
        return Endpoint->EndTD;

    return CONTAINING_RECORD(Endpoint->Transfers.Flink, EHCI_TRANSFER, Link)->CurrentTD;
}

VOID
EHCI_InitializeQueue(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _In_ ULONG TdCount)
{
    PEHCI_TD TDs = (PEHCI_TD)(Endpoint->QH + 1);

    InitializeListHead(&Endpoint->Transfers);

    while (TdCount--)
    {
        TDs[TdCount].PhysicalAddress = Endpoint->QH->PhysicalAddress + (1 + TdCount) * EHCI_BLOCK_SIZE;
        EHCI_FreeTDs(Endpoint, &TDs[TdCount], &TDs[TdCount]);
    }

    Endpoint->EndTD = EHCI_AllocateTD(Endpoint);
    EHCI_PointQueueTo(Endpoint, Endpoint->EndTD, 0);
}

/* After an error: the controller goes on with the next transfer */
VOID
EHCI_RestartQueue(
    _Inout_ PEHCI_ENDPOINT Endpoint)
{
    Endpoint->IsHalted = FALSE;
    EHCI_PointQueueTo(Endpoint, EHCI_GetPendingTD(Endpoint), EHCI_TOKEN_DATA1);
}

static
VOID
EHCI_Advance(
    _Inout_ PEHCI_DATA_POSITION Position,
    _In_ ULONG Length)
{
    PUSBPORT_SCATTER_GATHER_LIST SgList = Position->SgList;

    Position->Offset += Length;
    while (Position->Element < SgList->SgElementCount &&
           Position->Offset >= SgList->SgElement[Position->Element].SgTransferLength)
    {
        Position->Offset -= SgList->SgElement[Position->Element].SgTransferLength;
        Position->Element++;
    }
}

/*
 * EHCI 3.5.4: only the first of the five pages has an offset. Only the last descriptor of a transfer ends with a packet
 * that is not full, the device would take another one for the end. Returns the bytes that the descriptor carries.
 */
static
ULONG
EHCI_MapData(
    _Inout_ PEHCI_DATA_POSITION Position,
    _Inout_ PEHCI_TD TD,
    _In_ ULONG Length,
    _In_ ULONG MaxPacketSize)
{
    EHCI_DATA_POSITION Next = *Position;
    PUSBPORT_SCATTER_GATHER_ELEMENT Element;
    ULONG Mapped = 0;
    ULONG Address;
    ULONG Page;
    ULONG Part;

    for (Page = 0; Page < EHCI_TD_PAGES && Mapped < Length; Page++)
    {
        if (Next.Element >= Next.SgList->SgElementCount)
            break;

        Element = &Next.SgList->SgElement[Next.Element];
        Address = Element->SgPhysicalAddress.LowPart + Next.Offset;
        if (Page && BYTE_OFFSET(Address))
            break;

        Part = min(PAGE_SIZE - BYTE_OFFSET(Address), Element->SgTransferLength - Next.Offset);
        Part = min(Part, Length - Mapped);

        TD->Hw.Buffer[Page] = Address;
        Mapped += Part;
        EHCI_Advance(&Next, Part);

        if (BYTE_OFFSET(Address + Part))
            break;
    }

    if (Mapped < Length)
        Mapped -= Mapped % MaxPacketSize;

    EHCI_Advance(Position, Mapped);
    TD->Length = Mapped;
    return Mapped;
}

/* A transfer without data has one descriptor, and it needs a valid address as well */
static
VOID
EHCI_MapNothing(
    _Inout_ PEHCI_TD TD)
{
    TD->Hw.Buffer[0] = TD->PhysicalAddress;
}

static
PEHCI_TD
EHCI_AppendTD(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _Inout_ PEHCI_TD LastTD)
{
    PEHCI_TD TD = EHCI_AllocateTD(Endpoint);

    if (TD)
    {
        LastTD->Next = TD;
        LastTD->Hw.NextTD = TD->PhysicalAddress;
    }

    return TD;
}

/* Fills the descriptors from TD on. Returns the last one, or NULL when there are not enough */
static
PEHCI_TD
EHCI_BuildData(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _Inout_ PEHCI_TD TD,
    _In_ PUSBPORT_TRANSFER_PARAMETERS Parameters,
    _In_ PUSBPORT_SCATTER_GATHER_LIST SgList,
    _In_ ULONG Token,
    _Out_ MPSTATUS *Status)
{
    ULONG MaxPacketSize = Endpoint->Properties.MaxPacketSize;
    EHCI_DATA_POSITION Position = { SgList, 0, 0 };
    ULONG Left = Parameters->TransferBufferLength;
    ULONG Length;

    *Status = MP_STATUS_SUCCESS;

    for (;;)
    {
        Length = 0;
        if (Left)
        {
            Length = EHCI_MapData(&Position, TD, Left, MaxPacketSize);
            if (!Length)
            {
                *Status = MP_STATUS_FAILURE;
                return NULL;
            }
        }
        else
        {
            EHCI_MapNothing(TD);
        }

        TD->Hw.Token = Token | EHCI_TOKEN_LENGTH(Length);
        Left -= Length;
        if (!Left)
            return TD;

        /* Only the queue head of a control endpoint takes it from here */
        if ((Length / MaxPacketSize) & 1)
            Token ^= EHCI_TOKEN_DATA1;

        TD = EHCI_AppendTD(Endpoint, TD);
        if (!TD)
        {
            *Status = MP_STATUS_NO_RESOURCES;
            return NULL;
        }
    }
}

/* Setup, data and status stage. The tokens other than the first are ready for the controller */
static
PEHCI_TD
EHCI_BuildControl(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _Inout_ PEHCI_TD FirstTD,
    _In_ PUSBPORT_TRANSFER_PARAMETERS Parameters,
    _In_ PUSBPORT_SCATTER_GATHER_LIST SgList,
    _Out_ MPSTATUS *Status)
{
    BOOLEAN IsIn = (Parameters->TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0;
    ULONG Token = EHCI_TOKEN_ACTIVE | EHCI_TOKEN_THREE_ERRORS;
    PEHCI_TD StatusTD;
    PEHCI_TD TD;

    *Status = MP_STATUS_NO_RESOURCES;

    FirstTD->SetupPacket = Parameters->SetupPacket;
    FirstTD->Hw.Buffer[0] = FirstTD->PhysicalAddress + FIELD_OFFSET(EHCI_TD, SetupPacket);
    FirstTD->Hw.Token = EHCI_TOKEN_THREE_ERRORS | EHCI_TOKEN_SETUP | EHCI_TOKEN_LENGTH(sizeof(FirstTD->SetupPacket));

    TD = FirstTD;
    if (Parameters->TransferBufferLength)
    {
        TD = EHCI_AppendTD(Endpoint, TD);
        if (!TD)
            return NULL;

        TD = EHCI_BuildData(Endpoint, TD, Parameters, SgList,
                            Token | EHCI_TOKEN_DATA1 | (IsIn ? EHCI_TOKEN_IN : EHCI_TOKEN_OUT), Status);
        if (!TD)
            return NULL;
        *Status = MP_STATUS_NO_RESOURCES;
    }

    StatusTD = EHCI_AppendTD(Endpoint, TD);
    if (!StatusTD)
        return NULL;

    EHCI_MapNothing(StatusTD);
    StatusTD->Hw.Token = Token | EHCI_TOKEN_DATA1 |
                         (Parameters->TransferBufferLength && IsIn ? EHCI_TOKEN_OUT : EHCI_TOKEN_IN);

    /* A device that has less data than asked for goes on with the status stage */
    for (TD = FirstTD; TD != StatusTD; TD = TD->Next)
        TD->Hw.AlternateNextTD = StatusTD->PhysicalAddress;

    *Status = MP_STATUS_SUCCESS;
    return StatusTD;
}

MPSTATUS
NTAPI
EHCI_SubmitTransfer(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _In_ PUSBPORT_TRANSFER_PARAMETERS Parameters,
    _Out_ PVOID MiniportTransfer,
    _In_ PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;
    PEHCI_TRANSFER Transfer = MiniportTransfer;
    BOOLEAN IsIn = (Parameters->TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0;
    PEHCI_TD FirstTD = Endpoint->EndTD;
    PEHCI_TD LastTD;
    PEHCI_TD EndTD;
    PEHCI_TD TD;
    MPSTATUS Status;

    UNREFERENCED_PARAMETER(MiniportExtension);

    if (EHCI_IsControlEndpoint(Endpoint))
    {
        LastTD = EHCI_BuildControl(Endpoint, FirstTD, Parameters, SgList, &Status);
    }
    else
    {
        LastTD = EHCI_BuildData(Endpoint, FirstTD, Parameters, SgList,
                                EHCI_TOKEN_THREE_ERRORS | (IsIn ? EHCI_TOKEN_IN : EHCI_TOKEN_OUT), &Status);
    }

    EndTD = LastTD ? EHCI_AppendTD(Endpoint, LastTD) : NULL;
    if (!EndTD)
    {
        /* The first descriptor stays the end of the queue, the controller has seen nothing of the others */
        for (LastTD = FirstTD; LastTD->Next; LastTD = LastTD->Next);
        if (FirstTD->Next)
            EHCI_FreeTDs(Endpoint, FirstTD->Next, LastTD);
        EHCI_ClearTD(FirstTD);
        return Status == MP_STATUS_SUCCESS ? MP_STATUS_NO_RESOURCES : Status;
    }

    LastTD->Hw.Token |= EHCI_TOKEN_INTERRUPT;

    if (!EHCI_IsControlEndpoint(Endpoint))
    {
        /* A short packet ends the transfer */
        for (TD = FirstTD; TD != EndTD; TD = TD->Next)
        {
            TD->Hw.AlternateNextTD = EndTD->PhysicalAddress;
            if (TD != FirstTD)
                TD->Hw.Token |= EHCI_TOKEN_ACTIVE;
        }
    }

    RtlZeroMemory(Transfer, sizeof(*Transfer));
    Transfer->Parameters = Parameters;
    Transfer->FirstTD = FirstTD;
    Transfer->CurrentTD = FirstTD;
    Transfer->LastTD = LastTD;
    InsertTailList(&Endpoint->Transfers, &Transfer->Link);
    Endpoint->EndTD = EndTD;

    /* From here on the controller can come across it */
    KeMemoryBarrier();
    FirstTD->Hw.Token |= EHCI_TOKEN_ACTIVE;

    return MP_STATUS_SUCCESS;
}

static
VOID
EHCI_ReplaceLink(
    _Inout_ PEHCI_QUEUE_TD Hw,
    _In_ PEHCI_TD OldTD,
    _In_ PEHCI_TD NewTD)
{
    if (Hw->NextTD == OldTD->PhysicalAddress)
        Hw->NextTD = NewTD->PhysicalAddress;
    if (Hw->AlternateNextTD == OldTD->PhysicalAddress)
        Hw->AlternateNextTD = NewTD->PhysicalAddress;
}

/* The port driver has paused the endpoint: the controller has let go of its queue head */
VOID
NTAPI
EHCI_AbortTransfer(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint,
    _Inout_ PVOID MiniportTransfer,
    _Out_ PULONG CompletedLength)
{
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;
    PEHCI_TRANSFER Transfer = MiniportTransfer;
    PEHCI_QUEUE_HEAD Hw = &Endpoint->QH->Hw;
    BOOLEAN IsFirst = Endpoint->Transfers.Flink == &Transfer->Link;
    PEHCI_TD NextTD = Transfer->LastTD->Next;
    ULONG KeptBits = EHCI_TOKEN_DATA1;
    PEHCI_TRANSFER Previous;
    ULONG Token;
    PEHCI_TD TD;

    UNREFERENCED_PARAMETER(MiniportExtension);

    /* What the controller has done since the last poll, the descriptor that it was at included */
    for (TD = Transfer->CurrentTD; TD != NextTD; TD = TD->Next)
    {
        Token = TD->Hw.Token;
        if (Token & EHCI_TOKEN_ACTIVE)
        {
            if ((Hw->Overlay.Token & EHCI_TOKEN_ACTIVE) && (Hw->CurrentTD & EHCI_LINK_ADDRESS) == TD->PhysicalAddress &&
                TD->Length)
            {
                Transfer->CompletedLength += TD->Length - EHCI_TOKEN_BYTES(Hw->Overlay.Token);
            }
            break;
        }

        if (!TD->Length)
            continue;

        Transfer->CompletedLength += TD->Length - EHCI_TOKEN_BYTES(Token);
        if (EHCI_TOKEN_BYTES(Token))
            break;
    }

    *CompletedLength = Transfer->CompletedLength;

    if (!IsFirst)
    {
        Previous = CONTAINING_RECORD(Transfer->Link.Blink, EHCI_TRANSFER, Link);
        for (TD = Previous->FirstTD; TD != Transfer->FirstTD; TD = TD->Next)
            EHCI_ReplaceLink(&TD->Hw, Transfer->FirstTD, NextTD);

        EHCI_ReplaceLink(&Hw->Overlay, Transfer->FirstTD, NextTD);
        Previous->LastTD->Next = NextTD;
    }

    RemoveEntryList(&Transfer->Link);
    EHCI_FreeTDs(Endpoint, Transfer->FirstTD, Transfer->LastTD);

    /* An error that nobody has polled: a control endpoint goes on with the next request, others wait for their reset */
    if (!EHCI_IsControlEndpoint(Endpoint))
        KeptBits |= EHCI_TOKEN_HALTED;

    if (IsFirst)
        EHCI_PointQueueTo(Endpoint, EHCI_GetPendingTD(Endpoint), KeptBits);
}

static
USBD_STATUS
EHCI_GetError(
    _In_ ULONG Token)
{
    if (Token & EHCI_TOKEN_TRANSACTION_ERROR)
        return USBD_STATUS_XACT_ERROR;
    if (Token & EHCI_TOKEN_BABBLE)
        return USBD_STATUS_BABBLE_DETECTED;
    if (Token & EHCI_TOKEN_BUFFER_ERROR)
        return USBD_STATUS_DATA_BUFFER_ERROR;
    if (Token & EHCI_TOKEN_MISSED_MICROFRAME)
        return USBD_STATUS_XACT_ERROR;

    return USBD_STATUS_STALL_PID;
}

/* Returns FALSE while the controller has work with the transfer */
static
BOOLEAN
EHCI_IsTransferDone(
    _Inout_ PEHCI_ENDPOINT Endpoint,
    _Inout_ PEHCI_TRANSFER Transfer,
    _Out_ USBD_STATUS *Status)
{
    PEHCI_TD TD;
    ULONG Token;

    *Status = USBD_STATUS_SUCCESS;

    for (;;)
    {
        TD = Transfer->CurrentTD;
        Token = *(volatile ULONG *)&TD->Hw.Token;
        if (Token & EHCI_TOKEN_ACTIVE)
            return FALSE;

        /* The setup packet and the status stage have no length */
        if (TD->Length)
            Transfer->CompletedLength += TD->Length - EHCI_TOKEN_BYTES(Token);

        if (Token & EHCI_TOKEN_HALTED)
        {
            *Status = EHCI_GetError(Token);
            Endpoint->IsHalted = TRUE;
            return TRUE;
        }

        if (TD == Transfer->LastTD)
            return TRUE;

        if (!EHCI_TOKEN_BYTES(Token))
            Transfer->CurrentTD = TD->Next;
        else if (EHCI_IsControlEndpoint(Endpoint))
            Transfer->CurrentTD = Transfer->LastTD;
        else
            return TRUE;
    }
}

VOID
NTAPI
EHCI_PollEndpoint(
    _In_ PVOID MiniportExtension,
    _Inout_ PVOID MiniportEndpoint)
{
    PEHCI_EXTENSION Extension = MiniportExtension;
    PEHCI_ENDPOINT Endpoint = MiniportEndpoint;
    PEHCI_TRANSFER Transfer;
    USBD_STATUS Status;

    if (Extension->IsScheduleLate)
        EHCI_UpdateSchedules(Extension);

    while (!IsListEmpty(&Endpoint->Transfers))
    {
        Transfer = CONTAINING_RECORD(Endpoint->Transfers.Flink, EHCI_TRANSFER, Link);
        if (!EHCI_IsTransferDone(Endpoint, Transfer, &Status))
            break;

        RemoveEntryList(&Transfer->Link);
        EHCI_FreeTDs(Endpoint, Transfer->FirstTD, Transfer->LastTD);

        /* USB 2.0, 8.5.3.4: the next SETUP packet ends the error of a control endpoint */
        if (Endpoint->IsHalted && EHCI_IsControlEndpoint(Endpoint))
            EHCI_RestartQueue(Endpoint);

        EHCI_Port.UsbPortCompleteTransfer(Extension, Endpoint, Transfer->Parameters, Status, Transfer->CompletedLength);
    }
}
