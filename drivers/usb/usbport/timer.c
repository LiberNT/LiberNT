/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The regular look at a controller, and at the transfers that have a time limit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/* Transfers that the miniport can hold end at the next visit of the endpoint, all others are cancelled here */
static
VOID
USBPORT_TimeoutTransfers(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PLIST_ENTRY TransferList,
    _In_ ULONGLONG Now,
    _Inout_ PBOOLEAN IsCancelled,
    _Inout_ PBOOLEAN IsAborted)
{
    PUSBPORT_TRANSFER Transfer;
    PLIST_ENTRY Entry, NextEntry;

    for (Entry = TransferList->Flink; Entry != TransferList; Entry = NextEntry)
    {
        NextEntry = Entry->Flink;
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);

        if (!Transfer->TimeOut || !Transfer->Time.QuadPart || Now < (ULONGLONG)Transfer->Time.QuadPart ||
            (Transfer->Flags & (TRANSFER_FLAG_COMPLETED | TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_CANCELED)))
        {
            continue;
        }

        DPRINT1("Request %02x to endpoint %02x of device %u timed out after %lu ms: "
                "transfer %lx, endpoint %lx in state %lu -> %lu\n",
                Transfer->TransferParameters.SetupPacket.bRequest,
                Endpoint->EndpointProperties.EndpointAddress,
                Endpoint->EndpointProperties.DeviceAddress,
                Transfer->TimeOut,
                Transfer->Flags,
                Endpoint->Flags,
                Endpoint->StateLast,
                Endpoint->StateNext);

        if (Transfer->Irp || (Transfer->Flags & (TRANSFER_FLAG_SUBMITED | TRANSFER_FLAG_PARENT)))
        {
            InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_TIMED_OUT | TRANSFER_FLAG_ABORTED);
            *IsAborted = TRUE;
        }
        else
        {
            InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_TIMED_OUT | TRANSFER_FLAG_CANCELED);
            RemoveEntryList(&Transfer->TransferLink);
            InsertTailList(&Endpoint->CancelList, &Transfer->TransferLink);
            *IsCancelled = TRUE;
        }
    }
}

static
VOID
USBPORT_TimeoutEndpoint(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONGLONG Now)
{
    BOOLEAN IsCancelled = FALSE, IsAborted = FALSE;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->FlushTransferSpinLock);
    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    USBPORT_TimeoutTransfers(Endpoint, &Endpoint->PendingTransferList, Now, &IsCancelled, &IsAborted);
    USBPORT_TimeoutTransfers(Endpoint, &Endpoint->TransferList, Now, &IsCancelled, &IsAborted);

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->FlushTransferSpinLock);

    if (IsCancelled)
        USBPORT_FlushCancelList(Endpoint);

    if (IsAborted)
        USBPORT_InvalidateEndpointHandler(Endpoint->FdoDevice, Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
}

static
VOID
USBPORT_TimeoutAllEndpoints(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    ULONGLONG Now = KeQueryInterruptTime();
    PUSBPORT_ENDPOINT Endpoint;
    LIST_ENTRY PinnedList;
    PLIST_ENTRY Entry;

    InitializeListHead(&PinnedList);

    /* The deletion looks for the pin under the same lock. Only the timer uses TimeoutLink. */
    KeAcquireSpinLockAtDpcLevel(&FdoExtension->EndpointListSpinLock);
    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);
        InterlockedIncrement(&Endpoint->TimeoutPin);
        InsertTailList(&PinnedList, &Endpoint->TimeoutLink);
    }
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->EndpointListSpinLock);

    while (!IsListEmpty(&PinnedList))
    {
        Endpoint = CONTAINING_RECORD(RemoveHeadList(&PinnedList), USBPORT_ENDPOINT, TimeoutLink);
        USBPORT_TimeoutEndpoint(FdoExtension, Endpoint, Now);
        USBPORT_ReleaseEndpointPin(Endpoint);
    }
}

static
VOID
USBPORT_CheckController(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ ULONG TimerFlags)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    /* A suspended controller is polled for the device that wakes it up */
    if ((FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND) && (FdoExtension->Flags & USBPORT_FLAG_HC_WAKE_SUPPORT) &&
        !(TimerFlags & USBPORT_TMFLAG_HC_RESUME))
    {
        Packet->PollController(FdoExtension->MiniPortExt);
    }

    if (!(TimerFlags & USBPORT_TMFLAG_HC_SUSPENDED))
    {
        if (!(FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND))
            Packet->CheckController(FdoExtension->MiniPortExt);

        if (FdoExtension->Flags & USBPORT_FLAG_HC_POLLING)
            Packet->PollController(FdoExtension->MiniPortExt);
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
}

static
VOID
USBPORT_SetTimer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    LARGE_INTEGER DueTime;

    DueTime.QuadPart = -(LONGLONG)FdoExtension->TimerValue * 10000;
    KeSetTimer(&FdoExtension->TimerObject, DueTime, &FdoExtension->TimerDpc);
}

static
VOID
NTAPI
USBPORT_TimerDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PDEVICE_OBJECT FdoDevice = DeferredContext;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG TimerFlags = FdoExtension->TimerFlags;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    if ((TimerFlags & USBPORT_TMFLAG_TIMER_QUEUED) && !(FdoExtension->Flags & USBPORT_FLAG_RH_STOPPED))
    {
        USBPORT_SynchronizeControllersStart(FdoDevice);
        USBPORT_CheckController(FdoExtension, TimerFlags);

        if (!(TimerFlags & USBPORT_TMFLAG_HC_SUSPENDED))
        {
            USBPORT_IsrDpcHandler(FdoDevice, FALSE);
            USBPORT_TimeoutAllEndpoints(FdoExtension);
            /* TODO: endpoints without transfers stay in the schedule of the controller */
            USBPORT_QueueIdleNotification(FdoDevice);
        }
    }

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->TimerFlagsSpinLock);
    if (FdoExtension->TimerFlags & USBPORT_TMFLAG_TIMER_QUEUED)
        USBPORT_SetTimer(FdoExtension);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->TimerFlagsSpinLock);
}

VOID
USBPORT_StartTimer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ ULONG Period)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeInitializeTimer(&FdoExtension->TimerObject);
    KeInitializeDpc(&FdoExtension->TimerDpc, USBPORT_TimerDpc, FdoDevice);
    FdoExtension->TimerValue = Period;

    KeAcquireSpinLock(&FdoExtension->TimerFlagsSpinLock, &OldIrql);
    FdoExtension->TimerFlags |= USBPORT_TMFLAG_TIMER_QUEUED;
    USBPORT_SetTimer(FdoExtension);
    KeReleaseSpinLock(&FdoExtension->TimerFlagsSpinLock, OldIrql);
}

/* The DPC has run to its end when this returns. The timer need not have been started. */
VOID
USBPORT_StopControllerTimer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    BOOLEAN IsStarted;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TimerFlagsSpinLock, &OldIrql);
    IsStarted = (FdoExtension->TimerFlags & USBPORT_TMFLAG_TIMER_QUEUED) != 0;
    FdoExtension->TimerFlags &= ~USBPORT_TMFLAG_TIMER_QUEUED;
    KeReleaseSpinLock(&FdoExtension->TimerFlagsSpinLock, OldIrql);

    if (!IsStarted)
        return;

    KeCancelTimer(&FdoExtension->TimerObject);
    KeFlushQueuedDpcs();
}

/* The next start begins without a flag. The work item of the idle request can still be under way */
VOID
USBPORT_ClearTimerFlags(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TimerFlagsSpinLock, &OldIrql);
    FdoExtension->TimerFlags = 0;
    KeReleaseSpinLock(&FdoExtension->TimerFlagsSpinLock, OldIrql);
}

/* When this returns, no look at the controller is under way that has not seen the flags */
VOID
USBPORT_SuspendTimer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ ULONG TimerFlags)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->TimerFlagsSpinLock, &OldIrql);
    FdoExtension->TimerFlags |= TimerFlags;
    KeReleaseSpinLock(&FdoExtension->TimerFlagsSpinLock, OldIrql);

    KeFlushQueuedDpcs();
}
