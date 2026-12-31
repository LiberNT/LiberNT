/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buffer of a transfer as the controller sees it, from the map registers to the last flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* MapTransferCallbackState */
#define USBPORT_MAP_CALLBACK_NONE    0
#define USBPORT_MAP_CALLBACK_DONE    1
#define USBPORT_MAP_CALLBACK_PENDING 2 /* AllocateAdapterChannel returned before the callback ran */

/* Returns FALSE when the adapter maps nothing or more than was asked for */
static
BOOLEAN
USBPORT_DescribeBuffer(
    _In_ PDMA_ADAPTER DmaAdapter,
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    BOOLEAN IsWrite = Transfer->Direction == USBPORT_DMA_DIRECTION_TO_DEVICE;
    ULONG TotalLength = Transfer->TransferParameters.TransferBufferLength;
    PUSBPORT_SCATTER_GATHER_LIST SgList = &Transfer->SgList;
    PUSBPORT_SCATTER_GATHER_ELEMENT Element;
    PMDL Mdl = USBPORT_GetDmaMdl(Transfer);
    PHYSICAL_ADDRESS Address;
    ULONG Length;
    ULONG Offset;
    ULONG Done;

    SgList->Flags = 0;
    SgList->CurrentVa = (ULONG_PTR)MmGetMdlVirtualAddress(Mdl);
    SgList->MappedSystemVa = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority);
    SgList->SgElementCount = 0;

    for (Done = 0; Done < TotalLength; Done += Length)
    {
        Length = TotalLength - Done;

        if (Transfer->BounceBuffer)
        {
            Address.QuadPart = Transfer->BounceBuffer->PhysicalAddress;
        }
        else
        {
            Address = DmaAdapter->DmaOperations->MapTransfer(DmaAdapter,
                                                             Mdl,
                                                             Transfer->MapRegisterBase,
                                                             (PVOID)(SgList->CurrentVa + Done),
                                                             &Length,
                                                             IsWrite);
        }

        if (!Length || Length > TotalLength - Done)
            return FALSE;

        for (Offset = 0; Offset < Length; Offset += Element->SgTransferLength)
        {
            Element = &SgList->SgElement[SgList->SgElementCount++];
            Element->SgPhysicalAddress.QuadPart = Address.QuadPart + Offset;
            Element->SgTransferLength = min(Length - Offset, PAGE_SIZE - BYTE_OFFSET(Address.LowPart + Offset));
            Element->SgOffset = Done + Offset;
        }
    }

    return TRUE;
}

/* The transfer goes to its endpoint, to be sent or to be ended */
static
VOID
USBPORT_EndMapping(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_TRANSFER Transfer,
    _In_ USBD_STATUS USBDStatus)
{
    PUSBPORT_DEVICE_HANDLE DeviceHandle = Transfer->Urb->UrbHeader.UsbdDeviceHandle;
    BOOLEAN IsIso = (Transfer->Flags & TRANSFER_FLAG_ISO) != 0;
    PUSBPORT_ENDPOINT Endpoint = Transfer->Endpoint;
    LIST_ENTRY List;

    if (IsIso && USBDStatus == USBD_STATUS_SUCCESS)
        USBDStatus = USBPORT_InitializeIsoTransfer(FdoDevice, &Transfer->Urb->UrbIsochronousTransfer, Transfer);

    InitializeListHead(&List);

    KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

    RemoveEntryList(&Transfer->MappingLink);

    /* While it was mapped it was on no list from which a cancel could take it */
    if (USBDStatus == USBD_STATUS_SUCCESS && (Transfer->Flags & TRANSFER_FLAG_CANCELED))
        USBDStatus = USBD_STATUS_CANCELED;

    if (IsIso && USBDStatus == USBD_STATUS_CANCELED)
        USBPORT_FlushIsoTransfer(Transfer);
    else if (USBDStatus != USBD_STATUS_SUCCESS)
        USBPORT_QueueDoneTransfer(Transfer, USBDStatus, TRUE);
    else if (IsIso)
        InsertTailList(&List, &Transfer->TransferLink);
    else
        USBPORT_SplitTransfer(FdoDevice, Endpoint, Transfer, &List);

    while (!IsListEmpty(&List))
        InsertTailList(&Endpoint->TransferList, RemoveHeadList(&List));

    KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

    USBPORT_EndpointWorker(Endpoint, FALSE);

    /* The removal of the device frees the endpoint once nothing holds the device */
    InterlockedDecrement(&DeviceHandle->DeviceHandleLock);
}

static
IO_ALLOCATION_ACTION
NTAPI
USBPORT_MapTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp,
    _In_ PVOID MapRegisterBase,
    _In_ PVOID Context)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_TRANSFER Transfer = Context;
    USBD_STATUS USBDStatus;

    UNREFERENCED_PARAMETER(Irp);

    Transfer->MapRegisterBase = MapRegisterBase;
    if (USBPORT_DescribeBuffer(FdoExtension->DmaAdapter, Transfer))
        USBDStatus = USBD_STATUS_SUCCESS;
    else
        USBDStatus = USBD_STATUS_INTERNAL_HC_ERROR;

    InterlockedOr((PLONG)&Transfer->Flags, TRANSFER_FLAG_DMA_MAPPED);

    USBPORT_EndMapping(FdoDevice, Transfer, USBDStatus);

    /* The next request waits until this callback has returned, the DPC cannot run on this processor before that */
    if (InterlockedExchange(&FdoExtension->MapTransferCallbackState, USBPORT_MAP_CALLBACK_DONE) ==
        USBPORT_MAP_CALLBACK_PENDING)
    {
        KeInsertQueueDpc(&FdoExtension->MapTransferDpc, NULL, NULL);
    }

    return DeallocateObjectKeepRegisters;
}

/* Returns NULL and lets the next caller of USBPORT_FlushMapTransfers in when nothing is left */
static
PUSBPORT_TRANSFER
USBPORT_TakeMapTransfer(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_TRANSFER Transfer = NULL;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MapTransferSpinLock);

    if (IsListEmpty(&FdoExtension->MapTransferList))
    {
        InterlockedExchange(&FdoExtension->MapTransferBusy, 0);
    }
    else
    {
        Transfer = CONTAINING_RECORD(RemoveHeadList(&FdoExtension->MapTransferList), USBPORT_TRANSFER, TransferLink);
        Transfer->TransferLink.Flink = NULL;
        Transfer->TransferLink.Blink = NULL;
        InterlockedAnd((PLONG)&Transfer->Flags, ~TRANSFER_FLAG_MAP_QUEUED);
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MapTransferSpinLock);

    return Transfer;
}

/* A device object can wait for one adapter channel, so the next transfer comes when the callback of the last one has run */
static
VOID
USBPORT_MapQueuedTransfers(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PDMA_ADAPTER DmaAdapter = FdoExtension->DmaAdapter;
    PUSBPORT_TRANSFER Transfer;
    NTSTATUS Status;
    ULONG Length;
    PMDL Mdl;

    while ((Transfer = USBPORT_TakeMapTransfer(FdoExtension)) != NULL)
    {
        Mdl = Transfer->TransferBufferMDL;
        Transfer->NumberOfMapRegisters = 0;
        if (!Transfer->BounceBuffer)
        {
            Length = Transfer->TransferParameters.TransferBufferLength;
            Transfer->NumberOfMapRegisters = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), Length);
        }

        Status = DmaAdapter->DmaOperations->AllocateAdapterChannel(DmaAdapter,
                                                                   FdoDevice,
                                                                   Transfer->NumberOfMapRegisters,
                                                                   USBPORT_MapTransfer,
                                                                   Transfer);
        if (!NT_SUCCESS(Status))
        {
            USBPORT_EndMapping(FdoDevice, Transfer, USBD_STATUS_INSUFFICIENT_RESOURCES);
            continue;
        }

        if (InterlockedCompareExchange(&FdoExtension->MapTransferCallbackState,
                                       USBPORT_MAP_CALLBACK_PENDING,
                                       USBPORT_MAP_CALLBACK_NONE) == USBPORT_MAP_CALLBACK_NONE)
        {
            break;
        }

        InterlockedExchange(&FdoExtension->MapTransferCallbackState, USBPORT_MAP_CALLBACK_NONE);
    }
}

VOID
NTAPI
USBPORT_FlushMapTransfers(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    if (!InterlockedCompareExchange(&FdoExtension->MapTransferBusy, 1, 0))
        USBPORT_MapQueuedTransfers(FdoDevice);

    KeLowerIrql(OldIrql);
}

VOID
NTAPI
USBPORT_MapTransferDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PDEVICE_OBJECT FdoDevice = DeferredContext;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    InterlockedExchange(&FdoExtension->MapTransferCallbackState, USBPORT_MAP_CALLBACK_NONE);
    USBPORT_MapQueuedTransfers(FdoDevice);
}

/*
 * The miniport has written to the buffer of a read itself. The flush of the map registers can put back what was there
 * before, so the data is written once more after it. The miniport calls this from PollEndpoint, before it completes the
 * transfer.
 */
ULONG
NTAPI
USBPORT_NotifyDoubleBuffer(
    _In_ PVOID MiniPortExtension,
    _In_ PVOID TransferParameters,
    _In_ PVOID Buffer,
    _In_ SIZE_T Length)
{
    PUSBPORT_TRANSFER Transfer = CONTAINING_RECORD(TransferParameters, USBPORT_TRANSFER, TransferParameters);
    PUSBPORT_DOUBLE_BUFFER DoubleBuffer;

    UNREFERENCED_PARAMETER(MiniPortExtension);

    if (Transfer->Direction == USBPORT_DMA_DIRECTION_TO_DEVICE ||
        !Length || Length > Transfer->TransferParameters.TransferBufferLength)
    {
        return 0;
    }

    DoubleBuffer = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(USBPORT_DOUBLE_BUFFER, Data[Length]), USB_PORT_TAG);
    if (!DoubleBuffer)
        return 0;

    DoubleBuffer->Buffer = Buffer;
    DoubleBuffer->Length = Length;
    RtlCopyMemory(DoubleBuffer->Data, Buffer, Length);
    InsertTailList(&Transfer->ParentTransfer->DoubleBufferList, &DoubleBuffer->Link);

    return (ULONG)Length;
}

VOID
USBPORT_UnmapTransfer(
    _Inout_ PUSBPORT_TRANSFER Transfer,
    _In_ ULONG FlushLength)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    PDMA_ADAPTER DmaAdapter = FdoExtension->DmaAdapter;
    PMDL Mdl = USBPORT_GetDmaMdl(Transfer);
    PUSBPORT_DOUBLE_BUFFER DoubleBuffer;
    KIRQL OldIrql;

    if (!(Transfer->Flags & TRANSFER_FLAG_DMA_MAPPED))
        return;

    DmaAdapter->DmaOperations->FlushAdapterBuffers(DmaAdapter,
                                                   Mdl,
                                                   Transfer->MapRegisterBase,
                                                   MmGetMdlVirtualAddress(Mdl),
                                                   FlushLength,
                                                   Transfer->Direction == USBPORT_DMA_DIRECTION_TO_DEVICE);

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    DmaAdapter->DmaOperations->FreeMapRegisters(DmaAdapter, Transfer->MapRegisterBase, Transfer->NumberOfMapRegisters);
    KeLowerIrql(OldIrql);

    while (!IsListEmpty(&Transfer->DoubleBufferList))
    {
        DoubleBuffer = CONTAINING_RECORD(RemoveHeadList(&Transfer->DoubleBufferList), USBPORT_DOUBLE_BUFFER, Link);
        RtlCopyMemory(DoubleBuffer->Buffer, DoubleBuffer->Data, DoubleBuffer->Length);
        ExFreePoolWithTag(DoubleBuffer, USB_PORT_TAG);
    }
}
