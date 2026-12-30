/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Endpoints from the opening in the miniport to their deletion by the worker thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

/* USBPORT_ResumeController clears the miniport's memory, no call may be under way or begin until the controller runs again */
static
VOID
USBPORT_BeginPassiveCall(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsReset;
    KIRQL OldIrql;

    for (;;)
    {
        KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);
        IsReset = (FdoExtension->TimerFlags & USBPORT_TMFLAG_HC_RESUME) != 0;
        if (!IsReset)
            FdoExtension->PassiveCalls++;
        KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

        if (!IsReset)
            return;

        USBPORT_Wait(FdoDevice, 1);
    }
}

/* An endpoint that was opened is listed before the call ends, so that USBPORT_NukeAllEndpoints finds it */
static
VOID
USBPORT_EndPassiveCall(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_opt_ PUSBPORT_ENDPOINT OpenedEndpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);
    if (OpenedEndpoint && !OpenedEndpoint->EndpointLink.Flink)
        InsertTailList(&FdoExtension->EndpointList, &OpenedEndpoint->EndpointLink);
    FdoExtension->PassiveCalls--;
    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);
}

MPSTATUS
NTAPI
MiniportOpenEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    MPSTATUS MpStatus;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    USBPORT_BeginPassiveCall(FdoDevice);

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
    InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_CLOSED);
    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    MpStatus = Packet->OpenEndpoint(FdoExtension->MiniPortExt, &Endpoint->EndpointProperties, Endpoint + 1);

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);

    if (MpStatus == MP_STATUS_SUCCESS)
    {
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_OPENED);
        if (USBPORT_IsPeriodicEndpoint(Endpoint))
            FdoExtension->PeriodicEndpoints++;
    }
    else
    {
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_CLOSED);
    }

    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    USBPORT_EndPassiveCall(FdoDevice, MpStatus == MP_STATUS_SUCCESS ? Endpoint : NULL);

    return MpStatus;
}

VOID
NTAPI
MiniportCloseEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsPassive = (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE) != 0;
    BOOLEAN IsOpened;
    BOOLEAN IsLastPeriodic = FALSE;
    KIRQL OldIrql;

    if (IsPassive)
        USBPORT_BeginPassiveCall(FdoDevice);

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);

    IsOpened = (Endpoint->Flags & ENDPOINT_FLAG_OPENED) != 0;

    if (IsOpened)
    {
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_CLOSED);
        InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_OPENED);

        if (USBPORT_IsPeriodicEndpoint(Endpoint))
            FdoExtension->PeriodicEndpoints--;
        IsLastPeriodic = FdoExtension->PeriodicEndpoints == 0;

        if (!IsPassive)
            Packet->CloseEndpoint(FdoExtension->MiniPortExt, Endpoint + 1, IsLastPeriodic);
    }

    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    if (IsOpened && IsPassive)
        Packet->CloseEndpoint(FdoExtension->MiniPortExt, Endpoint + 1, IsLastPeriodic);

    if (IsPassive)
        USBPORT_EndPassiveCall(FdoDevice, NULL);
}

BOOLEAN
NTAPI
USBPORT_IsEndpointOnList(
    _In_opt_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_opt_ PUSBPORT_ENDPOINT Endpoint)
{
    BOOLEAN IsFound = FALSE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (!FdoExtension || !Endpoint)
        return FALSE;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList && !IsFound; Entry = Entry->Flink)
        IsFound = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink) == Endpoint;

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    return IsFound;
}

/* The caller has stopped the controller and clears the miniport's memory next, so no miniport call may be under way after it */
VOID
NTAPI
USBPORT_NukeAllEndpoints(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsCalled = TRUE;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    while (IsCalled)
    {
        KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

        for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
        {
            Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

            if (!(Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0))
                InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_NUKE);
        }

        IsCalled = FdoExtension->PassiveCalls != 0;

        KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

        /* The call can list an endpoint that the loop has not seen */
        if (IsCalled)
            USBPORT_Wait(FdoDevice, 1);
    }

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);
}

static
BOOLEAN
USBPORT_IsEndpointReferenced(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    return ReadAcquire(&Endpoint->LockCounter) != -1 || ReadAcquire(&Endpoint->TimeoutPin) != 0;
}

static
BOOLEAN
USBPORT_DeleteEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsInUse;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    IsInUse = Endpoint->WorkerLink.Flink || USBPORT_IsEndpointReferenced(Endpoint);

    if (IsInUse)
    {
        ExInterlockedInsertTailList(&FdoExtension->EndpointClosedList,
                                    &Endpoint->CloseLink,
                                    &FdoExtension->EndpointClosedSpinLock);
    }
    else
    {
        RemoveEntryList(&Endpoint->EndpointLink);
        Endpoint->EndpointLink.Flink = NULL;
        Endpoint->EndpointLink.Blink = NULL;
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    if (IsInUse)
        return FALSE;

    USBPORT_FreeReusableTransfer(Endpoint);
    MiniportCloseEndpoint(FdoDevice, Endpoint);

    if (Endpoint->HeaderBuffer)
        USBPORT_FreeCommonBuffer(FdoDevice, Endpoint->HeaderBuffer);

    ExFreePoolWithTag(Endpoint, USB_PORT_TAG);
    return TRUE;
}

/* The last step of every run of the worker thread */
VOID
NTAPI
USBPORT_FlushClosedEndpointList(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    LIST_ENTRY ClosedList;
    PLIST_ENTRY Entry;
    BOOLEAN IsRetry;
    KIRQL OldIrql;

    if (USBPORT_ListMissedVisits(FdoExtension))
        USBPORT_SignalWorkerThread(FdoDevice);

    InitializeListHead(&ClosedList);

    KeAcquireSpinLock(&FdoExtension->EndpointClosedSpinLock, &OldIrql);
    while (!IsListEmpty(&FdoExtension->EndpointClosedList))
        InsertTailList(&ClosedList, RemoveHeadList(&FdoExtension->EndpointClosedList));
    KeReleaseSpinLock(&FdoExtension->EndpointClosedSpinLock, OldIrql);

    if (IsListEmpty(&ClosedList))
        return;

    OldIrql = USBPORT_BlockStateChanges(FdoDevice);
    for (Entry = ClosedList.Flink; Entry != &ClosedList; Entry = Entry->Flink)
        USBPORT_PurgeEndpointStateChange(CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, CloseLink));
    IsRetry = USBPORT_UnblockStateChanges(FdoDevice, OldIrql);

    while (!IsListEmpty(&ClosedList))
    {
        Endpoint = CONTAINING_RECORD(RemoveHeadList(&ClosedList), USBPORT_ENDPOINT, CloseLink);

        if (USBPORT_DeleteEndpoint(FdoDevice, Endpoint))
            continue;

        /* Nobody else wakes the thread for an endpoint that waits for the thread itself, or that was released meanwhile */
        KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);
        if (Endpoint->WorkerLink.Flink || !USBPORT_IsEndpointReferenced(Endpoint))
            IsRetry = TRUE;
        KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);
    }

    if (IsRetry)
        USBPORT_SignalWorkerThread(FdoDevice);
}

static
VOID
USBPORT_SignalClosedEndpoints(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsClosed;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointClosedSpinLock, &OldIrql);
    IsClosed = !IsListEmpty(&FdoExtension->EndpointClosedList);
    KeReleaseSpinLock(&FdoExtension->EndpointClosedSpinLock, OldIrql);

    if (IsClosed)
        USBPORT_SignalWorkerThread(FdoDevice);
}

/* EndpointListSpinLock can be held here: the worker thread lists the endpoint for whoever found it locked */
VOID
NTAPI
USBPORT_ReleaseEndpointLock(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    LONG LockCounter;

    InterlockedIncrement(&Endpoint->TimeoutPin);

    LockCounter = InterlockedDecrement(&Endpoint->LockCounter);
    ASSERT(LockCounter >= -1);

    if (LockCounter == -1 && (ReadAcquire((volatile LONG *)&Endpoint->Flags) & ENDPOINT_FLAG_VISIT))
        USBPORT_SignalWorkerThread(Endpoint->FdoDevice);

    USBPORT_ReleaseEndpointPin(Endpoint);
}

/* The worker thread can delete the endpoint as soon as nobody holds it, so only the controller is used after that */
VOID
NTAPI
USBPORT_ReleaseEndpointPin(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PDEVICE_OBJECT FdoDevice = Endpoint->FdoDevice;
    LONG TimeoutPin = InterlockedDecrement(&Endpoint->TimeoutPin);

    ASSERT(TimeoutPin >= 0);

    if (TimeoutPin == 0)
        USBPORT_SignalClosedEndpoints(FdoDevice);
}
