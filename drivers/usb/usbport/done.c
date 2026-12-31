/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transfers that the controller is through with, on their way to the end of their request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

/* The requests that end send new ones, and one DPC must not run for too long */
#define USBPORT_MAX_DONE_TRANSFERS_PER_DPC 16

/* The transfer stays on the lists of its endpoint until USBPORT_FlushDoneTransfers comes to it */
VOID
USBPORT_InsertDoneTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;

    Transfer->USBDStatus = USBDStatus;
    ExInterlockedInsertTailList(&FdoExtension->DoneTransferList, &Transfer->DoneLink, &FdoExtension->DoneTransferSpinLock);
}

/* CompletedTransferLen of a part is set before. The caller can hold EndpointSpinLock or MiniportSpinLock */
/* TODO: no return value and no CallerHoldsEndpointLock, once iso.c and roothub.c do not pass it any more */
BOOLEAN
NTAPI
USBPORT_QueueDoneTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus,
    _In_ BOOLEAN CallerHoldsEndpointLock)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    BOOLEAN IsFirst;

    UNREFERENCED_PARAMETER(CallerHoldsEndpointLock);

    if (Transfer->Flags & TRANSFER_FLAG_SPLITED)
        IsFirst = USBPORT_CompletePart(Transfer);
    else
        IsFirst = !InterlockedBitTestAndSet((PLONG)&Transfer->Flags, TRANSFER_FLAG_COMPLETED_BIT);

    if (!IsFirst)
    {
        DPRINT1("USBPORT: transfer %p of endpoint %p is completed twice, with %x and %x\n",
                Transfer, Transfer->Endpoint, Transfer->USBDStatus, USBDStatus);
        return FALSE;
    }

    USBPORT_InsertDoneTransfer(Transfer, USBDStatus);

    return KeInsertQueueDpc(&FdoExtension->TransferFlushDpc, NULL, NULL);
}

/* While the system writes a crash dump no DPC and no thread runs any more. Returns TRUE when nothing else is to be done */
static
BOOLEAN
USBPORT_CompleteDumpTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus,
    _In_ ULONG TransferLength)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension;
    PUSBPORT_DUMP_CONTEXT Context;

    if (Transfer->Flags & TRANSFER_FLAG_DUMP)
    {
        Context = Transfer->DumpContext;
        if (Context)
        {
            Context->TransferStatus = USBDStatus;
            Context->CompletedLength = TransferLength;
            InterlockedExchange(&Context->Completed, 1);
        }

        return TRUE;
    }

    FdoExtension = Transfer->FdoDevice->DeviceExtension;

    Context = FdoExtension->Aux.KeyboardContext;
    if (Context && Context->DumpMode)
    {
        /* A key that was pressed before the keyboard was taken over */
        if (Transfer->Endpoint == Context->BulkInEndpoint && USBD_SUCCESS(USBDStatus) && Transfer->SgList.MappedSystemVa)
        {
            Context->StashLength = min(TransferLength, ROS_USB_KEYBOARD_BOOT_REPORT_SIZE);
            RtlCopyMemory(Context->Stash, Transfer->SgList.MappedSystemVa, Context->StashLength);
        }

        return TRUE;
    }

    Context = FdoExtension->Aux.DumpContext;

    return Context && Context->DumpMode;
}

/* The miniport calls this with MiniportSpinLock held, the one for USB 3 without it */
VOID
NTAPI
USBPORT_MiniportCompleteTransfer(
    _In_ PVOID MiniPortExtension,
    _In_ PVOID MiniPortEndpoint,
    _In_ PVOID TransferParameters,
    _In_ USBD_STATUS USBDStatus,
    _In_ ULONG TransferLength)
{
    PUSBPORT_TRANSFER Transfer;

    UNREFERENCED_PARAMETER(MiniPortExtension);
    UNREFERENCED_PARAMETER(MiniPortEndpoint);

    if (!TransferParameters)
        return;

    Transfer = CONTAINING_RECORD(TransferParameters, USBPORT_TRANSFER, TransferParameters);

    if (USBPORT_CompleteDumpTransfer(Transfer, USBDStatus, TransferLength))
        return;

    Transfer->CompletedTransferLen = TransferLength;
    USBPORT_QueueDoneTransfer(Transfer, USBDStatus, FALSE);
}

VOID
NTAPI
USBPORT_DoneTransfer(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    KIRQL CancelIrql;
    KIRQL OldIrql;

    if (Transfer->Irp)
    {
        KeAcquireSpinLock(&FdoExtension->FlushTransferSpinLock, &OldIrql);

        /* A cancel routine that has begun reads the request until it releases this lock */
        IoAcquireCancelSpinLock(&CancelIrql);
        IoSetCancelRoutine(Transfer->Irp, NULL);
        IoReleaseCancelSpinLock(CancelIrql);

        USBPORT_RemoveActiveTransferIrp(Transfer->FdoDevice, Transfer->Irp);

        KeReleaseSpinLock(&FdoExtension->FlushTransferSpinLock, OldIrql);
    }

    USBPORT_CompleteTransfer(Transfer, Transfer->USBDStatus);
}

static
VOID
USBPORT_FlushDoneTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_ENDPOINT Endpoint = Transfer->Endpoint;
    BOOLEAN IsPart = (Transfer->Flags & TRANSFER_FLAG_SPLITED) != 0;
    ULONG SentCount;

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    /* The endpoint can be closed and deleted once its last transfer is off the list */
    InterlockedIncrement(&Endpoint->TimeoutPin);

    if (Transfer->TransferLink.Flink)
    {
        RemoveEntryList(&Transfer->TransferLink);
        Transfer->TransferLink.Flink = NULL;
        Transfer->TransferLink.Blink = NULL;
    }

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

    if (IsPart)
        USBPORT_DoneSplitTransfer(Transfer);
    else
        USBPORT_DoneTransfer(Transfer);

    /* The next part waits for this one. Without a transfer at the controller the next one does not wait for the worker either */
    if (USBPORT_EndpointHasQueuedTransfers(FdoDevice, Endpoint, &SentCount) && (IsPart || !SentCount))
    {
        USBPORT_FlushPendingTransfers(Endpoint);
        USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, INVALIDATE_ENDPOINT_WORKER_DPC);
    }

    USBPORT_ReleaseEndpointPin(Endpoint);
}

/* One processor does this at a time, so the transfers of a pipe end in the order in which they were completed */
VOID
NTAPI
USBPORT_FlushDoneTransfers(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TRANSFER Transfer;
    BOOLEAN IsUnfinished;
    ULONG Count = 0;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->DoneTransferSpinLock, &OldIrql);

    if (FdoExtension->DoneTransferFlushActive)
    {
        KeReleaseSpinLock(&FdoExtension->DoneTransferSpinLock, OldIrql);
        return;
    }

    FdoExtension->DoneTransferFlushActive = TRUE;

    while (!IsListEmpty(&FdoExtension->DoneTransferList) && Count < USBPORT_MAX_DONE_TRANSFERS_PER_DPC)
    {
        Transfer = CONTAINING_RECORD(RemoveHeadList(&FdoExtension->DoneTransferList), USBPORT_TRANSFER, DoneLink);
        Transfer->DoneLink.Flink = NULL;
        Transfer->DoneLink.Blink = NULL;
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->DoneTransferSpinLock);

        USBPORT_FlushDoneTransfer(FdoDevice, Transfer);
        Count++;

        KeAcquireSpinLockAtDpcLevel(&FdoExtension->DoneTransferSpinLock);
    }

    FdoExtension->DoneTransferFlushActive = FALSE;
    IsUnfinished = !IsListEmpty(&FdoExtension->DoneTransferList);

    KeReleaseSpinLock(&FdoExtension->DoneTransferSpinLock, OldIrql);

    if (IsUnfinished)
        KeInsertQueueDpc(&FdoExtension->TransferFlushDpc, NULL, NULL);
}

VOID
NTAPI
USBPORT_TransferFlushDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    USBPORT_FlushDoneTransfers(DeferredContext);
}
