/*
 * PROJECT:     ReactOS USB Port Driver
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     USBPort queue implementation
 * COPYRIGHT:   Copyright 2017 Vadim Galyant <vgal@rambler.ru>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

typedef enum _USBPORT_PENDING_STATE
{
    PendingTaken,     /* a transfer was taken off the list */
    PendingHeld,      /* the next one has to wait */
    PendingEmpty,     /* there is none that can be started */
    PendingSuspended  /* the controller is suspended, its endpoints are not even visited */
} USBPORT_PENDING_STATE;

static
PDEVICE_OBJECT
USBPORT_GetFdoDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PUSBPORT_COMMON_DEVICE_EXTENSION CommonExtension = DeviceObject->DeviceExtension;

    if (!CommonExtension->IsPDO)
        return DeviceObject;

    return ((PUSBPORT_RHDEVICE_EXTENSION)DeviceObject->DeviceExtension)->FdoDevice;
}

static
PUSBPORT_TRANSFER
USBPORT_GetTransferOfIrp(
    _In_ PIRP Irp)
{
    PURB Urb = URB_FROM_IRP(Irp);

    return Urb->UrbControlTransfer.hca.Reserved8[0];
}

/* Empty links tell that the transfer is on no list */
static
VOID
USBPORT_UnlinkTransfer(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    RemoveEntryList(&Transfer->TransferLink);
    Transfer->TransferLink.Flink = NULL;
    Transfer->TransferLink.Blink = NULL;
}

static DRIVER_CANCEL USBPORT_CancelPendingTransferIrp;
static DRIVER_CANCEL USBPORT_CancelActiveTransferIrp;

static
VOID
NTAPI
USBPORT_CancelPendingTransferIrp(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PDEVICE_OBJECT FdoDevice = USBPORT_GetFdoDevice(DeviceObject);
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TRANSFER Transfer;
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&FdoExtension->FlushPendingTransferSpinLock, &OldIrql);

    if (!USBPORT_RemovePendingTransferIrp(FdoDevice, Irp))
    {
        KeReleaseSpinLock(&FdoExtension->FlushPendingTransferSpinLock, OldIrql);
        return;
    }

    Transfer = USBPORT_GetTransferOfIrp(Irp);

    KeAcquireSpinLockAtDpcLevel(&Transfer->Endpoint->EndpointSpinLock);
    USBPORT_UnlinkTransfer(Transfer);
    KeReleaseSpinLockFromDpcLevel(&Transfer->Endpoint->EndpointSpinLock);

    KeReleaseSpinLock(&FdoExtension->FlushPendingTransferSpinLock, OldIrql);

    USBPORT_CompleteTransferSafe(Transfer, USBD_STATUS_CANCELED);
}

static
VOID
USBPORT_CancelParts(
    _In_ PUSBPORT_TRANSFER ParentTransfer)
{
    PLIST_ENTRY Entry;

    KeAcquireSpinLockAtDpcLevel(&ParentTransfer->TransferSpinLock);

    for (Entry = ParentTransfer->SplitTransfersList.Flink; Entry != &ParentTransfer->SplitTransfersList; Entry = Entry->Flink)
        InterlockedOr((PLONG)&CONTAINING_RECORD(Entry, USBPORT_TRANSFER, SplitLink)->Flags, TRANSFER_FLAG_CANCELED);

    KeReleaseSpinLockFromDpcLevel(&ParentTransfer->TransferSpinLock);
}

/*
 * Returns FALSE when somebody else ends the transfer: the worker takes it back from the controller,
 * USBPORT_FlushDoneTransfers has a completed one, and one that is being mapped right now is on neither list.
 */
static
BOOLEAN
USBPORT_CancelUnsentTransfer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_TRANSFER Transfer,
    _Out_ PUSBPORT_DEVICE_HANDLE *MapDeviceHandle)
{
    BOOLEAN IsCanceled = FALSE;

    *MapDeviceHandle = NULL;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MapTransferSpinLock);

    if (!(Transfer->Flags & (TRANSFER_FLAG_SUBMITED | TRANSFER_FLAG_PARENT | TRANSFER_FLAG_COMPLETED)) &&
        Transfer->TransferLink.Flink)
    {
        if (Transfer->Flags & TRANSFER_FLAG_MAP_QUEUED)
        {
            InterlockedAnd((PLONG)&Transfer->Flags, ~TRANSFER_FLAG_MAP_QUEUED);
            RemoveEntryList(&Transfer->MappingLink);
            *MapDeviceHandle = Transfer->Urb->UrbHeader.UsbdDeviceHandle;
        }

        RemoveEntryList(&Transfer->TransferLink);
        InsertTailList(&Transfer->Endpoint->CancelList, &Transfer->TransferLink);
        IsCanceled = TRUE;
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MapTransferSpinLock);

    return IsCanceled;
}

/* The client can close the pipe as soon as its request ends, so the endpoint is pinned while it is still used */
static
VOID
NTAPI
USBPORT_CancelActiveTransferIrp(
    _Inout_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PDEVICE_OBJECT FdoDevice = USBPORT_GetFdoDevice(DeviceObject);
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_DEVICE_HANDLE MapDeviceHandle;
    PUSBPORT_TRANSFER Transfer;
    PUSBPORT_ENDPOINT Endpoint;
    BOOLEAN IsCanceled;
    KIRQL OldIrql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);

    KeAcquireSpinLock(&FdoExtension->FlushTransferSpinLock, &OldIrql);

    /* The request can have ended since the lock was released, its memory is not touched then */
    if (!USBPORT_IsTransferIrpActive(FdoDevice, Irp))
    {
        KeReleaseSpinLock(&FdoExtension->FlushTransferSpinLock, OldIrql);
        return;
    }

    Transfer = USBPORT_GetTransferOfIrp(Irp);
    Endpoint = Transfer->Endpoint;
    InterlockedIncrement(&Endpoint->TimeoutPin);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_CANCELED);
    if (Transfer->Flags & TRANSFER_FLAG_PARENT)
        USBPORT_CancelParts(Transfer);

    IsCanceled = USBPORT_CancelUnsentTransfer(FdoExtension, Transfer, &MapDeviceHandle);

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);
    KeReleaseSpinLock(&FdoExtension->FlushTransferSpinLock, OldIrql);

    if (IsCanceled)
        USBPORT_FlushCancelList(Endpoint);

    USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
    USBPORT_ReleaseEndpointPin(Endpoint);

    /* The transfer held the device for a mapping that does not happen any more */
    if (MapDeviceHandle)
        InterlockedDecrement(&MapDeviceHandle->DeviceHandleLock);
}

/* One transfer that was not sent yet is enough: it is sent first, and only then the next one is mapped */
static
BOOLEAN
USBPORT_HasUnsentTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PLIST_ENTRY Entry;

    if (Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0)
        return FALSE;

    for (Entry = Endpoint->TransferList.Flink; Entry != &Endpoint->TransferList; Entry = Entry->Flink)
    {
        if (!(CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink)->Flags & (TRANSFER_FLAG_SUBMITED | TRANSFER_FLAG_COMPLETED)))
            return TRUE;
    }

    return FALSE;
}

/* A request without a cancel routine is being cancelled and does not hold up those behind it. The caller holds EndpointSpinLock */
static
PUSBPORT_TRANSFER
USBPORT_FindStartableTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_TRANSFER Transfer;
    PLIST_ENTRY Entry;

    for (Entry = Endpoint->PendingTransferList.Flink; Entry != &Endpoint->PendingTransferList; Entry = Entry->Flink)
    {
        Transfer = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink);
        if (!Transfer->Irp || Transfer->Irp->CancelRoutine)
            return Transfer;
    }

    return NULL;
}

static
USBPORT_PENDING_STATE
USBPORT_TakePendingTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _Out_ PUSBPORT_TRANSFER *TakenTransfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    USBPORT_PENDING_STATE State = PendingHeld;
    PUSBPORT_TRANSFER Transfer;
    KIRQL OldIrql;

    *TakenTransfer = NULL;

    KeAcquireSpinLock(&FdoExtension->FlushPendingTransferSpinLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    if (FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND)
    {
        State = PendingSuspended;
    }
    else if (!USBPORT_HasUnsentTransfer(Endpoint) && !FdoExtension->PendingTransfersStopped)
    {
        State = PendingEmpty;
        Transfer = USBPORT_FindStartableTransfer(Endpoint);

        /* The request can still be cancelled up to here, then the next one is looked for */
        while (Transfer && Transfer->Irp && !IoSetCancelRoutine(Transfer->Irp, NULL))
            Transfer = USBPORT_FindStartableTransfer(Endpoint);

        if (Transfer)
        {
            /* Closing the endpoint waits while the lock is above 1, because the transfer is on no list */
            InterlockedIncrement(&Endpoint->FlushPendingLock);
            USBPORT_UnlinkTransfer(Transfer);

            if (Transfer->Irp)
                USBPORT_RemovePendingTransferIrp(FdoDevice, Transfer->Irp);

            *TakenTransfer = Transfer;
            State = PendingTaken;
        }
    }

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);
    KeReleaseSpinLock(&FdoExtension->FlushPendingTransferSpinLock, OldIrql);

    return State;
}

/* Returns TRUE when the buffer has to be mapped before the transfer can go on TransferList. The caller holds FlushTransferSpinLock */
static
BOOLEAN
USBPORT_QueueActiveTransfer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle = Transfer->Urb->UrbHeader.UsbdDeviceHandle;
    BOOLEAN IsMapped = FALSE;

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    if ((Endpoint->Flags & ENDPOINT_FLAG_NUKE) || (Transfer->Flags & TRANSFER_FLAG_ABORTED))
    {
        InsertTailList(&Endpoint->CancelList, &Transfer->TransferLink);
    }
    else if (!Transfer->TransferParameters.TransferBufferLength || !(Endpoint->Flags & ENDPOINT_FLAG_DMA_TYPE))
    {
        InsertTailList(&Endpoint->TransferList, &Transfer->TransferLink);
    }
    else
    {
        InsertTailList(&Endpoint->MappingTransferList, &Transfer->MappingLink);
        IsMapped = TRUE;
    }

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

    if (IsMapped)
    {
        KeAcquireSpinLockAtDpcLevel(&FdoExtension->MapTransferSpinLock);
        InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_MAP_QUEUED);
        InsertTailList(&FdoExtension->MapTransferList, &Transfer->TransferLink);
        InterlockedIncrement(&DeviceHandle->DeviceHandleLock);
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MapTransferSpinLock);
    }

    return IsMapped;
}

static
BOOLEAN
USBPORT_StartTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsCanceled = FALSE;
    BOOLEAN IsMapped = FALSE;
    PIRP Irp = Transfer->Irp;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->FlushTransferSpinLock, &OldIrql);

    if (Irp)
    {
        IoSetCancelRoutine(Irp, USBPORT_CancelActiveTransferIrp);

        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
        {
            IsCanceled = TRUE;
        }
        else
        {
            USBPORT_FindUrbInIrpTable(FdoExtension->ActiveIrpTable, Transfer->Urb, Irp);
            USBPORT_InsertIrpInTable(FdoExtension->ActiveIrpTable, Irp);
        }
    }

    if (!IsCanceled)
        IsMapped = USBPORT_QueueActiveTransfer(FdoExtension, Endpoint, Transfer);

    KeReleaseSpinLock(&FdoExtension->FlushTransferSpinLock, OldIrql);

    if (IsCanceled)
        USBPORT_CompleteTransferSafe(Transfer, USBD_STATUS_CANCELED);

    InterlockedDecrement(&Endpoint->FlushPendingLock);

    return IsMapped;
}

static
USBPORT_PENDING_STATE
USBPORT_StartPendingTransfers(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    USBPORT_PENDING_STATE State;
    PUSBPORT_TRANSFER Transfer;
    KIRQL OldIrql;

    do
    {
        State = USBPORT_TakePendingTransfer(FdoDevice, Endpoint, &Transfer);

        if (State == PendingTaken && USBPORT_StartTransfer(FdoDevice, Endpoint, Transfer))
        {
            USBPORT_FlushMapTransfers(FdoDevice);
        }
        else if (State != PendingSuspended)
        {
            KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
            USBPORT_EndpointWorker(Endpoint, FALSE);
            KeLowerIrql(OldIrql);
        }
    }
    while (State == PendingTaken);

    return State;
}

/* The caller keeps the endpoint from being deleted */
VOID
NTAPI
USBPORT_FlushPendingTransfers(
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PDEVICE_OBJECT FdoDevice = Endpoint->FdoDevice;
    USBPORT_PENDING_STATE State;
    BOOLEAN IsAgain = TRUE;
    KIRQL OldIrql;

    while (IsAgain && !InterlockedCompareExchange(&Endpoint->FlushPendingLock, 1, 0))
    {
        State = USBPORT_StartPendingTransfers(FdoDevice, Endpoint);
        InterlockedDecrement(&Endpoint->FlushPendingLock);

        /* A transfer that was queued after the last look found the lock taken */
        KeAcquireSpinLock(&Endpoint->EndpointSpinLock, &OldIrql);
        IsAgain = State == PendingEmpty && USBPORT_FindStartableTransfer(Endpoint) != NULL;
        KeReleaseSpinLock(&Endpoint->EndpointSpinLock, OldIrql);
    }
}

/* Only the worker thread calls this, and nobody else deletes endpoints */
VOID
NTAPI
USBPORT_FlushAllEndpoints(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    LIST_ENTRY FlushList;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    InitializeListHead(&FlushList);

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

        if (USBPORT_GetEndpointState(Endpoint) != USBPORT_ENDPOINT_CLOSED)
            InsertTailList(&FlushList, &Endpoint->FlushLink);
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    while (!IsListEmpty(&FlushList))
    {
        Endpoint = CONTAINING_RECORD(RemoveHeadList(&FlushList), USBPORT_ENDPOINT, FlushLink);

        if (!IsListEmpty(&Endpoint->PendingTransferList))
            USBPORT_FlushPendingTransfers(Endpoint);
    }
}

static
VOID
USBPORT_QueuePendingTransfer(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    USBPORT_ResetEndpointIdle(Endpoint);

    if (Transfer->TimeOut && !Transfer->Time.QuadPart)
        Transfer->Time.QuadPart = KeQueryInterruptTime() + Transfer->TimeOut * 10000ULL;

    Transfer->Urb->UrbHeader.Status = USBD_STATUS_PENDING;
    ExInterlockedInsertTailList(&Endpoint->PendingTransferList, &Transfer->TransferLink, &Endpoint->EndpointSpinLock);
}

static
VOID
USBPORT_QueuePendingTransferIrp(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Endpoint->FdoDevice->DeviceExtension;
    BOOLEAN IsCanceled;
    KIRQL OldIrql;

    Irp->IoStatus.Status = STATUS_PENDING;
    IoMarkIrpPending(Irp);

    /* The cancel routine waits for this lock, so it finds the request queued */
    KeAcquireSpinLock(&FdoExtension->FlushPendingTransferSpinLock, &OldIrql);

    IoSetCancelRoutine(Irp, USBPORT_CancelPendingTransferIrp);
    IsCanceled = Irp->Cancel && IoSetCancelRoutine(Irp, NULL);

    if (!IsCanceled)
    {
        USBPORT_InsertIrpInTable(FdoExtension->PendingIrpTable, Irp);
        USBPORT_QueuePendingTransfer(Endpoint, Transfer);
    }

    KeReleaseSpinLock(&FdoExtension->FlushPendingTransferSpinLock, OldIrql);

    if (IsCanceled)
        USBPORT_CompleteTransferSafe(Transfer, USBD_STATUS_CANCELED);
}

static
VOID
USBPORT_InitializeParameters(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _Inout_ PUSBPORT_TRANSFER Transfer,
    _Inout_ PURB Urb)
{
    PUSBPORT_TRANSFER_PARAMETERS Parameters = &Transfer->TransferParameters;
    BOOLEAN IsRead;

    if (Urb->UrbControlTransfer.TransferFlags & USBD_DEFAULT_PIPE_TRANSFER)
        Urb->UrbHeader.Function = URB_FUNCTION_CONTROL_TRANSFER;

    Parameters->TransferBufferLength = Urb->UrbControlTransfer.TransferBufferLength;
    Parameters->TransferFlags = Urb->UrbControlTransfer.TransferFlags;

    IsRead = (Parameters->TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0;
    Transfer->Direction = IsRead ? USBPORT_DMA_DIRECTION_FROM_DEVICE : USBPORT_DMA_DIRECTION_TO_DEVICE;
    Transfer->TransferBufferMDL = Urb->UrbControlTransfer.TransferBufferMDL;

    if (Transfer->TransferBufferMDL && Parameters->TransferBufferLength && !(Transfer->Flags & TRANSFER_FLAG_ISO))
    {
        KeFlushIoBuffers(Transfer->TransferBufferMDL, IsRead, TRUE);
    }

    if (Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_CONTROL)
        RtlCopyMemory(&Parameters->SetupPacket, Urb->UrbControlTransfer.SetupPacket, sizeof(Parameters->SetupPacket));

    /* It counts what was moved from now on */
    Urb->UrbControlTransfer.TransferBufferLength = 0;
}

/* The caller holds the device by DeviceHandleLock, this function releases it */
VOID
NTAPI
USBPORT_QueueTransferUrb(
    _In_ PURB Urb)
{
    PUSBPORT_TRANSFER Transfer = Urb->UrbControlTransfer.hca.Reserved8[0];
    PUSBPORT_DEVICE_HANDLE DeviceHandle = Urb->UrbHeader.UsbdDeviceHandle;
    PUSBPORT_ENDPOINT Endpoint = Transfer->Endpoint;

    /* The URB can be gone as soon as the transfer is queued, and the client can close the pipe when it has ended */
    InterlockedIncrement(&Endpoint->TimeoutPin);

    InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_QUEUENE_EMPTY);
    USBPORT_InitializeParameters(Endpoint, Transfer, Urb);

    if (Transfer->Irp)
        USBPORT_QueuePendingTransferIrp(Endpoint, Transfer, Transfer->Irp);
    else
        USBPORT_QueuePendingTransfer(Endpoint, Transfer);

    USBPORT_FlushPendingTransfers(Endpoint);
    USBPORT_ReleaseEndpointPin(Endpoint);

    InterlockedDecrement(&DeviceHandle->DeviceHandleLock);
}
