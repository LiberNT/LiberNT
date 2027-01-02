/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests that are longer than one transfer of the controller: they are sent in parts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

typedef struct _USBPORT_SPLIT_POSITION
{
    ULONG Element;
    SIZE_T Offset;
} USBPORT_SPLIT_POSITION, *PUSBPORT_SPLIT_POSITION;

/* Describes the next Length bytes behind Position. Returns the number of elements, also without a place for them */
static
ULONG
USBPORT_TakeElements(
    _In_ PUSBPORT_SCATTER_GATHER_LIST List,
    _Inout_ PUSBPORT_SPLIT_POSITION Position,
    _In_ SIZE_T Length,
    _Out_opt_ PUSBPORT_SCATTER_GATHER_ELEMENT Elements)
{
    PUSBPORT_SCATTER_GATHER_ELEMENT Element;
    SIZE_T Done = 0;
    ULONG Count = 0;
    SIZE_T Size;

    while (Done < Length)
    {
        Element = &List->SgElement[Position->Element];
        Size = min(Element->SgTransferLength - Position->Offset, Length - Done);

        if (Elements)
        {
            Elements[Count] = *Element;
            Elements[Count].SgPhysicalAddress.QuadPart += Position->Offset;
            Elements[Count].SgTransferLength = (ULONG)Size;
            Elements[Count].SgOffset = (ULONG)Done;
        }

        Position->Offset += Size;
        if (Position->Offset == Element->SgTransferLength)
        {
            Position->Element++;
            Position->Offset = 0;
        }

        Done += Size;
        Count++;
    }

    return Count;
}

static
PUSBPORT_TRANSFER
USBPORT_CreatePart(
    _In_ PUSBPORT_TRANSFER ParentTransfer,
    _Inout_ PUSBPORT_SPLIT_POSITION Position,
    _In_ SIZE_T Offset,
    _In_ SIZE_T Length)
{
    SIZE_T MiniportLength = ParentTransfer->FullTransferLength - ParentTransfer->PortTransferLength;
    USBPORT_SPLIT_POSITION Start = *Position;
    PUSBPORT_TRANSFER Part;
    SIZE_T PortLength;
    ULONG Count;

    Count = USBPORT_TakeElements(&ParentTransfer->SgList, Position, Length, NULL);
    PortLength = sizeof(USBPORT_TRANSFER) + (Count - 1) * sizeof(USBPORT_SCATTER_GATHER_ELEMENT);

    Part = ExAllocatePoolWithTag(NonPagedPool, PortLength + MiniportLength, USB_PORT_TAG);
    if (!Part)
        return NULL;

    RtlZeroMemory(Part, PortLength + MiniportLength);

    Part->Flags = USBPORT_TRANSFER_PART;
    Part->Irp = ParentTransfer->Irp;
    Part->Urb = ParentTransfer->Urb;
    Part->PortTransferLength = PortLength;
    Part->FullTransferLength = PortLength + MiniportLength;
    Part->Endpoint = ParentTransfer->Endpoint;
    Part->FdoDevice = ParentTransfer->FdoDevice;
    Part->TransferParameters = ParentTransfer->TransferParameters;
    Part->TransferParameters.TransferBufferLength = (ULONG)Length;
    Part->TransferParameters.IsTransferSplited = TRUE;
    Part->TransferBufferMDL = ParentTransfer->TransferBufferMDL;
    Part->Direction = ParentTransfer->Direction;
    Part->ParentTransfer = ParentTransfer;
    KeInitializeSpinLock(&Part->TransferSpinLock);
    InitializeListHead(&Part->SplitTransfersList);
    USBPORT_InitializeMiniportTransfer(Part);

    Part->SgList.Flags = ParentTransfer->SgList.Flags;
    Part->SgList.CurrentVa = ParentTransfer->SgList.CurrentVa + Offset;
    if (ParentTransfer->SgList.MappedSystemVa)
        Part->SgList.MappedSystemVa = (PUCHAR)ParentTransfer->SgList.MappedSystemVa + Offset;
    Part->SgList.SgElementCount = USBPORT_TakeElements(&ParentTransfer->SgList, &Start, Length, Part->SgList.SgElement);

    return Part;
}

/* Returns FALSE and leaves no part when they cannot all be made */
static
BOOLEAN
USBPORT_CreateParts(
    _Inout_ PUSBPORT_TRANSFER Transfer,
    _In_ SIZE_T PartLength,
    _Inout_ PLIST_ENTRY List)
{
    SIZE_T TransferLength = Transfer->TransferParameters.TransferBufferLength;
    USBPORT_SPLIT_POSITION Position = {0, 0};
    PUSBPORT_TRANSFER Part;
    SIZE_T Offset;
    SIZE_T Length;

    for (Offset = 0; Offset < TransferLength; Offset += Length)
    {
        Length = min(PartLength, TransferLength - Offset);

        Part = USBPORT_CreatePart(Transfer, &Position, Offset, Length);
        if (!Part)
        {
            while (!IsListEmpty(List))
                ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(List), USBPORT_TRANSFER, TransferLink), USB_PORT_TAG);

            InitializeListHead(&Transfer->SplitTransfersList);
            return FALSE;
        }

        InsertTailList(List, &Part->TransferLink);
        InsertTailList(&Transfer->SplitTransfersList, &Part->SplitLink);
    }

    InterlockedOr((PLONG)&Transfer->Flags, USBPORT_TRANSFER_PARENT);
    return TRUE;
}

/* List gets what is to be sent: the transfer, or its parts, or nothing when it cannot be sent. The caller holds EndpointLock */
VOID
NTAPI
USBPORT_SplitTransfer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ PUSBPORT_TRANSFER Transfer,
    _Inout_ PLIST_ENTRY List)
{
    PUSBPORT_ENDPOINT_PROPERTIES Properties = &Endpoint->EndpointProperties;
    ULONG PartLength = 0;

    UNREFERENCED_PARAMETER(FdoDevice);

    Transfer->USBDStatus = USBD_STATUS_SUCCESS; /* the first part that fails changes it */
    InitializeListHead(&Transfer->SplitTransfersList);
    InitializeListHead(List);

    if (Transfer->TransferParameters.TransferBufferLength <= Properties->MaxTransferSize)
    {
        InsertTailList(List, &Transfer->TransferLink);
        return;
    }

    /* A part ends with a whole packet, or the device would take it for the end of the request */
    if (Properties->TotalMaxPacketSize &&
        (Properties->TransferType == USBPORT_TRANSFER_TYPE_BULK || Properties->TransferType == USBPORT_TRANSFER_TYPE_INTERRUPT))
    {
        PartLength = Properties->MaxTransferSize - Properties->MaxTransferSize % Properties->TotalMaxPacketSize;
    }

    if (!PartLength || !USBPORT_CreateParts(Transfer, PartLength, List))
        USBPORT_QueueDoneTransfer(Transfer, USBD_STATUS_INSUFFICIENT_RESOURCES);
}

/*
 * Marks a part as completed, returns FALSE when it already was. A part that moved fewer bytes than asked for is the end of its
 * request: the parts that were not sent yet end with it and count nothing, the controller still gives back those that it has.
 */
BOOLEAN
USBPORT_CompletePart(
    _In_ PUSBPORT_TRANSFER Part)
{
    PUSBPORT_TRANSFER ParentTransfer = Part->ParentTransfer;
    PUSBPORT_TRANSFER OtherPart;
    BOOLEAN IsFirst;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ParentTransfer->TransferSpinLock, &OldIrql);

    IsFirst = !InterlockedBitTestAndSet((PLONG)&Part->Flags, USBPORT_TRANSFER_COMPLETED_BIT);

    if (IsFirst && Part->MovedLength < Part->TransferParameters.TransferBufferLength)
    {
        for (Entry = ParentTransfer->SplitTransfersList.Flink; Entry != &ParentTransfer->SplitTransfersList; Entry = Entry->Flink)
        {
            OtherPart = CONTAINING_RECORD(Entry, USBPORT_TRANSFER, SplitLink);

            if (OtherPart->Flags & (USBPORT_TRANSFER_SUBMITTED | USBPORT_TRANSFER_COMPLETED))
                continue;

            InterlockedOr((PLONG)&OtherPart->Flags, USBPORT_TRANSFER_COMPLETED);
            USBPORT_InsertDoneTransfer(OtherPart, USBD_STATUS_SUCCESS);
        }
    }

    KeReleaseSpinLock(&ParentTransfer->TransferSpinLock, OldIrql);

    return IsFirst;
}

/* Waits until the part in front is through with the others. The caller holds EndpointLock, so the part is not freed */
BOOLEAN
USBPORT_IsPartCompleted(
    _In_ PUSBPORT_TRANSFER Part)
{
    PUSBPORT_TRANSFER ParentTransfer = Part->ParentTransfer;
    BOOLEAN IsCompleted;

    KeAcquireSpinLockAtDpcLevel(&ParentTransfer->TransferSpinLock);
    IsCompleted = (Part->Flags & USBPORT_TRANSFER_COMPLETED) != 0;
    KeReleaseSpinLockFromDpcLevel(&ParentTransfer->TransferSpinLock);

    return IsCompleted;
}

/* Returns TRUE for the last part, the caller then ends the parent. The first error is that of the request */
static
BOOLEAN
USBPORT_AccountPart(
    _Inout_ PUSBPORT_TRANSFER ParentTransfer,
    _In_ PUSBPORT_TRANSFER Part,
    _In_ USBD_STATUS Status)
{
    ParentTransfer->MovedLength += Part->MovedLength;
    if (ParentTransfer->USBDStatus == USBD_STATUS_SUCCESS)
        ParentTransfer->USBDStatus = Status;

    RemoveEntryList(&Part->SplitLink);

    return IsListEmpty(&ParentTransfer->SplitTransfersList);
}

/* The part is on no list of the endpoint any more, and the caller keeps the endpoint from being deleted */
VOID
NTAPI
USBPORT_EndTransferPart(
    _In_ PUSBPORT_TRANSFER SplitTransfer)
{
    PUSBPORT_TRANSFER ParentTransfer = SplitTransfer->ParentTransfer;
    PUSBPORT_ENDPOINT Endpoint = SplitTransfer->Endpoint;
    BOOLEAN IsLast;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ParentTransfer->TransferSpinLock, &OldIrql);
    IsLast = USBPORT_AccountPart(ParentTransfer, SplitTransfer, SplitTransfer->USBDStatus);
    KeReleaseSpinLock(&ParentTransfer->TransferSpinLock, OldIrql);

    ExFreePoolWithTag(SplitTransfer, USB_PORT_TAG);

    if (!IsLast)
        return;

    if (ParentTransfer->USBDStatus != USBD_STATUS_CANCELED)
    {
        USBPORT_EndTransfer(ParentTransfer);
        return;
    }

    /* Another part was taken back, so the request ends in the same way as if that one had been the last */
    KeAcquireSpinLock(&Endpoint->EndpointLock, &OldIrql);
    InsertTailList(&Endpoint->CancelledTransfers, &ParentTransfer->TransferLink);
    KeReleaseSpinLock(&Endpoint->EndpointLock, OldIrql);

    USBPORT_FlushCancelList(Endpoint);
}

/* Takes a part back that the controller does not have any more. The caller holds EndpointLock */
VOID
NTAPI
USBPORT_CancelSplitTransfer(
    _In_ PUSBPORT_TRANSFER SplitTransfer)
{
    PUSBPORT_TRANSFER ParentTransfer = SplitTransfer->ParentTransfer;
    PUSBPORT_ENDPOINT Endpoint = SplitTransfer->Endpoint;
    BOOLEAN IsCompleted;
    BOOLEAN IsLast = FALSE;

    KeAcquireSpinLockAtDpcLevel(&ParentTransfer->TransferSpinLock);

    /* USBPORT_EndDoneTransfers has a completed one */
    IsCompleted = (SplitTransfer->Flags & USBPORT_TRANSFER_COMPLETED) != 0;
    if (!IsCompleted)
    {
        RemoveEntryList(&SplitTransfer->TransferLink);
        InterlockedOr((PLONG)&ParentTransfer->Flags, SplitTransfer->Flags & USBPORT_TRANSFER_DEVICE_GONE);
        IsLast = USBPORT_AccountPart(ParentTransfer, SplitTransfer, USBD_STATUS_CANCELED);
    }

    KeReleaseSpinLockFromDpcLevel(&ParentTransfer->TransferSpinLock);

    if (!IsCompleted)
        ExFreePoolWithTag(SplitTransfer, USB_PORT_TAG);

    if (IsLast)
        InsertTailList(&Endpoint->CancelledTransfers, &ParentTransfer->TransferLink);
}
