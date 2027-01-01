/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Visits to an endpoint: transfers are sent and taken back, and a removed endpoint is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

/* Returns FALSE while the controller can still read the packets of an isochronous transfer */
static
BOOLEAN
USBPORT_TakeTransferBack(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG CompletedLength = 0;
    BOOLEAN IsAborted = FALSE;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    if ((Transfer->Flags & USBPORT_TRANSFER_SUBMITTED) && !USBPORT_IsEndpointLost(Endpoint))
    {
        /* A pause does not take the packets off the frame list. The miniport for USB 3 stops the endpoint instead */
        if ((Transfer->Flags & USBPORT_TRANSFER_ISO) && !(Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) &&
            (LONG)(USBPORT_GetIsoEndFrame(Transfer) - Packet->Get32BitFrameNumber(FdoExtension->MiniPortExt)) > 0)
        {
            KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
            return FALSE;
        }

        Packet->AbortTransfer(FdoExtension->MiniPortExt, Endpoint + 1, Transfer->MiniportTransfer, &CompletedLength);
        IsAborted = TRUE;
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    if (IsAborted)
    {
        /* The miniport can complete a transfer that it is asked to abort */
        if (ReadAcquire((volatile LONG *)&Transfer->Flags) & USBPORT_TRANSFER_COMPLETED)
            return TRUE;

        Transfer->MovedLength = CompletedLength;

        if (USBPORT_HasTtBuffer(Endpoint))
            InterlockedOr((PLONG)&Endpoint->Flags, USBPORT_ENDPOINT_TT_BUFFER);
    }

    if (Transfer->Flags & USBPORT_TRANSFER_PART)
    {
        USBPORT_CancelSplitTransfer(Transfer);
        return TRUE;
    }

    RemoveEntryList(&Transfer->TransferLink);
    InsertTailList(&Endpoint->CancelledTransfers, &Transfer->TransferLink);

    return TRUE;
}

static
BOOLEAN
USBPORT_TakeTransfersBack(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_TRANSFER Transfer;
    PLIST_ENTRY Entry = Endpoint->TransferList.Flink;

    while (Entry != &Endpoint->TransferList)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);
        Entry = Entry->Flink;

        if (!(Transfer->Flags & USBPORT_TRANSFER_COMPLETED) &&
            (Transfer->Flags & (USBPORT_TRANSFER_CANCELLED | USBPORT_TRANSFER_ABORTED)) &&
            !USBPORT_TakeTransferBack(FdoExtension, Endpoint, Transfer))
        {
            return FALSE;
        }
    }

    return TRUE;
}

/* Returns FALSE when the endpoint is lost, the transfer then waits until it is aborted */
static
BOOLEAN
USBPORT_SubmitTransfer(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer,
    _Out_ MPSTATUS *MpStatus)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsLost;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    IsLost = USBPORT_IsEndpointLost(Endpoint);

    if (!IsLost)
    {
        if (Transfer->TimeOut && !Transfer->Time.QuadPart)
            Transfer->Time.QuadPart = KeQueryInterruptTime() + Transfer->TimeOut * 10000ULL;

        if (Transfer->Flags & USBPORT_TRANSFER_ISO)
        {
            *MpStatus = USBPORT_SubmitIsoTransfer(Transfer);
        }
        else
        {
            *MpStatus = Packet->SubmitTransfer(FdoExtension->MiniPortExt, Endpoint + 1, &Transfer->TransferParameters,
                                               Transfer->MiniportTransfer, &Transfer->SgList);
        }
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    return !IsLost;
}

static
VOID
USBPORT_FailTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ MPSTATUS MpStatus)
{
    USBD_STATUS Status = USBD_STATUS_REQUEST_FAILED;

    if (MpStatus == MP_STATUS_NO_RESOURCES)
        Status = USBD_STATUS_INSUFFICIENT_RESOURCES;
    else if (MpStatus == MP_STATUS_NO_BANDWIDTH)
        Status = USBD_STATUS_NO_BANDWIDTH;
    else if (MpStatus == MP_STATUS_NOT_SUPPORTED)
        Status = USBD_STATUS_NOT_SUPPORTED;

    USBPORT_QueueDoneTransfer(Transfer, Status);
}

/* Transfers of one stream keep their order, those of different streams do not wait. Waiting is in front of Transfer */
static
BOOLEAN
USBPORT_IsStreamWaiting(
    _In_ PUSBPORT_TRANSFER Waiting,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    while (Waiting != Transfer)
    {
        if (Waiting->TransferParameters.Reserved2 == Transfer->TransferParameters.Reserved2 &&
            !(Waiting->Flags & (USBPORT_TRANSFER_SUBMITTED | USBPORT_TRANSFER_COMPLETED)))
        {
            return TRUE;
        }

        Waiting = CONTAINING_RECORD(Waiting->TransferLink.Flink, USBPORT_TRANSFER, TransferLink);
    }

    return FALSE;
}

/* Returns the state that the endpoint needs next: transfers are only taken back from a paused endpoint */
static
ULONG
USBPORT_SendTransfers(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG TransferType = Endpoint->EndpointProperties.TransferType;
    BOOLEAN TakesSeveral;
    PUSBPORT_TRANSFER InFlight = NULL;
    PUSBPORT_TRANSFER Waiting = NULL;
    PUSBPORT_TRANSFER Transfer;
    MPSTATUS MpStatus;
    PLIST_ENTRY Entry;

    TakesSeveral = TransferType == USBPORT_TRANSFER_TYPE_ISOCHRONOUS ||
                   ((Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) && TransferType != USBPORT_TRANSFER_TYPE_CONTROL);

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);

        if (Transfer->Flags & USBPORT_TRANSFER_COMPLETED)
            continue;

        if (Transfer->Flags & (USBPORT_TRANSFER_CANCELLED | USBPORT_TRANSFER_ABORTED))
            return USBPORT_ENDPOINT_PAUSED;

        if (!(Transfer->Flags & USBPORT_TRANSFER_SUBMITTED))
        {
            if (Waiting && USBPORT_IsStreamWaiting(Waiting, Transfer))
                continue;

            if (Transfer->Flags & USBPORT_TRANSFER_PART)
            {
                /* A part that ends short is the end of its request, so the next one waits until it has ended */
                if (InFlight && InFlight->ParentTransfer == Transfer->ParentTransfer)
                {
                    if (!Waiting)
                        Waiting = Transfer;

                    continue;
                }

                if (USBPORT_IsPartCompleted(Transfer))
                    continue;
            }

            if (!USBPORT_FitsFrameList(Transfer))
            {
                USBPORT_VisitAfterFrame(Endpoint);
                break;
            }

            if (!USBPORT_SubmitTransfer(FdoExtension, Endpoint, Transfer, &MpStatus))
                continue;

            /* The miniport asks for another visit once it has room again */
            if (MpStatus == MP_STATUS_BUSY || (MpStatus == MP_STATUS_NO_RESOURCES && InFlight))
                break;

            if (MpStatus != MP_STATUS_SUCCESS)
            {
                USBPORT_FailTransfer(Transfer, MpStatus);
                break;
            }

            InterlockedOr((PLONG)&Transfer->Flags, USBPORT_TRANSFER_SUBMITTED);
        }

        if (!TakesSeveral)
            break;

        InFlight = Transfer;
    }

    return USBPORT_ENDPOINT_ACTIVE;
}

static
VOID
USBPORT_DmaEndpointWorker(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_CONTROLLER FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    ULONG NextState;
    ULONG State;

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointLock);

    State = USBPORT_GetEndpointState(Endpoint);
    NextState = State;

    if (State == USBPORT_ENDPOINT_ACTIVE)
    {
        NextState = USBPORT_SendTransfers(FdoExtension, Endpoint);
    }
    else if (State == USBPORT_ENDPOINT_PAUSED ||
             USBPORT_IsEndpointGivenUp(Endpoint, &FdoExtension->MiniPortInterface->Packet))
    {
        if (USBPORT_TakeTransfersBack(FdoExtension, Endpoint))
            NextState = USBPORT_ENDPOINT_ACTIVE;
        else
            USBPORT_VisitAfterFrame(Endpoint);
    }

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointLock);

    USBPORT_FlushCancelList(Endpoint);

    if (NextState != State)
    {
        KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointLock);

        /* An endpoint that is given up is not started again, the next abort or USBPORT_ClosePipe asks for a visit */
        if (NextState != USBPORT_ENDPOINT_ACTIVE ||
            !(USBPORT_IsEndpointLost(Endpoint) || (Endpoint->Flags & USBPORT_ENDPOINT_ABORTING)))
        {
            USBPORT_SetEndpointState(Endpoint, NextState);
        }

        KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointLock);
    }
}

/* Returns FALSE when the endpoint stays locked until its transaction translator is cleared */
static
BOOLEAN
USBPORT_PollEndpoint(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    ULONG Status = USBPORT_ENDPOINT_RUN;

    if (Endpoint->Flags & USBPORT_ENDPOINT_HUB_CONTROL)
        return TRUE;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    if (!USBPORT_IsEndpointLost(Endpoint))
    {
        Packet->PollEndpoint(FdoExtension->MiniPortExt, Endpoint + 1);

        if (Endpoint->TtExtension && Packet->GetEndpointStatus && Packet->SetEndpointStatus)
            Status = Packet->GetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1);
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    if (!(Status & USBPORT_ENDPOINT_TT_BUFFER_DIRTY))
        return TRUE;

    if (USBPORT_QueueTtClear(Endpoint))
        return FALSE;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
    if (!USBPORT_IsEndpointLost(Endpoint))
        Packet->SetEndpointStatus(FdoExtension->MiniPortExt, Endpoint + 1, USBPORT_ENDPOINT_RUN);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    return TRUE;
}

/* Returns FALSE while a state change is under way that a frame or the miniport will finish */
static
BOOLEAN
USBPORT_SettleState(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    BOOLEAN IsSettled;

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateLock);

    if (USBPORT_IsEndpointGivenUp(Endpoint, &FdoExtension->MiniPortInterface->Packet))
        Endpoint->StateLast = Endpoint->StateNext;
    IsSettled = Endpoint->StateLast == Endpoint->StateNext;

    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateLock);

    return IsSettled;
}

/*
 * The caller does not have to come again: whoever holds the endpoint asks for a visit when it is released,
 * and USBPORT_RunInterruptWork asks for one when a state change is through.
 */
VOID
NTAPI
USBPORT_EndpointWorker(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ BOOLEAN IsLocked)
{
    PUSBPORT_CONTROLLER FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    BOOLEAN HasTransfers;
    BOOLEAN IsSettled;
    ULONG State;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (!IsLocked && InterlockedIncrement(&Endpoint->LockCounter) != 0)
    {
        InterlockedOr((PLONG)&Endpoint->Flags, USBPORT_ENDPOINT_REVISIT);
        USBPORT_ReleaseEndpointLock(Endpoint);
        return;
    }

    InterlockedAnd((PLONG)&Endpoint->Flags, ~USBPORT_ENDPOINT_REVISIT);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointLock);

    State = USBPORT_GetEndpointState(Endpoint);

    if (State != USBPORT_ENDPOINT_CLOSED && !USBPORT_PollEndpoint(FdoExtension, Endpoint))
    {
        KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointLock);
        return;
    }

    if (State == USBPORT_ENDPOINT_REMOVE)
    {
        KeAcquireSpinLockAtDpcLevel(&Endpoint->StateLock);
        Endpoint->StateLast = USBPORT_ENDPOINT_CLOSED;
        Endpoint->StateNext = USBPORT_ENDPOINT_CLOSED;
        KeReleaseSpinLockFromDpcLevel(&Endpoint->StateLock);
    }

    HasTransfers = !IsListEmpty(&Endpoint->WaitingTransfers) ||
                   !IsListEmpty(&Endpoint->TransferList) ||
                   !IsListEmpty(&Endpoint->CancelledTransfers);

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointLock);

    if (State == USBPORT_ENDPOINT_REMOVE || State == USBPORT_ENDPOINT_CLOSED)
    {
        if (State == USBPORT_ENDPOINT_REMOVE)
        {
            ExInterlockedInsertTailList(&FdoExtension->ClosedEndpoints,
                                        &Endpoint->ClosedLink,
                                        &FdoExtension->ClosedEndpointsLock);
        }

        USBPORT_ReleaseEndpointLock(Endpoint);
        return;
    }

    IsSettled = !HasTransfers || USBPORT_SettleState(FdoExtension, Endpoint);

    if (IsSettled)
    {
        if (HasTransfers && !Endpoint->EndpointWorker)
            USBPORT_RootHubEndpointWorker(Endpoint);
        else if (HasTransfers)
            USBPORT_DmaEndpointWorker(Endpoint);

        USBPORT_FlushAbortList(Endpoint);
    }

    /* The next transfer waits until the translator is ready for it */
    if ((InterlockedAnd((PLONG)&Endpoint->Flags, ~USBPORT_ENDPOINT_TT_BUFFER) & USBPORT_ENDPOINT_TT_BUFFER) &&
        USBPORT_QueueTtClear(Endpoint))
    {
        return;
    }

    USBPORT_ReleaseEndpointLock(Endpoint);
}
