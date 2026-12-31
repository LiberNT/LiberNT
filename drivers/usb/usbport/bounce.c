/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A buffer in place of the client's one, for a controller that cannot use that
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

static
BOOLEAN
USBPORT_IsAbove4Gb(
    _In_ PMDL Mdl,
    _In_ ULONG PageCount)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Index;

    for (Index = 0; Index < PageCount; Index++)
    {
        if (Pages[Index] > (MAXULONG >> PAGE_SHIFT))
            return TRUE;
    }

    return FALSE;
}

/* A UHCI transfer descriptor has one address, so a packet must not continue on another page */
static
BOOLEAN
USBPORT_CrossesPageInPacket(
    _In_ PUSBPORT_ENDPOINT Endpoint,
    _In_ ULONG ByteOffset,
    _In_ ULONG Length)
{
    ULONG PacketSize = Endpoint->EndpointProperties.TotalMaxPacketSize;
    ULONG FirstLength = PAGE_SIZE - ByteOffset;

    return PacketSize && Length > FirstLength && (FirstLength % PacketSize || PAGE_SIZE % PacketSize);
}

static
BOOLEAN
USBPORT_NeedsBounceBuffer(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_TRANSFER Transfer)
{
    ULONG Version = FdoExtension->MiniPortInterface->Packet.MiniPortVersion;
    ULONG Length = Transfer->TransferParameters.TransferBufferLength;
    PDMA_ADAPTER DmaAdapter = FdoExtension->DmaAdapter;
    PUSBPORT_ENDPOINT Endpoint = Transfer->Endpoint;
    PMDL Mdl = Transfer->TransferBufferMDL;
    ULONG PageCount;

    if (!Length || !Mdl || (Transfer->Flags & TRANSFER_FLAG_ISO) || !(Endpoint->Flags & ENDPOINT_FLAG_DMA_TYPE))
        return FALSE;

    /* It reaches all memory, but what it writes can share a cache line with the client's other data */
    if (Version == USB_MINIPORT_VERSION_XHCI)
    {
        return Endpoint->EndpointProperties.TransferType == USBPORT_TRANSFER_TYPE_CONTROL &&
               Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE &&
               DmaAdapter->DmaOperations->GetDmaAlignment(DmaAdapter) > 1;
    }

    PageCount = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), Length);

    return PageCount > FdoExtension->NumberMapRegs ||
           USBPORT_IsAbove4Gb(Mdl, PageCount) ||
           (Version == USB_MINIPORT_VERSION_UHCI && USBPORT_CrossesPageInPacket(Endpoint, MmGetMdlByteOffset(Mdl), Length));
}

/* Returns FALSE when there is no memory */
BOOLEAN
USBPORT_SetUpBounceBuffer(
    _Inout_ PUSBPORT_TRANSFER Transfer)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Transfer->FdoDevice->DeviceExtension;
    ULONG Length = Transfer->TransferParameters.TransferBufferLength;
    PUSBPORT_COMMON_BUFFER_HEADER Buffer;
    PVOID ClientBuffer;

    if (!USBPORT_NeedsBounceBuffer(FdoExtension, Transfer))
        return TRUE;

    ClientBuffer = MmGetSystemAddressForMdlSafe(Transfer->TransferBufferMDL, NormalPagePriority);
    if (!ClientBuffer)
        return FALSE;

    Buffer = USBPORT_TakeKeptBuffer(FdoExtension, Length);
    if (!Buffer)
    {
        /* FIXME: a client can be at DISPATCH_LEVEL, where a common buffer cannot be allocated */
        Buffer = USBPORT_AllocateCommonBuffer(Transfer->FdoDevice, Length);
    }
    if (!Buffer)
        return FALSE;

    Transfer->BounceMdl = IoAllocateMdl((PVOID)Buffer->VirtualAddress, Length, FALSE, FALSE, NULL);
    if (!Transfer->BounceMdl)
    {
        USBPORT_KeepCommonBuffer(Transfer->FdoDevice, Buffer);
        return FALSE;
    }

    MmBuildMdlForNonPagedPool(Transfer->BounceMdl);
    Transfer->BounceBuffer = Buffer;

    if (Transfer->Direction == USBPORT_DMA_DIRECTION_TO_DEVICE)
        RtlCopyMemory((PVOID)Buffer->VirtualAddress, ClientBuffer, Length);
    else
        RtlZeroMemory((PVOID)Buffer->VirtualAddress, Length);

    return TRUE;
}

/* ReadLength is what the client gets of a read */
VOID
USBPORT_ReleaseBounceBuffer(
    _Inout_ PUSBPORT_TRANSFER Transfer,
    _In_ ULONG ReadLength)
{
    if (!Transfer->BounceBuffer)
        return;

    if (Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE)
    {
        /* USBPORT_SetUpBounceBuffer has mapped it */
        RtlCopyMemory(MmGetSystemAddressForMdlSafe(Transfer->TransferBufferMDL, NormalPagePriority),
                      (PVOID)Transfer->BounceBuffer->VirtualAddress,
                      min(ReadLength, Transfer->TransferParameters.TransferBufferLength));
    }

    IoFreeMdl(Transfer->BounceMdl);
    Transfer->BounceMdl = NULL;

    USBPORT_KeepCommonBuffer(Transfer->FdoDevice, Transfer->BounceBuffer);
    Transfer->BounceBuffer = NULL;
}
