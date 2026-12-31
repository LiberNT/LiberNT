/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the files of the root hub share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The bitmap of the status change endpoint has one bit for the hub and one for each port */
FORCEINLINE
ULONG
USBPORT_GetPortMapLength(
    _In_ ULONG NumberOfPorts)
{
    return NumberOfPorts / 8 + 1;
}

/* RootHubSpinLock keeps the miniport's own timed callbacks out, MiniportSpinLock its regular check of the controller */
FORCEINLINE
KIRQL
USBPORT_LockRootHub(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->RootHubSpinLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    return OldIrql;
}

FORCEINLINE
VOID
USBPORT_UnlockRootHub(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ KIRQL OldIrql)
{
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    KeReleaseSpinLock(&FdoExtension->RootHubSpinLock, OldIrql);
}

/* The registers of the ports cannot be read otherwise. The caller holds MiniportSpinLock */
FORCEINLINE
BOOLEAN
USBPORT_ArePortsReachable(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    if ((FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND) && (FdoExtension->MiniPortFlags & USBPORT_MPFLAG_SUSPENDED))
        return FALSE;

    return (FdoExtension->Flags & USBPORT_FLAG_HC_STARTED) != 0;
}

/* rhrequest.c */
PVOID USBPORT_GetRootHubBuffer(_In_ PUSBPORT_TRANSFER Transfer);
USBD_STATUS USBPORT_DoRootHubRequest(_Inout_ PUSBPORT_TRANSFER Transfer);

/* roothub.c */
VOID USBPORT_FreeRootHubDescriptors(_Inout_ PUSBPORT_RHDEVICE_EXTENSION PdoExtension);
VOID USBPORT_PowerCompanionPorts(_In_ PDEVICE_OBJECT FdoDevice);
