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

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateLock);
    State = Endpoint->StateLast == Endpoint->StateNext ? Endpoint->StateLast : USBPORT_ENDPOINT_UNKNOWN;
    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateLock);

    return State;
}

/* ExInterlockedRemoveHeadList leaves the links of the entry it takes off as they were */
static
BOOLEAN
USBPORT_IsStateChangeQueued(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PLIST_ENTRY Entry;

    for (Entry = FdoExtension->ChangingEndpoints.Flink; Entry != &FdoExtension->ChangingEndpoints; Entry = Entry->Flink)
    {
        if (Entry == &Endpoint->StateLink)
            return TRUE;
    }

    return FALSE;
}

VOID
NTAPI
USBPORT_QueueEndpointStateChange(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_CONTROLLER FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->ChangingEndpointsLock, &OldIrql);

    if (!USBPORT_IsStateChangeQueued(FdoExtension, Endpoint))
        InsertTailList(&FdoExtension->ChangingEndpoints, &Endpoint->StateLink);

    KeReleaseSpinLock(&FdoExtension->ChangingEndpointsLock, OldIrql);
}

VOID
USBPORT_PurgeEndpointStateChange(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_CONTROLLER FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->ChangingEndpointsLock, &OldIrql);

    if (USBPORT_IsStateChangeQueued(FdoExtension, Endpoint))
        RemoveEntryList(&Endpoint->StateLink);

    KeReleaseSpinLock(&FdoExtension->ChangingEndpointsLock, OldIrql);
}

/* USBPORT_RunInterruptWork uses an endpoint after it took the state change off the list; none does while they are blocked */
KIRQL
USBPORT_BlockStateChanges(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    while (InterlockedCompareExchange(&FdoExtension->InterruptWorkCount, 0, -1) != -1)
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
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN HasWork;

    InterlockedDecrement(&FdoExtension->InterruptWorkCount);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->EndpointListLock);
    HasWork = !IsListEmpty(&FdoExtension->VisitList);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->EndpointListLock);

    KeLowerIrql(OldIrql);

    return HasWork;
}

static
VOID
USBPORT_QueueForNextFrame(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_CONTROLLER FdoExtension = Endpoint->FdoDevice->DeviceExtension;

    USBPORT_QueueEndpointStateChange(Endpoint);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
    if (!USBPORT_IsEndpointLost(Endpoint))
        FdoExtension->MiniPortInterface->Packet.InterruptNextSOF(FdoExtension->MiniPortExt);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
}

/* The state stays as it is: USBPORT_RunInterruptWork asks for a visit in the next frame. The caller holds EndpointLock */
VOID
USBPORT_VisitAfterFrame(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    Endpoint->FrameNumber = USBPORT_FRAME_NONE;
    USBPORT_QueueForNextFrame(Endpoint);
}

VOID
NTAPI
USBPORT_SetEndpointState(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG State)
{
    PDEVICE_OBJECT FdoDevice = Endpoint->FdoDevice;
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsRootHub = (Endpoint->Flags & USBPORT_ENDPOINT_HUB_CONTROL) != 0;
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
            if (Endpoint->FrameNumber == USBPORT_FRAME_NONE)
                Endpoint->FrameNumber++;
            IsPending = TRUE;
        }

        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    }

    KeAcquireSpinLockAtDpcLevel(&Endpoint->StateLock);
    Endpoint->StateNext = State;
    if (!IsPending)
        Endpoint->StateLast = State;
    KeReleaseSpinLockFromDpcLevel(&Endpoint->StateLock);

    if (IsPending)
    {
        USBPORT_QueueForNextFrame(Endpoint);
        return;
    }

    USBPORT_PurgeEndpointStateChange(Endpoint);

    if (!IsRootHub || State == USBPORT_ENDPOINT_REMOVE)
        USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, USBPORT_VISIT_BY_THREAD);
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

    KeAcquireSpinLock(&Endpoint->EndpointLock, &OldIrql);

    IsQueued = Endpoint->FlushPendingLock > 1 ||
               !IsListEmpty(&Endpoint->WaitingTransfers) ||
               !IsListEmpty(&Endpoint->MappingTransfers);

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);

        if (Transfer->Flags & USBPORT_TRANSFER_COMPLETED)
            continue;

        IsQueued = TRUE;
        if (Transfer->Flags & USBPORT_TRANSFER_SUBMITTED)
            SentCount++;
    }

    KeReleaseSpinLock(&Endpoint->EndpointLock, OldIrql);

    if (TransferCount)
        *TransferCount = SentCount;

    return IsQueued;
}

/* The caller holds EndpointListLock */
BOOLEAN
USBPORT_AddToWorkerList(
    _In_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    if (Endpoint->VisitLink.Flink ||
        !Endpoint->EndpointLink.Flink ||
        USBPORT_GetEndpointState(Endpoint) == USBPORT_ENDPOINT_CLOSED)
    {
        return FALSE;
    }

    InsertTailList(&FdoExtension->VisitList, &Endpoint->VisitLink);
    return TRUE;
}

/* Returns TRUE when the worker thread has to run again, for an endpoint that was locked and is free now */
BOOLEAN
USBPORT_ListMissedVisits(
    _In_ PUSBPORT_CONTROLLER FdoExtension)
{
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsAdded = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListLock, &OldIrql);

    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

        if ((Endpoint->Flags & USBPORT_ENDPOINT_REVISIT) && ReadAcquire(&Endpoint->LockCounter) == -1)
        {
            InterlockedAnd((PLONG)&Endpoint->Flags, ~USBPORT_ENDPOINT_REVISIT);
            if (USBPORT_AddToWorkerList(FdoExtension, Endpoint))
                IsAdded = TRUE;
        }
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListLock, OldIrql);

    return IsAdded;
}

static
VOID
USBPORT_RequestFrameInterrupt(
    _In_ PUSBPORT_CONTROLLER Controller)
{
    KIRQL Irql;

    KeAcquireSpinLock(&Controller->MiniportSpinLock, &Irql);
    Controller->MiniPortInterface->Packet.InterruptNextSOF(Controller->MiniPortExt);
    KeReleaseSpinLock(&Controller->MiniportSpinLock, Irql);
}

/* The worker thread can delete the endpoint as soon as EndpointListLock is free again */
VOID
NTAPI
USBPORT_InvalidateEndpointHandler(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_opt_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG Type)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT ListedEndpoint;
    BOOLEAN IsRootHub = FALSE;
    BOOLEAN IsAdded = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListLock, &OldIrql);

    if (Endpoint)
    {
        IsRootHub = (Endpoint->Flags & USBPORT_ENDPOINT_HUB_CONTROL) != 0;
        IsAdded = USBPORT_AddToWorkerList(FdoExtension, Endpoint);
    }
    else
    {
        for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
        {
            ListedEndpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

            if (!(ListedEndpoint->Flags & USBPORT_ENDPOINT_HUB_CONTROL) && USBPORT_AddToWorkerList(FdoExtension, ListedEndpoint))
                IsAdded = TRUE;
        }
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListLock, OldIrql);

    if (IsRootHub || (FdoExtension->Flags & USBPORT_HC_SUSPENDED))
        Type = USBPORT_VISIT_BY_THREAD;

    if (Type == USBPORT_VISIT_BY_THREAD)
    {
        USBPORT_SignalWorkerThread(FdoDevice);
    }
    else if (Type == USBPORT_VISIT_BY_DPC)
    {
        KeInsertQueueDpc(&FdoExtension->WorkerRequestDpc, NULL, NULL);
    }
    else if (Type == USBPORT_VISIT_AT_NEXT_FRAME && IsAdded)
    {
        USBPORT_RequestFrameInterrupt(FdoExtension);
    }
}
