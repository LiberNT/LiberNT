/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Aborting the transfers of an endpoint or of the whole controller, and ending those that were taken back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

static
PUSBPORT_TRANSFER
USBPORT_TakeCanceledTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TRANSFER Transfer = NULL;
    KIRQL CancelIrql;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->FlushTransferSpinLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    if (!IsListEmpty(&Endpoint->CancelList))
    {
        Transfer = CONTAINING_RECORD(RemoveHeadList(&Endpoint->CancelList), USBPORT_TRANSFER, TransferLink);

        if (Transfer->Irp)
        {
            /* A cancel routine that has begun reads the request until it releases this lock */
            IoAcquireCancelSpinLock(&CancelIrql);
            IoSetCancelRoutine(Transfer->Irp, NULL);
            IoReleaseCancelSpinLock(CancelIrql);

            USBPORT_RemoveActiveTransferIrp(FdoDevice, Transfer->Irp);
        }
    }

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);
    KeReleaseSpinLock(&FdoExtension->FlushTransferSpinLock, OldIrql);

    return Transfer;
}

/* The caller keeps the endpoint from being deleted: a client can close the pipe as soon as its request ends */
VOID
NTAPI
USBPORT_FlushCancelList(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PDEVICE_OBJECT FdoDevice = Endpoint->FdoDevice;
    PUSBPORT_TRANSFER Transfer;
    USBD_STATUS Status;

    while ((Transfer = USBPORT_TakeCanceledTransfer(FdoDevice, Endpoint)) != NULL)
    {
        Status = USBD_STATUS_CANCELED;
        if ((Endpoint->Flags & ENDPOINT_FLAG_NUKE) || (Transfer->Flags & TRANSFER_FLAG_DEVICE_GONE))
            Status = USBD_STATUS_DEVICE_GONE;
        else if (Transfer->Flags & TRANSFER_FLAG_TIMED_OUT)
            Status = USBD_STATUS_TIMEOUT;

        USBPORT_CompleteTransferSafe(Transfer, Status);
    }

    USBPORT_FlushAbortList(Endpoint);
}

/* A completed transfer only waits for USBPORT_FlushDoneTransfers */
static
BOOLEAN
USBPORT_HasAbortedTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PLIST_ENTRY Entry;
    ULONG Flags;

    for (Entry = Endpoint->PendingTransferList.Flink; Entry != &Endpoint->PendingTransferList; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink)->Flags & TRANSFER_FLAG_ABORTED)
            return TRUE;
    }

    for (Entry = Endpoint->MappingTransferList.Flink; Entry != &Endpoint->MappingTransferList; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, USBPORT_TRANSFER, MappingLink)->Flags & TRANSFER_FLAG_ABORTED)
            return TRUE;
    }

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        Flags = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink)->Flags;
        if ((Flags & TRANSFER_FLAG_ABORTED) && !(Flags & TRANSFER_FLAG_COMPLETED))
            return TRUE;
    }

    return FALSE;
}

/* The requests to abort the pipe end when the last transfer that they aborted has ended */
VOID
NTAPI
USBPORT_FlushAbortList(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle;
    LIST_ENTRY EndedList;
    KIRQL OldIrql;
    PIRP Irp;
    PURB Urb;

    InitializeListHead(&EndedList);

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    if (!IsListEmpty(&Endpoint->AbortList) && !USBPORT_HasAbortedTransfer(Endpoint))
    {
        while (!IsListEmpty(&Endpoint->AbortList))
            InsertTailList(&EndedList, RemoveHeadList(&Endpoint->AbortList));
    }
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    while (!IsListEmpty(&EndedList))
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&EndedList), IRP, Tail.Overlay.ListEntry);
        Urb = URB_FROM_IRP(Irp);

        DeviceHandle = Urb->UrbHeader.UsbdDeviceHandle;
        InterlockedDecrement(&DeviceHandle->DeviceHandleLock);

        Irp->IoStatus.Status = USBPORT_USBDStatusToNtStatus(Urb, USBD_STATUS_SUCCESS);
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
}

/* Returns how many there are. One that is being mapped is cancelled when that is done. The caller holds EndpointSpinLock */
static
ULONG
USBPORT_MarkStartedTransfers(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG Flags)
{
    PUSBPORT_TRANSFER Transfer;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Endpoint->MappingTransferList.Flink; Entry != &Endpoint->MappingTransferList; Entry = Entry->Flink)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, MappingLink);
        InterlockedOr((PLONG)&Transfer->Flags, Flags);
        Count++;
    }

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);
        if (Transfer->Flags & TRANSFER_FLAG_COMPLETED)
            continue;

        InterlockedOr((PLONG)&Transfer->Flags, Flags);
        Count++;
    }

    return Count;
}

/* The device can be removed as soon as Irp has ended, so the endpoint is pinned */
VOID
NTAPI
USBPORT_AbortEndpoint(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_opt_ PIRP Irp)
{
    ULONG Flags = TRANSFER_FLAG_ABORTED;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    InterlockedIncrement(&Endpoint->TimeoutPin);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    if (Irp)
        InsertTailList(&Endpoint->AbortList, &Irp->Tail.Overlay.ListEntry);

    for (Entry = Endpoint->PendingTransferList.Flink; Entry != &Endpoint->PendingTransferList; Entry = Entry->Flink)
        InterlockedOr((PLONG)&CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink)->Flags, TRANSFER_FLAG_ABORTED);

    if (Endpoint->Flags & ENDPOINT_FLAG_ABORTING)
        Flags |= TRANSFER_FLAG_DEVICE_GONE;
    USBPORT_MarkStartedTransfers(Endpoint, Flags);

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

    USBPORT_FreeReusableTransfer(Endpoint);
    USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, INVALIDATE_ENDPOINT_INT_NEXT_SOF);
    USBPORT_FlushPendingTransfers(Endpoint);
    USBPORT_FlushCancelList(Endpoint);

    USBPORT_ReleaseEndpointPin(Endpoint);
    KeLowerIrql(OldIrql);
}

/* Returns FALSE when the endpoint had nothing under way */
static
BOOLEAN
USBPORT_AbortStartedTransfers(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    ULONG Count;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    Count = USBPORT_MarkStartedTransfers(Endpoint, TRANSFER_FLAG_ABORTED);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    USBPORT_FlushPendingTransfers(Endpoint);
    USBPORT_FlushCancelList(Endpoint);

    if (Count)
        return TRUE;

    /* A transfer that is being started is on no list until FlushPendingLock is released, so that is read first */
    if (ReadAcquire(&Endpoint->FlushPendingLock))
        return TRUE;

    KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
    Count = USBPORT_MarkStartedTransfers(Endpoint, TRANSFER_FLAG_ABORTED);
    KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);

    return Count != 0;
}

/* Returns when the controller has no transfer any more. The caller has stopped the start of pending ones */
VOID
NTAPI
USBPORT_FlushController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsBusy = TRUE;
    LIST_ENTRY FlushList;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    while (IsBusy)
    {
        InitializeListHead(&FlushList);

        KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

        for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
        {
            Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

            if (Endpoint->StateLast != USBPORT_ENDPOINT_REMOVE && Endpoint->StateLast != USBPORT_ENDPOINT_CLOSED)
            {
                InterlockedIncrement(&Endpoint->LockCounter);
                InsertTailList(&FlushList, &Endpoint->FlushControllerLink);
            }
        }

        KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

        IsBusy = FALSE;

        while (!IsListEmpty(&FlushList))
        {
            Endpoint = CONTAINING_RECORD(RemoveHeadList(&FlushList), USBPORT_ENDPOINT, FlushControllerLink);

            if (USBPORT_AbortStartedTransfers(Endpoint))
                IsBusy = TRUE;

            USBPORT_ReleaseEndpointLock(Endpoint);
        }

        if (IsBusy)
            USBPORT_Wait(FdoDevice, 100);
    }
}
