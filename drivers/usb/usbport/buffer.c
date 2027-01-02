/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory that the driver shares with the controller, and the buffers of it that are kept
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* Blocks of at most this size are kept on the first list, longer ones on the second */
#define USBPORT_SHORT_BLOCK 0x10000

static const ULONG USBPORT_KeptBufferLimits[] = {8, 4};

C_ASSERT(RTL_NUMBER_OF(USBPORT_KeptBufferLimits) == RTL_NUMBER_OF(((PUSBPORT_CONTROLLER)0)->KeptBuffers));

/* The header is at the end of the block. Returns 0 for a length that no block can have */
static
ULONG
USBPORT_GetBlockLength(
    _In_ SIZE_T BufferLength)
{
    if (!BufferLength || BufferLength > MAXULONG - PAGE_SIZE - sizeof(USBPORT_DMA_BLOCK))
        return 0;

    return (ULONG)ROUND_TO_PAGES(BufferLength + sizeof(USBPORT_DMA_BLOCK));
}

PUSBPORT_DMA_BLOCK
NTAPI
USBPORT_AllocateCommonBuffer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ SIZE_T BufferLength)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PDMA_ADAPTER DmaAdapter = FdoExtension->DmaAdapter;
    ULONG Length = USBPORT_GetBlockLength(BufferLength);
    PUSBPORT_DMA_BLOCK Header;
    PHYSICAL_ADDRESS BusAddress;
    PUCHAR Block;

    if (!Length || !DmaAdapter)
        return NULL;

    Block = DmaAdapter->DmaOperations->AllocateCommonBuffer(DmaAdapter, Length, &BusAddress, TRUE);
    if (!Block)
        return NULL;

    RtlZeroMemory(Block, Length);

    Header = (PUSBPORT_DMA_BLOCK)(Block + Length) - 1;
    Header->Length = Length;
    Header->BusAddress = BusAddress;
    Header->BufferLength = Length - sizeof(*Header);
    Header->VirtualAddress = (ULONG_PTR)Block;
    Header->PhysicalAddress = BusAddress.QuadPart;

    return Header;
}

VOID
NTAPI
USBPORT_FreeCommonBuffer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PUSBPORT_DMA_BLOCK DmaBlock)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PDMA_ADAPTER DmaAdapter = FdoExtension->DmaAdapter;

    DmaAdapter->DmaOperations->FreeCommonBuffer(DmaAdapter,
                                                DmaBlock->Length,
                                                DmaBlock->BusAddress,
                                                (PVOID)DmaBlock->VirtualAddress,
                                                TRUE);
}

VOID
USBPORT_InitializeKeptBuffers(
    _Out_ PUSBPORT_CONTROLLER FdoExtension)
{
    ULONG Index;

    KeInitializeSpinLock(&FdoExtension->KeptBufferSpinLock);

    for (Index = 0; Index < RTL_NUMBER_OF(FdoExtension->KeptBuffers); Index++)
    {
        InitializeListHead(&FdoExtension->KeptBuffers[Index].List);
        FdoExtension->KeptBuffers[Index].Count = 0;
    }
}

/* The contents are those of the last transfer */
PUSBPORT_DMA_BLOCK
USBPORT_TakeKeptBuffer(
    _Inout_ PUSBPORT_CONTROLLER FdoExtension,
    _In_ SIZE_T BufferLength)
{
    ULONG Length = USBPORT_GetBlockLength(BufferLength);
    PUSBPORT_KEPT_BUFFERS Kept = &FdoExtension->KeptBuffers[Length > USBPORT_SHORT_BLOCK];
    PUSBPORT_DMA_BLOCK Header = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (!Length)
        return NULL;

    KeAcquireSpinLock(&FdoExtension->KeptBufferSpinLock, &OldIrql);

    for (Entry = Kept->List.Flink; Entry != &Kept->List; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, USBPORT_DMA_BLOCK, KeptLink)->Length >= Length)
        {
            Header = CONTAINING_RECORD(Entry, USBPORT_DMA_BLOCK, KeptLink);
            RemoveEntryList(Entry);
            Kept->Count--;
            break;
        }
    }

    KeReleaseSpinLock(&FdoExtension->KeptBufferSpinLock, OldIrql);

    return Header;
}

/* A transfer ends at DISPATCH_LEVEL, where its buffer cannot be freed. The worker thread frees what is too much */
VOID
USBPORT_KeepCommonBuffer(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_DMA_BLOCK DmaBlock)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    ULONG Index = DmaBlock->Length > USBPORT_SHORT_BLOCK;
    PUSBPORT_KEPT_BUFFERS Kept = &FdoExtension->KeptBuffers[Index];
    BOOLEAN IsTooMuch;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->KeptBufferSpinLock, &OldIrql);

    Entry = Kept->List.Flink;
    while (Entry != &Kept->List &&
           CONTAINING_RECORD(Entry, USBPORT_DMA_BLOCK, KeptLink)->Length < DmaBlock->Length)
    {
        Entry = Entry->Flink;
    }

    InsertTailList(Entry, &DmaBlock->KeptLink);
    IsTooMuch = ++Kept->Count > USBPORT_KeptBufferLimits[Index];

    KeReleaseSpinLock(&FdoExtension->KeptBufferSpinLock, OldIrql);

    if (IsTooMuch)
        USBPORT_SignalWorkerThread(FdoDevice);
}

/* Frees the shortest ones above the limit, or all */
VOID
USBPORT_FreeKeptBuffers(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ BOOLEAN IsAll)
{
    PUSBPORT_CONTROLLER FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_DMA_BLOCK Header;
    PUSBPORT_KEPT_BUFFERS Kept;
    KIRQL OldIrql;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(FdoExtension->KeptBuffers); Index++)
    {
        Kept = &FdoExtension->KeptBuffers[Index];

        do
        {
            Header = NULL;

            KeAcquireSpinLock(&FdoExtension->KeptBufferSpinLock, &OldIrql);

            if (Kept->Count > (IsAll ? 0 : USBPORT_KeptBufferLimits[Index]))
            {
                Header = CONTAINING_RECORD(RemoveHeadList(&Kept->List), USBPORT_DMA_BLOCK, KeptLink);
                Kept->Count--;
            }

            KeReleaseSpinLock(&FdoExtension->KeptBufferSpinLock, OldIrql);

            if (Header)
                USBPORT_FreeCommonBuffer(FdoDevice, Header);
        }
        while (Header);
    }
}

/* Miniports count on the start of the buffer for an address that is not in it */
PVOID
NTAPI
USBPORT_GetMappedVirtualAddress(
    _In_ ULONG PhysicalAddress,
    _In_ PVOID MiniPortExtension,
    _In_opt_ PVOID MiniPortEndpoint)
{
    PUSBPORT_DMA_BLOCK Header;
    ULONGLONG Offset;

    UNREFERENCED_PARAMETER(MiniPortExtension);

    if (!MiniPortEndpoint)
        return NULL;

    Header = ((PUSBPORT_ENDPOINT)MiniPortEndpoint - 1)->DmaBlock;
    if (!Header)
        return NULL;

    Offset = PhysicalAddress - Header->PhysicalAddress;
    if (Offset >= Header->BufferLength)
        Offset = 0;

    return (PUCHAR)Header->VirtualAddress + Offset;
}
