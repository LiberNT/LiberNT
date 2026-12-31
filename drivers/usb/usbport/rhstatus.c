/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The endpoints of the root hub, and what its status change endpoint tells about the ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"
#include "roothub.h"

/* The changes that a hub reports, the last three only of a USB 3.0 port. The other bits are reserved */
#define USBPORT_PORT_CHANGES 0x00FF
#define USBPORT_HUB_CHANGES  0x0003

/* Returns FALSE when the miniport cannot tell. The caller holds the locks of the root hub */
static
BOOLEAN
USBPORT_FindChanges(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ ULONG NumberOfPorts,
    _Inout_ PUCHAR Changes,
    _Out_ PBOOLEAN IsChanged)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    USB_HUB_STATUS_AND_CHANGE HubStatus;
    USHORT Port;

    *IsChanged = FALSE;

    for (Port = 1; Port <= NumberOfPorts; Port++)
    {
        PortStatus.AsUlong32 = 0;
        if (Packet->RH_GetPortStatus(FdoExtension->MiniPortExt, Port, &PortStatus) != MP_STATUS_SUCCESS)
            return FALSE;

        if (PortStatus.PortChange.AsUshort16 & USBPORT_PORT_CHANGES)
        {
            Changes[Port / 8] |= 1 << (Port % 8);
            *IsChanged = TRUE;
        }
    }

    HubStatus.AsUlong32 = 0;
    if (Packet->RH_GetHubStatus(FdoExtension->MiniPortExt, &HubStatus) != MP_STATUS_SUCCESS)
        return FALSE;

    if (HubStatus.HubChange.AsUshort16 & USBPORT_HUB_CHANGES)
    {
        Changes[0] |= 1;
        *IsChanged = TRUE;
    }

    return TRUE;
}

/* Returns USBD_STATUS_PENDING while nothing has changed, then the next change interrupts */
static
USBD_STATUS
USBPORT_ReportChanges(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    ULONG NumberOfPorts = USBPORT_GetRootHubExtension(FdoExtension)->RootHubDescriptors->Descriptor.bNumberOfPorts;
    ULONG MapLength = USBPORT_GetPortMapLength(NumberOfPorts);
    ULONG Length = Transfer->TransferParameters.TransferBufferLength;
    PUCHAR Changes = USBPORT_GetRootHubBuffer(Transfer);
    BOOLEAN IsChanged;
    BOOLEAN IsKnown;
    KIRQL OldIrql;

    if (!Changes || Length < MapLength)
        return USBD_STATUS_STALL_PID;

    RtlZeroMemory(Changes, Length);

    OldIrql = USBPORT_LockRootHub(FdoExtension);
    IsKnown = USBPORT_FindChanges(FdoExtension, NumberOfPorts, Changes, &IsChanged);
    USBPORT_UnlockRootHub(FdoExtension, OldIrql);

    if (!IsKnown)
        return USBD_STATUS_STALL_PID;

    if (IsChanged)
    {
        Transfer->CompletedTransferLen = MapLength;
        return USBD_STATUS_SUCCESS;
    }

    /* The DPC of the miniport changes the same register. The miniport can report a change from in here */
    KeAcquireSpinLock(&FdoExtension->MiniportInterruptsSpinLock, &OldIrql);
    FdoExtension->MiniPortInterface->Packet.RH_EnableIrq(FdoExtension->MiniPortExt);
    KeReleaseSpinLock(&FdoExtension->MiniportInterruptsSpinLock, OldIrql);

    return USBD_STATUS_PENDING;
}

/* Returns the first request that is neither completed nor given up, and lets those end that are given up */
static
PUSBPORT_TRANSFER
USBPORT_FindRootHubTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PLIST_ENTRY Entry = Endpoint->TransferList.Flink;
    PUSBPORT_TRANSFER FoundTransfer = NULL;
    PUSBPORT_TRANSFER Transfer;

    while (Entry != &Endpoint->TransferList)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);
        Entry = Entry->Flink;

        if (Transfer->Flags & TRANSFER_FLAG_COMPLETED)
            continue;

        if (Transfer->Flags & (TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_CANCELED))
        {
            RemoveEntryList(&Transfer->TransferLink);
            InsertTailList(&Endpoint->CancelList, &Transfer->TransferLink);
        }
        else if (!FoundTransfer)
        {
            FoundTransfer = Transfer;
        }
    }

    return FoundTransfer;
}

/* One request at a time, USBPORT_FlushDoneTransfers asks for a visit for the next one */
VOID
NTAPI
USBPORT_RootHubEndpointWorker(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    BOOLEAN IsControl = Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_CONTROL;
    USBD_STATUS Status = USBD_STATUS_PENDING;
    PUSBPORT_TRANSFER Transfer;
    BOOLEAN IsReachable;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
    IsReachable = USBPORT_ArePortsReachable(FdoExtension);
    if (IsReachable)
        FdoExtension->MiniPortInterface->Packet.CheckController(FdoExtension->MiniPortExt);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);
    Transfer = USBPORT_FindRootHubTransfer(Endpoint);

    /* Until the ports are read nobody else ends the request, as if the controller had it */
    if (Transfer)
        InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_SUBMITED);

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

    if (Transfer && IsReachable)
        Status = IsControl ? USBPORT_DoRootHubRequest(Transfer) : USBPORT_ReportChanges(Transfer);
    else if (Transfer && IsControl)
        Status = USBD_STATUS_DEVICE_GONE;

    if (Transfer)
    {
        KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

        InterlockedAnd((PLONG)&Transfer->Flags, ~TRANSFER_FLAG_SUBMITED);

        /* A request that was given up meanwhile ends below */
        if (Status != USBD_STATUS_PENDING)
            USBPORT_QueueDoneTransfer(Transfer, Status, TRUE);
        else
            USBPORT_FindRootHubTransfer(Endpoint);

        KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);
    }

    USBPORT_FlushCancelList(Endpoint);
}

/*
 * The miniport calls this when something may have changed at a port. Its interrupt stays off until the status change
 * endpoint finds no change any more: the controller interrupts until the hub driver has cleared the change.
 */
ULONG
NTAPI
USBPORT_InvalidateRootHub(
    _In_ PVOID MiniPortExtension)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;
    PDEVICE_OBJECT FdoDevice = FdoExtension->CommonExtension.SelfDevice;
    PUSBPORT_RHDEVICE_EXTENSION PdoExtension;
    KIRQL OldIrql;

    if ((FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND) && (FdoExtension->Flags & USBPORT_FLAG_HC_WAKE_SUPPORT) &&
        (FdoExtension->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED) && (FdoExtension->TimerFlags & USBPORT_TMFLAG_WAKE))
    {
        USBPORT_HcQueueWakeDpc(FdoDevice);
        return 0;
    }

    FdoExtension->MiniPortInterface->Packet.RH_DisableIrq(FdoExtension->MiniPortExt);

    /* USBPORT_ClosePipe takes the endpoint away under this lock */
    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    PdoExtension = USBPORT_GetRootHubExtension(FdoExtension);
    if (PdoExtension && PdoExtension->Endpoint)
        USBPORT_AddToWorkerList(FdoExtension, PdoExtension->Endpoint);

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    USBPORT_SignalWorkerThread(FdoDevice);

    return 0;
}
