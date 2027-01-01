/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The NDIS packets of the TCP/IP tests come from the counted pool of the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostrt.h>

NDIS_HANDLE GlobalPacketPool = (NDIS_HANDLE)1, GlobalBufferPool = (NDIS_HANDLE)2;

/* A packet of the driver ends in its PACKET_CONTEXT */
VOID NTAPI NdisAllocatePacket(PNDIS_STATUS Status, PNDIS_PACKET *Packet, NDIS_HANDLE Pool)
{
    HOST_CHECK(Pool == GlobalPacketPool);
    *Packet = ExAllocatePoolWithTag(NonPagedPool, sizeof(NDIS_PACKET) + sizeof(PACKET_CONTEXT), 'tseT');
    if (*Packet)
        RtlZeroMemory(&(*Packet)->Private, sizeof((*Packet)->Private));
    *Status = *Packet ? NDIS_STATUS_SUCCESS : NDIS_STATUS_RESOURCES;
}

VOID NTAPI NdisFreePacket(PNDIS_PACKET Packet) { ExFreePoolWithTag(Packet, 'tseT'); }

VOID NTAPI NdisAllocateBuffer(PNDIS_STATUS Status, PNDIS_BUFFER *Buffer, NDIS_HANDLE Pool, PVOID Data, UINT Length)
{
    HOST_CHECK(Pool == GlobalBufferPool);
    *Buffer = IoAllocateMdl(Data, Length, FALSE, FALSE, NULL);
    if (*Buffer)
        MmBuildMdlForNonPagedPool(*Buffer);
    *Status = *Buffer ? NDIS_STATUS_SUCCESS : NDIS_STATUS_RESOURCES;
}

VOID NTAPI NdisUnchainBufferAtFront(PNDIS_PACKET Packet, PNDIS_BUFFER *Buffer)
{
    *Buffer = Packet->Private.Head;
    if (!*Buffer)
        return;
    Packet->Private.Head = (*Buffer)->Next;
    if (!Packet->Private.Head)
        Packet->Private.Tail = NULL;
    (*Buffer)->Next = NULL;
    Packet->Private.ValidCounts = FALSE;
}

ULONG NTAPI NDIS_BUFFER_TO_SPAN_PAGES(PNDIS_BUFFER Buffer)
{
    return ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Buffer), MmGetMdlByteCount(Buffer));
}

static inline UINT FrameSize(PNDIS_PACKET Packet)
{
    UINT Size;

    NdisQueryPacketLength(Packet, &Size);
    return Size;
}

static inline PUCHAR FrameData(PNDIS_PACKET Packet)
{
    PCHAR Data;
    UINT Size;

    GetDataPtr(Packet, 0, &Data, &Size);
    return (PUCHAR)Data;
}
