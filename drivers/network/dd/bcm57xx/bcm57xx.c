/*
 * PROJECT:     LiberNT Broadcom BCM5784M Ethernet Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NDIS 6 miniport for the Broadcom BCM5784M, based on the LiberNT VMXNET3 miniport
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#include "bcm57xx.h"

static NDIS_HANDLE BcmDriverHandle;

static const NDIS_OID BcmSupportedOids[] =
{
    OID_GEN_SUPPORTED_LIST,
    OID_GEN_HARDWARE_STATUS,
    OID_GEN_MEDIA_SUPPORTED,
    OID_GEN_MEDIA_IN_USE,
    OID_GEN_MAXIMUM_LOOKAHEAD,
    OID_GEN_MAXIMUM_FRAME_SIZE,
    OID_GEN_LINK_SPEED,
    OID_GEN_TRANSMIT_BLOCK_SIZE,
    OID_GEN_RECEIVE_BLOCK_SIZE,
    OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION,
    OID_GEN_CURRENT_PACKET_FILTER,
    OID_GEN_CURRENT_LOOKAHEAD,
    OID_GEN_DRIVER_VERSION,
    OID_GEN_MAXIMUM_TOTAL_SIZE,
    OID_GEN_MAC_OPTIONS,
    OID_GEN_MEDIA_CONNECT_STATUS,
    OID_GEN_VENDOR_DRIVER_VERSION,
    OID_GEN_PHYSICAL_MEDIUM,
    OID_GEN_LINK_STATE,
    OID_GEN_XMIT_OK,
    OID_GEN_RCV_OK,
    OID_GEN_XMIT_ERROR,
    OID_GEN_RCV_ERROR,
    OID_GEN_RCV_NO_BUFFER,
    OID_802_3_PERMANENT_ADDRESS,
    OID_802_3_CURRENT_ADDRESS,
    OID_802_3_MULTICAST_LIST,
    OID_802_3_MAXIMUM_LIST_SIZE
};

ULONG
BcmReadConfig(PBCM_HW Hw, ULONG Offset, ULONG Length)
{
    ULONG Value = 0;

    if (NdisMGetBusData((NDIS_HANDLE)Hw->Context, PCI_WHICHSPACE_CONFIG, Offset, &Value, Length) != Length)
        DbgPrint("BCM57XX: configuration read at 0x%02lx failed\n", Offset);
    return Value;
}

VOID
BcmWriteConfig(PBCM_HW Hw, ULONG Offset, ULONG Value, ULONG Length)
{
    if (NdisMSetBusData((NDIS_HANDLE)Hw->Context, PCI_WHICHSPACE_CONFIG, Offset, &Value, Length) != Length)
        DbgPrint("BCM57XX: configuration write at 0x%02lx failed\n", Offset);
}

VOID
BcmStall(ULONG Microseconds)
{
    NdisStallExecution(Microseconds);
}

VOID
BcmSleep(ULONG Milliseconds)
{
    NdisMSleep(Milliseconds * 1000);
}

static PVOID
BcmAllocateContiguous(
    _In_ SIZE_T Length,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _Out_ PNDIS_PHYSICAL_ADDRESS Physical)
{
    PHYSICAL_ADDRESS Low, High, Boundary;
    PVOID VirtualAddress;

    Low.QuadPart = 0;
    High.QuadPart = 0xFFFFFFFF;
    Boundary.QuadPart = 0;

    VirtualAddress = MmAllocateContiguousMemorySpecifyCache(Length, Low, High, Boundary, CacheType);
    Physical->QuadPart = VirtualAddress ? MmGetPhysicalAddress(VirtualAddress).QuadPart : 0;
    return VirtualAddress;
}

static VOID
BcmApplyFilter(
    _In_ PBCM_ADAPTER Adapter)
{
    if (!Adapter->Activated)
        return;

    BcmHwSetReceiveFilter(&Adapter->Hw,
                          (Adapter->PacketFilter & NDIS_PACKET_TYPE_PROMISCUOUS) != 0,
                          (Adapter->PacketFilter & (NDIS_PACKET_TYPE_MULTICAST | NDIS_PACKET_TYPE_ALL_MULTICAST)) != 0);
}

static VOID
BcmIndicateLinkState(
    _In_ PBCM_ADAPTER Adapter)
{
    NDIS_STATUS_INDICATION StatusIndication;
    NDIS_LINK_STATE LinkState;

    RtlZeroMemory(&LinkState, sizeof(LinkState));
    LinkState.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    LinkState.Header.Revision = NDIS_LINK_STATE_REVISION_1;
    LinkState.Header.Size = sizeof(NDIS_LINK_STATE);
    LinkState.MediaConnectState = Adapter->MediaConnectState;
    LinkState.MediaDuplexState = Adapter->MediaDuplexState;
    LinkState.XmitLinkSpeed = Adapter->LinkSpeed;
    LinkState.RcvLinkSpeed = Adapter->LinkSpeed;
    LinkState.PauseFunctions = NdisPauseFunctionsUnsupported;

    RtlZeroMemory(&StatusIndication, sizeof(StatusIndication));
    StatusIndication.Header.Type = NDIS_OBJECT_TYPE_STATUS_INDICATION;
    StatusIndication.Header.Revision = NDIS_STATUS_INDICATION_REVISION_1;
    StatusIndication.Header.Size = NDIS_SIZEOF_STATUS_INDICATION_REVISION_1;
    StatusIndication.SourceHandle = Adapter->MiniportHandle;
    StatusIndication.StatusCode = NDIS_STATUS_LINK_STATE;
    StatusIndication.StatusBuffer = &LinkState;
    StatusIndication.StatusBufferSize = sizeof(LinkState);

    NdisMIndicateStatusEx(Adapter->MiniportHandle, &StatusIndication);
}

static VOID
BcmUpdateLink(
    _In_ PBCM_ADAPTER Adapter)
{
    NDIS_MEDIA_CONNECT_STATE ConnectState;
    NDIS_MEDIA_DUPLEX_STATE DuplexState;
    ULONG64 LinkSpeed;

    BcmHwPollLink(&Adapter->Hw);
    ConnectState = Adapter->Hw.LinkUp ? MediaConnectStateConnected : MediaConnectStateDisconnected;
    DuplexState = !Adapter->Hw.LinkUp ? MediaDuplexStateUnknown :
                  (Adapter->Hw.FullDuplex ? MediaDuplexStateFull : MediaDuplexStateHalf);
    LinkSpeed = Adapter->Hw.LinkUp ? (ULONG64)Adapter->Hw.LinkMbps * 1000000ULL : NDIS_LINK_SPEED_UNKNOWN;

    if (ConnectState == Adapter->MediaConnectState && LinkSpeed == Adapter->LinkSpeed &&
        DuplexState == Adapter->MediaDuplexState)
    {
        return;
    }

    Adapter->MediaConnectState = ConnectState;
    Adapter->MediaDuplexState = DuplexState;
    Adapter->LinkSpeed = LinkSpeed;
    if (Adapter->Hw.LinkUp)
        DbgPrint("BCM57XX: link up, %lu Mbit/s %s duplex\n", Adapter->Hw.LinkMbps, Adapter->Hw.FullDuplex ? "full" : "half");
    else
        DbgPrint("BCM57XX: link down\n");
    BcmIndicateLinkState(Adapter);
}

static VOID
BcmPostReceive(
    _In_ PBCM_ADAPTER Adapter,
    _In_ ULONG Buffer)
{
    PBCM_RX_BD Descriptor = &Adapter->RxStd[Adapter->RxStdProduced % BCM_RX_STD_RING_SIZE];

    ASSERT(Buffer < BCM_RX_BUFFERS);
    Descriptor->AddressHigh = (ULONG)(Adapter->Rx[Buffer].Buffer.PhysicalAddress.QuadPart >> 32);
    Descriptor->AddressLow = (ULONG)Adapter->Rx[Buffer].Buffer.PhysicalAddress.QuadPart;
    Descriptor->IndexLength = BCM_RX_BUFFER_LENGTH;
    Descriptor->TypeFlags = BCM_RXBD_END;
    Descriptor->Opaque = BCM_RXBD_OPAQUE_STD | Buffer;
    Adapter->RxStdProduced++;
}

static ULONG
BcmReceiveProducer(
    _In_ PBCM_ADAPTER Adapter)
{
    return *(volatile USHORT *)&Adapter->Status->RxProducer % BCM_RX_RET_RING_SIZE;
}

static VOID
BcmProcessReceives(
    _In_ PBCM_ADAPTER Adapter,
    _In_ ULONG Budget)
{
    PNET_BUFFER_LIST Head = NULL;
    PNET_BUFFER_LIST Tail = NULL;
    ULONG Producer = BcmReceiveProducer(Adapter);
    ULONG Indicated = 0;
    ULONG Recycled = 0;
    ULONG Flags;
    ULONG i;

    KeMemoryBarrier();
    while (Recycled < min(Budget, BCM_RX_BUFFERS) && Adapter->RxReturnConsumed != Producer)
    {
        PBCM_RX_BD Descriptor = &Adapter->RxReturn[Adapter->RxReturnConsumed];
        ULONG Buffer = Descriptor->Opaque & 0xFFFF;
        ULONG Length = Descriptor->IndexLength & 0xFFFF;
        ULONG Error = Descriptor->ErrorVlan & BCM_RXBD_ERROR_MASK;
        PBCM_RX_SLOT Slot;
        PNET_BUFFER NetBuffer;

        Adapter->RxReturnConsumed = (Adapter->RxReturnConsumed + 1) % BCM_RX_RET_RING_SIZE;
        if (Buffer >= BCM_RX_BUFFERS)
        {
            DbgPrint("BCM57XX: bad receive descriptor, opaque 0x%08lx\n", Descriptor->Opaque);
            Adapter->RxErrors++;
            continue;
        }
        Adapter->RxRecycle[Recycled++] = (USHORT)Buffer;

        if (Error && Error != BCM_RXBD_ODD_NIBBLE)
        {
            Adapter->RxErrors++;
            continue;
        }
        if (Length < ETH_LENGTH_OF_ADDRESS * 2 + 2 + BCM_FCS_LENGTH || Length > BCM_RX_BUFFER_LENGTH)
        {
            Adapter->RxErrors++;
            continue;
        }
        if (Adapter->Paused || !Adapter->PacketFilter)
            continue;

        Slot = &Adapter->Rx[Buffer];
        NetBuffer = NET_BUFFER_LIST_FIRST_NB(Slot->NetBufferList);
        NET_BUFFER_CURRENT_MDL(NetBuffer) = Slot->Mdl;
        NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer) = 0;
        NET_BUFFER_DATA_OFFSET(NetBuffer) = 0;
        NET_BUFFER_DATA_LENGTH(NetBuffer) = Length - BCM_FCS_LENGTH;
        NET_BUFFER_LIST_STATUS(Slot->NetBufferList) = NDIS_STATUS_SUCCESS;
        NET_BUFFER_LIST_NEXT_NBL(Slot->NetBufferList) = NULL;
        Slot->NetBufferList->SourceHandle = Adapter->MiniportHandle;

        if (Tail)
            NET_BUFFER_LIST_NEXT_NBL(Tail) = Slot->NetBufferList;
        else
            Head = Slot->NetBufferList;
        Tail = Slot->NetBufferList;
        Indicated++;
        if (!Adapter->RxPackets++)
            DbgPrint("BCM57XX: first frame received\n");
    }

    BcmWrite(&Adapter->Hw, BCM_MBOX_RX_RET_CONS, Adapter->RxReturnConsumed);

    if (Head)
    {
        Flags = NDIS_RECEIVE_FLAGS_RESOURCES;
        if (KeGetCurrentIrql() == DISPATCH_LEVEL)
            Flags |= NDIS_RECEIVE_FLAGS_DISPATCH_LEVEL;
        NdisMIndicateReceiveNetBufferLists(Adapter->MiniportHandle, Head, NDIS_DEFAULT_PORT_NUMBER, Indicated, Flags);
    }

    if (Recycled)
    {
        for (i = 0; i < Recycled; i++)
            BcmPostReceive(Adapter, Adapter->RxRecycle[i]);
        KeMemoryBarrier();
        BcmWrite(&Adapter->Hw, BCM_MBOX_RX_STD_PROD, Adapter->RxStdProduced % BCM_RX_STD_RING_SIZE);
    }
}

static VOID
BcmCompleteTransmits(
    _In_ PBCM_ADAPTER Adapter)
{
    ULONG Consumer, Done;

    NdisAcquireSpinLock(&Adapter->TxLock);
    Consumer = *(volatile USHORT *)&Adapter->Status->TxConsumer;
    Done = (Consumer - Adapter->TxCompleted) % BCM_TX_RING_SIZE;
    if (Done <= Adapter->TxProduced - Adapter->TxCompleted)
    {
        if (Done && !Adapter->TxPackets)
            DbgPrint("BCM57XX: first frame transmitted\n");
        Adapter->TxCompleted += Done;
        Adapter->TxPackets += Done;
    }
    NdisReleaseSpinLock(&Adapter->TxLock);
}

static NDIS_STATUS
BcmCopyNetBuffer(
    _In_ PNET_BUFFER NetBuffer,
    _Out_writes_bytes_(DestinationLength) PUCHAR Destination,
    _In_ ULONG DestinationLength,
    _Out_ PULONG BytesCopied)
{
    PMDL Mdl = NET_BUFFER_CURRENT_MDL(NetBuffer);
    ULONG Offset = NET_BUFFER_CURRENT_MDL_OFFSET(NetBuffer);
    ULONG Remaining = NET_BUFFER_DATA_LENGTH(NetBuffer);
    ULONG Copied = 0;

    *BytesCopied = 0;
    if (Remaining > DestinationLength)
        return NDIS_STATUS_INVALID_LENGTH;

    while (Remaining)
    {
        PUCHAR Source;
        ULONG Chunk;

        if (!Mdl)
            return NDIS_STATUS_INVALID_PACKET;

        if (Offset >= MmGetMdlByteCount(Mdl))
        {
            Offset -= MmGetMdlByteCount(Mdl);
            Mdl = Mdl->Next;
            continue;
        }

        Source = MmGetSystemAddressForMdlSafe(Mdl, NormalPagePriority);
        if (!Source)
            return NDIS_STATUS_RESOURCES;

        Chunk = min(MmGetMdlByteCount(Mdl) - Offset, Remaining);
        RtlCopyMemory(Destination + Copied, Source + Offset, Chunk);
        Copied += Chunk;
        Remaining -= Chunk;
        Offset = 0;
        Mdl = Mdl->Next;
    }

    *BytesCopied = Copied;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS
BcmQueueNetBufferList(
    _In_ PBCM_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferList)
{
    NDIS_STATUS Status = NDIS_STATUS_SUCCESS;
    PNET_BUFFER NetBuffer;
    ULONG Count = 0;

    if (Adapter->Paused)
        return NDIS_STATUS_PAUSED;
    if (!Adapter->Activated || Adapter->MediaConnectState != MediaConnectStateConnected)
        return NDIS_STATUS_MEDIA_DISCONNECTED;

    for (NetBuffer = NET_BUFFER_LIST_FIRST_NB(NetBufferList); NetBuffer; NetBuffer = NET_BUFFER_NEXT_NB(NetBuffer))
    {
        if (NET_BUFFER_DATA_LENGTH(NetBuffer) < (ETH_LENGTH_OF_ADDRESS * 2 + 2) ||
            NET_BUFFER_DATA_LENGTH(NetBuffer) > BCM_FRAME_SIZE)
        {
            return NDIS_STATUS_INVALID_LENGTH;
        }
        Count++;
    }

    if (!Count)
        return NDIS_STATUS_INVALID_PACKET;

    NdisAcquireSpinLock(&Adapter->TxLock);
    if (Adapter->TxProduced - Adapter->TxCompleted + Count > BCM_TX_RING_SIZE - 1)
    {
        NdisReleaseSpinLock(&Adapter->TxLock);
        return NDIS_STATUS_RESOURCES;
    }

    for (NetBuffer = NET_BUFFER_LIST_FIRST_NB(NetBufferList);
         NetBuffer && Status == NDIS_STATUS_SUCCESS;
         NetBuffer = NET_BUFFER_NEXT_NB(NetBuffer))
    {
        ULONG Slot = Adapter->TxProduced % BCM_TX_RING_SIZE;
        PUCHAR Data = Adapter->Tx[Slot].VirtualAddress;
        ULONG Length;

        Status = BcmCopyNetBuffer(NetBuffer, Data, BCM_BUFFER_SIZE, &Length);
        if (Status == NDIS_STATUS_SUCCESS)
        {
            PBCM_TX_BD Descriptor = &Adapter->TxRing[Slot];

            if (Length < BCM_MIN_FRAME)
            {
                RtlZeroMemory(Data + Length, BCM_MIN_FRAME - Length);
                Length = BCM_MIN_FRAME;
            }
            Descriptor->AddressHigh = (ULONG)(Adapter->Tx[Slot].PhysicalAddress.QuadPart >> 32);
            Descriptor->AddressLow = (ULONG)Adapter->Tx[Slot].PhysicalAddress.QuadPart;
            Descriptor->LengthFlags = (Length << 16) | BCM_TXBD_END;
            Descriptor->Vlan = 0;
            Adapter->TxProduced++;
        }
    }

    KeMemoryBarrier();
    BcmWrite(&Adapter->Hw, BCM_MBOX_TX_PROD, Adapter->TxProduced % BCM_TX_RING_SIZE);
    NdisReleaseSpinLock(&Adapter->TxLock);
    return Status;
}

static NDIS_STATUS
BcmSetRegistrationAttributes(
    _In_ PBCM_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES Attributes;

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = sizeof(Attributes);
    Attributes.MiniportAdapterContext = Adapter;
    Attributes.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE |
                                NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER |
                                NDIS_MINIPORT_ATTRIBUTES_SURPRISE_REMOVE_OK;
    Attributes.CheckForHangTimeInSeconds = 2;
    Attributes.InterfaceType = NdisInterfacePci;

    return NdisMSetMiniportAttributes(Adapter->MiniportHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static NDIS_STATUS
BcmSetGeneralAttributes(
    _In_ PBCM_ADAPTER Adapter)
{
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES Attributes;

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    Attributes.MediaType = NdisMedium802_3;
    Attributes.PhysicalMediumType = NdisPhysicalMedium802_3;
    Attributes.MtuSize = BCM_MTU;
    Attributes.MaxXmitLinkSpeed = 1000000000ULL;
    Attributes.MaxRcvLinkSpeed = 1000000000ULL;
    Attributes.XmitLinkSpeed = Adapter->LinkSpeed;
    Attributes.RcvLinkSpeed = Adapter->LinkSpeed;
    Attributes.MediaConnectState = Adapter->MediaConnectState;
    Attributes.MediaDuplexState = Adapter->MediaDuplexState;
    Attributes.LookaheadSize = Adapter->Lookahead;
    Attributes.MacOptions = BCM_MAC_OPTIONS;
    Attributes.SupportedPacketFilters = BCM_SUPPORTED_FILTERS;
    Attributes.MaxMulticastListSize = BCM_MAX_MULTICAST;
    Attributes.MacAddressLength = ETH_LENGTH_OF_ADDRESS;
    RtlCopyMemory(Attributes.PermanentMacAddress, Adapter->Hw.MacAddress, ETH_LENGTH_OF_ADDRESS);
    RtlCopyMemory(Attributes.CurrentMacAddress, Adapter->Hw.MacAddress, ETH_LENGTH_OF_ADDRESS);
    Attributes.AccessType = NET_IF_ACCESS_BROADCAST;
    Attributes.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    Attributes.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    Attributes.IfType = IF_TYPE_ETHERNET_CSMACD;
    Attributes.IfConnectorPresent = TRUE;
    Attributes.SupportedPauseFunctions = NdisPauseFunctionsUnsupported;
    Attributes.SupportedOidList = (PNDIS_OID)BcmSupportedOids;
    Attributes.SupportedOidListLength = sizeof(BcmSupportedOids);
    Attributes.SupportedStatistics = NDIS_STATISTICS_XMIT_OK_SUPPORTED |
                                     NDIS_STATISTICS_RCV_OK_SUPPORTED |
                                     NDIS_STATISTICS_XMIT_ERROR_SUPPORTED |
                                     NDIS_STATISTICS_RCV_ERROR_SUPPORTED |
                                     NDIS_STATISTICS_RCV_NO_BUFFER_SUPPORTED;

    return NdisMSetMiniportAttributes(Adapter->MiniportHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static NDIS_STATUS
BcmMapResources(
    _In_ PBCM_ADAPTER Adapter,
    _In_opt_ PNDIS_RESOURCE_LIST ResourceList)
{
    ULONG i;

    if (!ResourceList)
        return NDIS_STATUS_RESOURCES;

    for (i = 0; i < ResourceList->Count; i++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &ResourceList->PartialDescriptors[i];

        if (Descriptor->Type != CmResourceTypeMemory || Descriptor->u.Memory.Length < BCM_REGISTER_LENGTH)
            continue;

        Adapter->RegisterLength = Descriptor->u.Memory.Length;
        return NdisMMapIoSpace((PVOID *)&Adapter->Hw.Registers,
                               Adapter->MiniportHandle,
                               Descriptor->u.Memory.Start,
                               Adapter->RegisterLength);
    }

    return NDIS_STATUS_RESOURCES;
}

static NDIS_STATUS
BcmAllocateBuffers(
    _In_ PVOID *Pages,
    _In_ ULONG PageCount,
    _Out_writes_(PageCount * (PAGE_SIZE / BCM_BUFFER_SIZE)) PBCM_BUFFER Buffers,
    _In_ SIZE_T BufferStride)
{
    ULONG Page;

    for (Page = 0; Page < PageCount; Page++)
    {
        NDIS_PHYSICAL_ADDRESS Physical;
        ULONG Part;

        Pages[Page] = BcmAllocateContiguous(PAGE_SIZE, MmCached, &Physical);
        if (!Pages[Page])
            return NDIS_STATUS_RESOURCES;

        for (Part = 0; Part < PAGE_SIZE / BCM_BUFFER_SIZE; Part++)
        {
            PBCM_BUFFER Buffer = (PBCM_BUFFER)((PUCHAR)Buffers + (Page * (PAGE_SIZE / BCM_BUFFER_SIZE) + Part) * BufferStride);

            Buffer->VirtualAddress = (PUCHAR)Pages[Page] + Part * BCM_BUFFER_SIZE;
            Buffer->PhysicalAddress.QuadPart = Physical.QuadPart + Part * BCM_BUFFER_SIZE;
        }
    }

    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS
BcmAllocateDatapath(
    _In_ PBCM_ADAPTER Adapter)
{
    NET_BUFFER_LIST_POOL_PARAMETERS PoolParameters;
    NDIS_STATUS Status;
    ULONG64 Base;
    ULONG i;

    Adapter->Dma = BcmAllocateContiguous(ROUND_TO_PAGES(BCM_DMA_LENGTH), MmNonCached, &Adapter->DmaPhysical);
    if (!Adapter->Dma)
        return NDIS_STATUS_RESOURCES;

    RtlZeroMemory(Adapter->Dma, ROUND_TO_PAGES(BCM_DMA_LENGTH));
    Adapter->TxRing = (PBCM_TX_BD)(Adapter->Dma + BCM_DMA_TX_RING);
    Adapter->RxStd = (PBCM_RX_BD)(Adapter->Dma + BCM_DMA_RX_STD);
    Adapter->RxReturn = (PBCM_RX_BD)(Adapter->Dma + BCM_DMA_RX_RETURN);
    Adapter->Status = (PBCM_STATUS_BLOCK)(Adapter->Dma + BCM_DMA_STATUS);
    Base = (ULONG64)Adapter->DmaPhysical.QuadPart;
    Adapter->Hw.TxRingPhysical = Base + BCM_DMA_TX_RING;
    Adapter->Hw.RxStdPhysical = Base + BCM_DMA_RX_STD;
    Adapter->Hw.RxReturnPhysical = Base + BCM_DMA_RX_RETURN;
    Adapter->Hw.StatusPhysical = Base + BCM_DMA_STATUS;

    Status = BcmAllocateBuffers(Adapter->TxPages, ARRAYSIZE(Adapter->TxPages), Adapter->Tx, sizeof(BCM_BUFFER));
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;

    Status = BcmAllocateBuffers(Adapter->RxPages, ARRAYSIZE(Adapter->RxPages), &Adapter->Rx[0].Buffer, sizeof(BCM_RX_SLOT));
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;

    RtlZeroMemory(&PoolParameters, sizeof(PoolParameters));
    PoolParameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    PoolParameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.Header.Size = sizeof(PoolParameters);
    PoolParameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    PoolParameters.fAllocateNetBuffer = TRUE;
    PoolParameters.PoolTag = BCM_TAG;
    Adapter->RxNblPool = NdisAllocateNetBufferListPool(Adapter->MiniportHandle, &PoolParameters);
    if (!Adapter->RxNblPool)
        return NDIS_STATUS_RESOURCES;

    for (i = 0; i < BCM_RX_BUFFERS; i++)
    {
        PBCM_RX_SLOT Slot = &Adapter->Rx[i];

        Slot->Mdl = IoAllocateMdl(Slot->Buffer.VirtualAddress, BCM_BUFFER_SIZE, FALSE, FALSE, NULL);
        if (!Slot->Mdl)
            return NDIS_STATUS_RESOURCES;
        MmBuildMdlForNonPagedPool(Slot->Mdl);

        Slot->NetBufferList = NdisAllocateNetBufferAndNetBufferList(Adapter->RxNblPool, 0, 0, Slot->Mdl, 0, 0);
        if (!Slot->NetBufferList)
            return NDIS_STATUS_RESOURCES;
    }

    return NDIS_STATUS_SUCCESS;
}

static VOID
BcmFreeDatapath(
    _In_ PBCM_ADAPTER Adapter)
{
    ULONG i;

    for (i = 0; i < BCM_RX_BUFFERS; i++)
    {
        if (Adapter->Rx[i].NetBufferList)
            NdisFreeNetBufferList(Adapter->Rx[i].NetBufferList);
        if (Adapter->Rx[i].Mdl)
            IoFreeMdl(Adapter->Rx[i].Mdl);
    }

    if (Adapter->RxNblPool)
        NdisFreeNetBufferListPool(Adapter->RxNblPool);

    for (i = 0; i < ARRAYSIZE(Adapter->TxPages); i++)
    {
        if (Adapter->TxPages[i])
            MmFreeContiguousMemorySpecifyCache(Adapter->TxPages[i], PAGE_SIZE, MmCached);
    }

    for (i = 0; i < ARRAYSIZE(Adapter->RxPages); i++)
    {
        if (Adapter->RxPages[i])
            MmFreeContiguousMemorySpecifyCache(Adapter->RxPages[i], PAGE_SIZE, MmCached);
    }

    if (Adapter->Dma)
        MmFreeContiguousMemorySpecifyCache(Adapter->Dma, ROUND_TO_PAGES(BCM_DMA_LENGTH), MmNonCached);
}

static BOOLEAN NTAPI
BcmInterrupt(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    PBCM_ADAPTER Adapter = (PBCM_ADAPTER)MiniportInterruptContext;
    ULONG Tag;

    *QueueDefaultInterruptDpc = FALSE;
    *TargetProcessors = 0;

    if (Adapter->Hw.Resetting)
        return FALSE;

    /* Outside operation the line is still silenced: a level interrupt nobody claims never ends */
    if (!Adapter->Activated)
    {
        if (BcmRead(&Adapter->Hw, BCM_CFG_PCISTATE) & BCM_PCISTATE_INT_NOT_ACTIVE)
            return FALSE;
        BcmWrite(&Adapter->Hw, BCM_MBOX_INTERRUPT, 1);
        (VOID)BcmRead(&Adapter->Hw, BCM_MBOX_INTERRUPT);
        return TRUE;
    }

    /* An unchanged tag means a neighbour on the line, or an interrupt that overtook its status block */
    Tag = *(volatile ULONG *)&Adapter->Status->Tag;
    if (Tag == Adapter->LastInterruptTag &&
        (BcmRead(&Adapter->Hw, BCM_CFG_PCISTATE) & BCM_PCISTATE_INT_NOT_ACTIVE))
    {
        return FALSE;
    }

    BcmWrite(&Adapter->Hw, BCM_MBOX_INTERRUPT, 1);
    (VOID)BcmRead(&Adapter->Hw, BCM_MBOX_INTERRUPT);
    Adapter->LastInterruptTag = *(volatile ULONG *)&Adapter->Status->Tag;
    *QueueDefaultInterruptDpc = TRUE;
    return TRUE;
}

static VOID NTAPI
BcmInterruptDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    PBCM_ADAPTER Adapter = (PBCM_ADAPTER)MiniportInterruptContext;
    PNDIS_RECEIVE_THROTTLE_PARAMETERS Throttle = (PNDIS_RECEIVE_THROTTLE_PARAMETERS)ReceiveThrottleParameters;
    ULONG Budget = BCM_RX_BUFFERS;
    BOOLEAN More;
    ULONG Tag;

    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(NdisReserved2);

    if (Throttle)
    {
        Throttle->MoreNblsPending = FALSE;
        Budget = min(Budget, Throttle->MaxNblsToIndicate);
    }
    if (!Adapter->Activated)
        return;
    /* A shared line can queue a second DPC; the running one re-arms the chip for both */
    if (InterlockedCompareExchange(&Adapter->DpcActive, 1, 0) != 0)
        return;
    if (InterlockedIncrement(&Adapter->Interrupts) == 1)
        DbgPrint("BCM57XX: first interrupt\n");

    /* The tag is read before the rings: anything newer makes the chip interrupt again */
    Tag = *(volatile ULONG *)&Adapter->Status->Tag;
    KeMemoryBarrier();
    BcmCompleteTransmits(Adapter);

    BcmProcessReceives(Adapter, Budget);
    More = Throttle && Throttle->MaxNblsToIndicate != NDIS_INDICATE_ALL_NBLS &&
           Adapter->RxReturnConsumed != BcmReceiveProducer(Adapter);
    InterlockedExchange(&Adapter->DpcActive, 0);

    if (More)
    {
        Throttle->MoreNblsPending = TRUE;
        return;
    }

    if (Adapter->Activated)
        BcmWrite(&Adapter->Hw, BCM_MBOX_INTERRUPT, Tag << 24);
}

static NDIS_STATUS
BcmRegisterInterrupt(
    _In_ PBCM_ADAPTER Adapter)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Characteristics;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Characteristics.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Characteristics.InterruptHandler = BcmInterrupt;
    Characteristics.InterruptDpcHandler = BcmInterruptDpc;
    Characteristics.InterruptType = NDIS_CONNECT_LINE_BASED;
    Characteristics.MsiSupported = FALSE;

    return NdisMRegisterInterruptEx(Adapter->MiniportHandle, Adapter, &Characteristics, &Adapter->InterruptHandle);
}

static VOID
BcmRelease(
    _In_ PBCM_ADAPTER Adapter)
{
    Adapter->Activated = FALSE;
    if (Adapter->Hw.Registers && Adapter->Hw.PcieCapability)
        BcmHwStop(&Adapter->Hw);

    if (Adapter->InterruptHandle)
        NdisMDeregisterInterruptEx(Adapter->InterruptHandle);

    BcmFreeDatapath(Adapter);

    if (Adapter->Hw.Registers)
        NdisMUnmapIoSpace(Adapter->MiniportHandle, Adapter->Hw.Registers, Adapter->RegisterLength);

    NdisFreeSpinLock(&Adapter->TxLock);
    ExFreePoolWithTag(Adapter, BCM_TAG);
}

static NDIS_STATUS
BcmCopyQuery(
    _Inout_ PNDIS_OID_REQUEST OidRequest,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ ULONG Length)
{
    OidRequest->DATA.QUERY_INFORMATION.BytesWritten = 0;
    OidRequest->DATA.QUERY_INFORMATION.BytesNeeded = 0;

    if (OidRequest->DATA.QUERY_INFORMATION.InformationBufferLength < Length)
    {
        OidRequest->DATA.QUERY_INFORMATION.BytesNeeded = Length;
        return NDIS_STATUS_BUFFER_TOO_SHORT;
    }

    RtlCopyMemory(OidRequest->DATA.QUERY_INFORMATION.InformationBuffer, Source, Length);
    OidRequest->DATA.QUERY_INFORMATION.BytesWritten = Length;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS
BcmQueryInformation(
    _In_ PBCM_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    union
    {
        ULONG Ulong;
        USHORT Ushort;
        ULONG64 Ulong64;
        NDIS_MEDIUM Medium;
        NDIS_HARDWARE_STATUS HardwareStatus;
        NDIS_MEDIA_STATE MediaState;
        NDIS_PHYSICAL_MEDIUM PhysicalMedium;
        NDIS_LINK_STATE LinkState;
    } Data;

    RtlZeroMemory(&Data, sizeof(Data));

    switch (OidRequest->DATA.QUERY_INFORMATION.Oid)
    {
        case OID_GEN_SUPPORTED_LIST:
            return BcmCopyQuery(OidRequest, BcmSupportedOids, sizeof(BcmSupportedOids));

        case OID_GEN_HARDWARE_STATUS:
            Data.HardwareStatus = NdisHardwareStatusReady;
            return BcmCopyQuery(OidRequest, &Data.HardwareStatus, sizeof(Data.HardwareStatus));

        case OID_GEN_MEDIA_SUPPORTED:
        case OID_GEN_MEDIA_IN_USE:
            Data.Medium = NdisMedium802_3;
            return BcmCopyQuery(OidRequest, &Data.Medium, sizeof(Data.Medium));

        case OID_GEN_PHYSICAL_MEDIUM:
            Data.PhysicalMedium = NdisPhysicalMedium802_3;
            return BcmCopyQuery(OidRequest, &Data.PhysicalMedium, sizeof(Data.PhysicalMedium));

        case OID_GEN_MAXIMUM_LOOKAHEAD:
        case OID_GEN_MAXIMUM_FRAME_SIZE:
            Data.Ulong = BCM_MTU;
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_CURRENT_LOOKAHEAD:
            Data.Ulong = Adapter->Lookahead;
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_MAXIMUM_TOTAL_SIZE:
        case OID_GEN_TRANSMIT_BLOCK_SIZE:
        case OID_GEN_RECEIVE_BLOCK_SIZE:
            Data.Ulong = BCM_FRAME_SIZE;
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_LINK_SPEED:
            Data.Ulong = (Adapter->LinkSpeed == NDIS_LINK_SPEED_UNKNOWN) ? 0 : (ULONG)(Adapter->LinkSpeed / 100);
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_VENDOR_ID:
            Data.Ulong = ((ULONG)Adapter->Hw.MacAddress[0] << 16) |
                         ((ULONG)Adapter->Hw.MacAddress[1] << 8) |
                         Adapter->Hw.MacAddress[2];
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_VENDOR_DESCRIPTION:
        {
            static const CHAR Description[] = "Broadcom NetLink BCM5784M Gigabit Ethernet";
            return BcmCopyQuery(OidRequest, Description, sizeof(Description));
        }

        case OID_GEN_DRIVER_VERSION:
        case OID_GEN_VENDOR_DRIVER_VERSION:
            Data.Ushort = BCM_DRIVER_VERSION;
            return BcmCopyQuery(OidRequest, &Data.Ushort, sizeof(Data.Ushort));

        case OID_GEN_CURRENT_PACKET_FILTER:
            Data.Ulong = Adapter->PacketFilter;
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_MAC_OPTIONS:
            Data.Ulong = BCM_MAC_OPTIONS;
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));

        case OID_GEN_MEDIA_CONNECT_STATUS:
            Data.MediaState = (Adapter->MediaConnectState == MediaConnectStateConnected) ?
                              NdisMediaStateConnected : NdisMediaStateDisconnected;
            return BcmCopyQuery(OidRequest, &Data.MediaState, sizeof(Data.MediaState));

        case OID_GEN_LINK_STATE:
            Data.LinkState.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
            Data.LinkState.Header.Revision = NDIS_LINK_STATE_REVISION_1;
            Data.LinkState.Header.Size = sizeof(NDIS_LINK_STATE);
            Data.LinkState.MediaConnectState = Adapter->MediaConnectState;
            Data.LinkState.MediaDuplexState = Adapter->MediaDuplexState;
            Data.LinkState.XmitLinkSpeed = Adapter->LinkSpeed;
            Data.LinkState.RcvLinkSpeed = Adapter->LinkSpeed;
            Data.LinkState.PauseFunctions = NdisPauseFunctionsUnsupported;
            return BcmCopyQuery(OidRequest, &Data.LinkState, sizeof(Data.LinkState));

        case OID_GEN_XMIT_OK:
            Data.Ulong64 = Adapter->TxPackets;
            return BcmCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));

        case OID_GEN_RCV_OK:
            Data.Ulong64 = Adapter->RxPackets;
            return BcmCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));

        case OID_GEN_XMIT_ERROR:
            Data.Ulong64 = Adapter->TxErrors;
            return BcmCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));

        case OID_GEN_RCV_ERROR:
            Data.Ulong64 = Adapter->RxErrors;
            return BcmCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));

        case OID_GEN_RCV_NO_BUFFER:
            Data.Ulong64 = Adapter->RxNoBuffer;
            return BcmCopyQuery(OidRequest, &Data.Ulong64, sizeof(Data.Ulong64));

        case OID_802_3_PERMANENT_ADDRESS:
            return BcmCopyQuery(OidRequest, Adapter->Hw.MacAddress, ETH_LENGTH_OF_ADDRESS);

        case OID_802_3_CURRENT_ADDRESS:
            return BcmCopyQuery(OidRequest, Adapter->Hw.MacAddress, ETH_LENGTH_OF_ADDRESS);

        case OID_802_3_MULTICAST_LIST:
            return BcmCopyQuery(OidRequest, Adapter->MulticastList, Adapter->MulticastCount * ETH_LENGTH_OF_ADDRESS);

        case OID_802_3_MAXIMUM_LIST_SIZE:
            Data.Ulong = BCM_MAX_MULTICAST;
            return BcmCopyQuery(OidRequest, &Data.Ulong, sizeof(Data.Ulong));
    }

    return NDIS_STATUS_NOT_SUPPORTED;
}

static NDIS_STATUS
BcmSetInformation(
    _In_ PBCM_ADAPTER Adapter,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    PVOID Buffer = OidRequest->DATA.SET_INFORMATION.InformationBuffer;
    ULONG Length = OidRequest->DATA.SET_INFORMATION.InformationBufferLength;

    OidRequest->DATA.SET_INFORMATION.BytesRead = 0;
    OidRequest->DATA.SET_INFORMATION.BytesNeeded = 0;

    switch (OidRequest->DATA.SET_INFORMATION.Oid)
    {
        case OID_GEN_CURRENT_PACKET_FILTER:
            if (Length < sizeof(ULONG))
            {
                OidRequest->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            if (*(PULONG)Buffer & ~BCM_SUPPORTED_FILTERS)
                return NDIS_STATUS_NOT_SUPPORTED;
            Adapter->PacketFilter = *(PULONG)Buffer;
            BcmApplyFilter(Adapter);
            OidRequest->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;

        case OID_GEN_CURRENT_LOOKAHEAD:
            if (Length < sizeof(ULONG))
            {
                OidRequest->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                return NDIS_STATUS_INVALID_LENGTH;
            }
            Adapter->Lookahead = min(*(PULONG)Buffer, BCM_MTU);
            OidRequest->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
            return NDIS_STATUS_SUCCESS;

        case OID_802_3_MULTICAST_LIST:
            if ((Length % ETH_LENGTH_OF_ADDRESS) != 0)
                return NDIS_STATUS_INVALID_LENGTH;
            if (Length > sizeof(Adapter->MulticastList))
                return NDIS_STATUS_MULTICAST_FULL;
            RtlCopyMemory(Adapter->MulticastList, Buffer, Length);
            Adapter->MulticastCount = Length / ETH_LENGTH_OF_ADDRESS;
            OidRequest->DATA.SET_INFORMATION.BytesRead = Length;
            return NDIS_STATUS_SUCCESS;
    }

    return NDIS_STATUS_NOT_SUPPORTED;
}

static NDIS_STATUS
BcmProbe(
    _In_ PBCM_ADAPTER Adapter)
{
    PUCHAR Mac = Adapter->Hw.MacAddress;

    if (!BcmHwIdentify(&Adapter->Hw))
        return NDIS_STATUS_NOT_SUPPORTED;
    if (!BcmHwReset(&Adapter->Hw))
        return NDIS_STATUS_HARD_ERRORS;
    if (!BcmHwReadMacAddress(&Adapter->Hw))
    {
        DbgPrint("BCM57XX: no valid MAC address\n");
        return NDIS_STATUS_HARD_ERRORS;
    }

    DbgPrint("BCM57XX: MAC address %02x-%02x-%02x-%02x-%02x-%02x\n", Mac[0], Mac[1], Mac[2], Mac[3], Mac[4], Mac[5]);
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS
BcmActivate(
    _In_ PBCM_ADAPTER Adapter)
{
    ULONG i;

    if (!BcmHwStart(&Adapter->Hw))
        return NDIS_STATUS_HARD_ERRORS;

    for (i = 0; i < BCM_RX_BUFFERS; i++)
        BcmPostReceive(Adapter, i);
    KeMemoryBarrier();
    BcmWrite(&Adapter->Hw, BCM_MBOX_RX_STD_PROD, Adapter->RxStdProduced % BCM_RX_STD_RING_SIZE);

    Adapter->Activated = TRUE;
    BcmApplyFilter(Adapter);
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS NTAPI
BcmInitializeEx(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    PBCM_ADAPTER Adapter;
    NDIS_STATUS Status;
    PCSTR Step = "attributes";

    UNREFERENCED_PARAMETER(MiniportDriverContext);

    Adapter = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Adapter), BCM_TAG);
    if (!Adapter)
        return NDIS_STATUS_RESOURCES;

    RtlZeroMemory(Adapter, sizeof(*Adapter));
    Adapter->MiniportHandle = MiniportAdapterHandle;
    Adapter->Hw.Context = MiniportAdapterHandle;
    Adapter->Paused = TRUE;
    Adapter->Lookahead = BCM_MTU;
    Adapter->MediaConnectState = MediaConnectStateDisconnected;
    Adapter->MediaDuplexState = MediaDuplexStateUnknown;
    Adapter->LinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    NdisAllocateSpinLock(&Adapter->TxLock);

    Status = BcmSetRegistrationAttributes(Adapter);
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Step = "register mapping";
        Status = BcmMapResources(Adapter, (PNDIS_RESOURCE_LIST)MiniportInitParameters->AllocatedResources);
    }
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Step = "chip probe";
        Status = BcmProbe(Adapter);
    }
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Step = "memory";
        Status = BcmAllocateDatapath(Adapter);
    }
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Step = "interrupt";
        Status = BcmRegisterInterrupt(Adapter);
    }
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Step = "chip start";
        Status = BcmActivate(Adapter);
    }
    if (Status == NDIS_STATUS_SUCCESS)
    {
        Step = "general attributes";
        Status = BcmSetGeneralAttributes(Adapter);
    }

    if (Status != NDIS_STATUS_SUCCESS)
    {
        DbgPrint("BCM57XX: initialization failed at %s, 0x%08lx\n", Step, Status);
        BcmRelease(Adapter);
        return Status;
    }

    BcmHwEnableInterrupts(&Adapter->Hw, 0);
    DbgPrint("BCM57XX: ready, waiting for link\n");
    return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI
BcmHaltEx(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    UNREFERENCED_PARAMETER(HaltAction);
    BcmRelease((PBCM_ADAPTER)MiniportAdapterContext);
}

static NDIS_STATUS NTAPI
BcmPause(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    UNREFERENCED_PARAMETER(PauseParameters);
    ((PBCM_ADAPTER)MiniportAdapterContext)->Paused = TRUE;
    KeFlushQueuedDpcs();
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS NTAPI
BcmRestart(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    UNREFERENCED_PARAMETER(RestartParameters);
    ((PBCM_ADAPTER)MiniportAdapterContext)->Paused = FALSE;
    return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI
BcmSendNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PBCM_ADAPTER Adapter = (PBCM_ADAPTER)MiniportAdapterContext;
    PNET_BUFFER_LIST NetBufferList = NetBufferLists;
    PNET_BUFFER_LIST Head = NULL;
    PNET_BUFFER_LIST Tail = NULL;
    ULONG CompleteFlags = 0;

    UNREFERENCED_PARAMETER(PortNumber);

    if (NDIS_TEST_SEND_AT_DISPATCH_LEVEL(SendFlags))
        CompleteFlags |= NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL;

    BcmCompleteTransmits(Adapter);

    while (NetBufferList)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(NetBufferList);
        NDIS_STATUS Status;

        NET_BUFFER_LIST_NEXT_NBL(NetBufferList) = NULL;
        Status = BcmQueueNetBufferList(Adapter, NetBufferList);
        NET_BUFFER_LIST_STATUS(NetBufferList) = Status;
        if (Status != NDIS_STATUS_SUCCESS)
            Adapter->TxErrors++;

        if (Tail)
            NET_BUFFER_LIST_NEXT_NBL(Tail) = NetBufferList;
        else
            Head = NetBufferList;
        Tail = NetBufferList;
        NetBufferList = Next;
    }

    if (Head)
        NdisMSendNetBufferListsComplete(Adapter->MiniportHandle, Head, CompleteFlags);
}

static VOID NTAPI
BcmReturnNetBufferLists(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetBufferLists);
    UNREFERENCED_PARAMETER(ReturnFlags);
}

static VOID NTAPI
BcmCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(CancelId);
}

static VOID
BcmReportStall(
    _In_ PBCM_ADAPTER Adapter)
{
    PBCM_HW Hw = &Adapter->Hw;

    DbgPrint("BCM57XX: transmit stalled, produced %lu completed %lu interrupts %ld tag %lu\n",
             Adapter->TxProduced, Adapter->TxCompleted, Adapter->Interrupts, Adapter->Status->Tag);
    DbgPrint("BCM57XX: MAC mode %08lx status %08lx tx %08lx rx %08lx\n",
             BcmRead(Hw, BCM_MAC_MODE), BcmRead(Hw, BCM_MAC_STATUS),
             BcmRead(Hw, BCM_MAC_TX_MODE), BcmRead(Hw, BCM_MAC_RX_MODE));
    DbgPrint("BCM57XX: read DMA %08lx/%08lx write DMA %08lx/%08lx host coalescing %08lx PCI state %08lx\n",
             BcmRead(Hw, BCM_RDMAC_MODE), BcmRead(Hw, BCM_RDMAC_STATUS),
             BcmRead(Hw, BCM_WDMAC_MODE), BcmRead(Hw, BCM_WDMAC_STATUS),
             BcmRead(Hw, BCM_HOSTCC_MODE), BcmRead(Hw, BCM_CFG_PCISTATE));
}

static BOOLEAN NTAPI
BcmCheckForHang(
    _In_ NDIS_HANDLE MiniportAdapterContext)
{
    PBCM_ADAPTER Adapter = (PBCM_ADAPTER)MiniportAdapterContext;

    if (!Adapter->Activated)
        return FALSE;

    BcmUpdateLink(Adapter);
    BcmCompleteTransmits(Adapter);

    if (Adapter->TxProduced != Adapter->TxCompleted && Adapter->TxCompleted == Adapter->TxCompletedAtCheck)
    {
        if (++Adapter->TxStalledChecks == 3)
            BcmReportStall(Adapter);
    }
    else
    {
        Adapter->TxStalledChecks = 0;
    }
    Adapter->TxCompletedAtCheck = Adapter->TxCompleted;

    if (!Adapter->ReportedNoInterrupt && !Adapter->Interrupts && Adapter->Status->Tag &&
        !(BcmRead(&Adapter->Hw, BCM_CFG_PCISTATE) & BCM_PCISTATE_INT_NOT_ACTIVE))
    {
        Adapter->ReportedNoInterrupt = TRUE;
        DbgPrint("BCM57XX: the chip is interrupting but nothing arrives, check interrupt routing\n");
    }

    /* TODO: reset the chip on a stall instead of only reporting it */
    return FALSE;
}

static NDIS_STATUS NTAPI
BcmReset(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _Out_ PBOOLEAN AddressingReset)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    *AddressingReset = FALSE;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS NTAPI
BcmOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _Inout_ PNDIS_OID_REQUEST OidRequest)
{
    PBCM_ADAPTER Adapter = (PBCM_ADAPTER)MiniportAdapterContext;

    switch (OidRequest->RequestType)
    {
        case NdisRequestQueryInformation:
        case NdisRequestQueryStatistics:
            return BcmQueryInformation(Adapter, OidRequest);

        case NdisRequestSetInformation:
            return BcmSetInformation(Adapter, OidRequest);

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static VOID NTAPI
BcmCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(RequestId);
}

static VOID NTAPI
BcmDevicePnPEventNotify(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ struct _NET_DEVICE_PNP_EVENT *NetDevicePnPEvent)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetDevicePnPEvent);
}

static VOID NTAPI
BcmShutdown(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    PBCM_ADAPTER Adapter = (PBCM_ADAPTER)MiniportAdapterContext;

    UNREFERENCED_PARAMETER(ShutdownAction);

    if (Adapter->Activated)
    {
        Adapter->Activated = FALSE;
        BcmHwQuiet(&Adapter->Hw);
    }
}

static VOID NTAPI
BcmUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (BcmDriverHandle)
    {
        NdisMDeregisterMiniportDriver(BcmDriverHandle);
        BcmDriverHandle = NULL;
    }
}

NTSTATUS NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS Characteristics;

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_2;
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 30;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.MinorDriverVersion = 0;
    Characteristics.InitializeHandlerEx = BcmInitializeEx;
    Characteristics.HaltHandlerEx = BcmHaltEx;
    Characteristics.UnloadHandler = BcmUnload;
    Characteristics.PauseHandler = BcmPause;
    Characteristics.RestartHandler = BcmRestart;
    Characteristics.OidRequestHandler = BcmOidRequest;
    Characteristics.SendNetBufferListsHandler = BcmSendNetBufferLists;
    Characteristics.ReturnNetBufferListsHandler = BcmReturnNetBufferLists;
    Characteristics.CancelSendHandler = BcmCancelSend;
    Characteristics.CheckForHangHandlerEx = BcmCheckForHang;
    Characteristics.ResetHandlerEx = BcmReset;
    Characteristics.DevicePnPEventNotifyHandler = BcmDevicePnPEventNotify;
    Characteristics.ShutdownHandlerEx = BcmShutdown;
    Characteristics.CancelOidRequestHandler = BcmCancelOidRequest;

    return NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Characteristics, &BcmDriverHandle);
}
