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

/* The transfer stays on the lists of its endpoint until USBPORT_EndDoneTransfers comes to it */
VOID
USBPORT_InsertDoneTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus)
{
    PUSBPORT_CONTROLLER FdoExtension = Transfer->FdoDevice->DeviceExtension;

    Transfer->USBDStatus = USBDStatus;
    ExInterlockedInsertTailList(&FdoExtension->DoneTransferList, &Transfer->DoneLink, &FdoExtension->DoneTransferSpinLock);
}

/* MovedLength of a part is set before. The caller can hold EndpointLock or MiniportSpinLock */
VOID
USBPORT_QueueDoneTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus)
{
    PUSBPORT_CONTROLLER FdoExtension = Transfer->FdoDevice->DeviceExtension;
    BOOLEAN IsFirst;

    if (Transfer->Flags & USBPORT_TRANSFER_PART)
        IsFirst = USBPORT_CompletePart(Transfer);
    else
        IsFirst = !InterlockedBitTestAndSet((PLONG)&Transfer->Flags, USBPORT_TRANSFER_COMPLETED_BIT);

    if (!IsFirst)
    {
        DPRINT1("USBPORT: transfer %p of endpoint %p is completed twice, with %x and %x\n",
                Transfer, Transfer->Endpoint, Transfer->USBDStatus, USBDStatus);
        return;
    }

    USBPORT_InsertDoneTransfer(Transfer, USBDStatus);

    KeInsertQueueDpc(&FdoExtension->FlushDpc, NULL, NULL);
}

/* While the system writes a crash dump no DPC and no thread runs any more. Returns TRUE when nothing else is to be done */
static
BOOLEAN
USBPORT_CompleteDumpTransfer(
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus,
    _In_ ULONG TransferLength)
{
    PUSBPORT_CONTROLLER FdoExtension;
    PUSBPORT_DUMP_CONTEXT Context;

    if (Transfer->Flags & USBPORT_TRANSFER_DUMP)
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

    Transfer->MovedLength = TransferLength;
    USBPORT_QueueDoneTransfer(Transfer, USBDStatus);
}

VOID
NTAPI
USBPORT_EndTransfer(
    _In_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_CONTROLLER FdoExtension = Transfer->FdoDevice->DeviceExtension;
    KIRQL CancelIrql;
    KIRQL OldIrql;

    if (Transfer->Irp)
    {
        KeAcquireSpinLock(&FdoExtension->FlushLock, &OldIrql);

        /* A cancel routine that has begun reads the request until it releases this lock */
        IoAcquireCancelSpinLock(&CancelIrql);
        IoSetCancelRoutine(Transfer->Irp, NULL);
        IoReleaseCancelSpinLock(CancelIrql);

        USBPORT_RemoveActiveTransferIrp(Transfer->FdoDevice, Transfer->Irp);

        KeReleaseSpinLock(&FdoExtension->FlushLock, OldIrql);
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
    BOOLEAN IsPart = (Transfer->Flags & USBPORT_TRANSFER_PART) != 0;
    ULONG SentCount;

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointLock);

    /* The endpoint can be closed and deleted once its last transfer is off the list */
    InterlockedIncrement(&Endpoint->TimeoutPin);

    if (Transfer->TransferLink.Flink)
        USBPORT_Unlink(&Transfer->TransferLink);

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointLock);

    if (IsPart)
        USBPORT_EndTransferPart(Transfer);
    else
        USBPORT_EndTransfer(Transfer);

    /* The next part waits for this one. Without a transfer at the controller the next one does not wait for the worker either */
    if (USBPORT_EndpointHasQueuedTransfers(FdoDevice, Endpoint, &SentCount) && (IsPart || !SentCount))
    {
        USBPORT_SendPendingTransfers(Endpoint);
        USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, USBPORT_VISIT_BY_DPC);
    }

    USBPORT_ReleaseEndpointPin(Endpoint);
}

/* One processor does this at a time, so the transfers of a pipe end in the order in which they were completed */
VOID
NTAPI
USBPORT_EndDoneTransfers(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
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
        Transfer = CONTAINING_RECORD(USBPORT_TakeFirst(&FdoExtension->DoneTransferList), USBPORT_TRANSFER, DoneLink);
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->DoneTransferSpinLock);

        USBPORT_FlushDoneTransfer(FdoDevice, Transfer);
        Count++;

        KeAcquireSpinLockAtDpcLevel(&FdoExtension->DoneTransferSpinLock);
    }

    FdoExtension->DoneTransferFlushActive = FALSE;
    IsUnfinished = !IsListEmpty(&FdoExtension->DoneTransferList);

    KeReleaseSpinLock(&FdoExtension->DoneTransferSpinLock, OldIrql);

    if (IsUnfinished)
        KeInsertQueueDpc(&FdoExtension->FlushDpc, NULL, NULL);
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

    USBPORT_EndDoneTransfers(DeferredContext);
}
