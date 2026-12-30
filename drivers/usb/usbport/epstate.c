/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requested and reached states of endpoints and who visits them after a change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

ULONG
NTAPI
USBPORT_GetEndpointState(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    ULONG State;

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateChangeSpinLock);
    State = Endpoint->StateLast == Endpoint->StateNext ? Endpoint->StateLast : USBPORT_ENDPOINT_UNKNOWN;
    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateChangeSpinLock);

    return State;
}

/* ExInterlockedRemoveHeadList leaves the links of the entry it takes off as they were */
static
BOOLEAN
USBPORT_IsStateChangeQueued(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PLIST_ENTRY Entry;

    for (Entry = FdoExtension->EpStateChangeList.Flink; Entry != &FdoExtension->EpStateChangeList; Entry = Entry->Flink)
    {
        if (Entry == &Endpoint->StateChangeLink)
            return TRUE;
    }

    return FALSE;
}

VOID
NTAPI
USBPORT_QueueEndpointStateChange(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ BOOLEAN AtHead)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EpStateChangeSpinLock, &OldIrql);

    if (!USBPORT_IsStateChangeQueued(FdoExtension, Endpoint))
    {
        if (AtHead)
            InsertHeadList(&FdoExtension->EpStateChangeList, &Endpoint->StateChangeLink);
        else
            InsertTailList(&FdoExtension->EpStateChangeList, &Endpoint->StateChangeLink);
    }

    KeReleaseSpinLock(&FdoExtension->EpStateChangeSpinLock, OldIrql);
}

VOID
USBPORT_PurgeEndpointStateChange(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EpStateChangeSpinLock, &OldIrql);

    if (USBPORT_IsStateChangeQueued(FdoExtension, Endpoint))
        RemoveEntryList(&Endpoint->StateChangeLink);

    KeReleaseSpinLock(&FdoExtension->EpStateChangeSpinLock, OldIrql);
}

/* USBPORT_IsrDpcHandler uses an endpoint after it took the state change off the list; none does while they are blocked */
KIRQL
USBPORT_BlockStateChanges(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    while (InterlockedCompareExchange(&FdoExtension->IsrDpcHandlerCounter, 0, -1) != -1)
    {
        KeLowerIrql(OldIrql);
        USBPORT_Wait(FdoDevice, 1);
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    }

    return OldIrql;
}

/* USBPORT_WorkerRequestDpc visits nobody while they are blocked: returns TRUE when the worker thread has to do that */
BOOLEAN
USBPORT_UnblockStateChanges(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ KIRQL OldIrql)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN HasWork;

    InterlockedDecrement(&FdoExtension->IsrDpcHandlerCounter);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->EndpointListSpinLock);
    HasWork = !IsListEmpty(&FdoExtension->WorkerList);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->EndpointListSpinLock);

    KeLowerIrql(OldIrql);

    return HasWork;
}

static
VOID
USBPORT_QueueForNextFrame(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Endpoint->FdoDevice->DeviceExtension;

    USBPORT_QueueEndpointStateChange(Endpoint, FALSE);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
    if (!USBPORT_IsEndpointLost(Endpoint))
        FdoExtension->MiniPortInterface->Packet.InterruptNextSOF(FdoExtension->MiniPortExt);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
}

/* The state stays as it is: USBPORT_IsrDpcHandler asks for a visit in the next frame. The caller holds EndpointSpinLock */
VOID
USBPORT_VisitAfterFrame(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    Endpoint->FrameNumber = 0;
    USBPORT_QueueForNextFrame(Endpoint);
}

VOID
NTAPI
USBPORT_SetEndpointState(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG State)
{
    PDEVICE_OBJECT FdoDevice = Endpoint->FdoDevice;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsRootHub = (Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0) != 0;
    BOOLEAN IsPending = FALSE;

    if (!IsRootHub &&
        (State != USBPORT_ENDPOINT_REMOVE ||
         !(Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) ||
         !USBPORT_IsEndpointGivenUp(Endpoint, Packet)))
    {
        KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

        if (!USBPORT_IsEndpointLost(Endpoint))
        {
            Packet->SetEndpointState(FdoExtension->MiniPortExt, Endpoint + 1, State);
            Endpoint->FrameNumber = Packet->Get32BitFrameNumber(FdoExtension->MiniPortExt);
            IsPending = TRUE;
        }

        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    }

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateChangeSpinLock);
    Endpoint->StateNext = State;
    if (!IsPending)
        Endpoint->StateLast = State;
    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateChangeSpinLock);

    if (IsPending)
    {
        USBPORT_QueueForNextFrame(Endpoint);
        return;
    }

    USBPORT_PurgeEndpointStateChange(Endpoint);

    if (!IsRootHub || State == USBPORT_ENDPOINT_REMOVE)
        USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
}

BOOLEAN
NTAPI
USBPORT_EndpointHasQueuedTransfers(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _Out_opt_ PULONG TransferCount)
{
    PUSBPORT_TRANSFER Transfer;
    PLIST_ENTRY Entry;
    ULONG SentCount = 0;
    BOOLEAN IsQueued;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(FdoDevice);

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);

    IsQueued = Endpoint->FlushPendingLock > 1 ||
               !IsListEmpty(&Endpoint->PendingTransferList) ||
               !IsListEmpty(&Endpoint->MappingTransferList);

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);

        if (Transfer->Flags & TRANSFER_FLAG_COMPLETED)
            continue;

        IsQueued = TRUE;
        if (Transfer->Flags & TRANSFER_FLAG_SUBMITED)
            SentCount++;
    }

    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    if (TransferCount)
        *TransferCount = SentCount;

    return IsQueued;
}

static
BOOLEAN
USBPORT_AddToWorkerList(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    if (Endpoint->WorkerLink.Flink ||
        !Endpoint->EndpointLink.Flink ||
        (Endpoint->Flags & ENDPOINT_FLAG_IDLE) ||
        USBPORT_GetEndpointState(Endpoint) == USBPORT_ENDPOINT_CLOSED)
    {
        return FALSE;
    }

    InsertTailList(&FdoExtension->WorkerList, &Endpoint->WorkerLink);
    return TRUE;
}

/* Returns TRUE when the worker thread has to run again, for an endpoint that was locked and is free now */
BOOLEAN
USBPORT_ListMissedVisits(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsAdded = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

        if ((Endpoint->Flags & ENDPOINT_FLAG_VISIT) && ReadAcquire(&Endpoint->LockCounter) == -1)
        {
            InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_VISIT);
            if (USBPORT_AddToWorkerList(FdoExtension, Endpoint))
                IsAdded = TRUE;
        }
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    return IsAdded;
}

/* The worker thread can delete the endpoint as soon as EndpointListSpinLock is free again */
VOID
NTAPI
USBPORT_InvalidateEndpointHandler(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_opt_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG Type)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_ENDPOINT ListedEndpoint;
    BOOLEAN IsRootHub = FALSE;
    BOOLEAN IsAdded = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    if (Endpoint)
    {
        IsRootHub = (Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0) != 0;
        IsAdded = USBPORT_AddToWorkerList(FdoExtension, Endpoint);
    }
    else
    {
        for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
        {
            ListedEndpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

            if (!(ListedEndpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0) && USBPORT_AddToWorkerList(FdoExtension, ListedEndpoint))
                IsAdded = TRUE;
        }
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    if (IsRootHub || (FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND))
        Type = INVALIDATE_ENDPOINT_WORKER_THREAD;

    if (Type == INVALIDATE_ENDPOINT_WORKER_THREAD)
    {
        USBPORT_SignalWorkerThread(FdoDevice);
    }
    else if (Type == INVALIDATE_ENDPOINT_WORKER_DPC)
    {
        KeInsertQueueDpc(&FdoExtension->WorkerRequestDpc, NULL, NULL);
    }
    else if (Type == INVALIDATE_ENDPOINT_INT_NEXT_SOF && IsAdded)
    {
        KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
        Packet->InterruptNextSOF(FdoExtension->MiniPortExt);
        KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);
    }
}
