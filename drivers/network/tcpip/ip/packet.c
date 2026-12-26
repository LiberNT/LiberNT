/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packet storage and bounded transfers across NDIS buffer chains
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>

#define PACKET_DATA_LOOKASIDE_SIZE 2048

/* Keeps the data that follows 16-byte aligned, as a pool block is. */
typedef struct _PACKET_DATA_HEADER
{
    ULONG FromLookaside;
    ULONG Reserved[3];
} PACKET_DATA_HEADER, *PPACKET_DATA_HEADER;

C_ASSERT(sizeof(PACKET_DATA_HEADER) == 16);

static NPAGED_LOOKASIDE_LIST PacketDataLookaside;
static volatile LONG PacketDataReady;

VOID PacketDataInitialize(VOID)
{
    ASSERT(!PacketDataReady);
    ExInitializeNPagedLookasideList(&PacketDataLookaside, NULL, NULL, 0,
                                    sizeof(PACKET_DATA_HEADER) + PACKET_DATA_LOOKASIDE_SIZE,
                                    PACKET_BUFFER_TAG, 0);
    InterlockedExchange(&PacketDataReady, 1);
}

VOID PacketDataShutdown(VOID)
{
    if (InterlockedExchange(&PacketDataReady, 0) != 0)
        ExDeleteNPagedLookasideList(&PacketDataLookaside);
}

static PCHAR AllocatePacketData(UINT Len)
{
    PPACKET_DATA_HEADER Header;
    BOOLEAN FromLookaside;

    FromLookaside = Len <= PACKET_DATA_LOOKASIDE_SIZE && ReadAcquire(&PacketDataReady);
    if (FromLookaside)
        Header = ExAllocateFromNPagedLookasideList(&PacketDataLookaside);
    else if (Len <= MAXULONG - sizeof(*Header))
        Header = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Header) + Len, PACKET_BUFFER_TAG);
    else
        Header = NULL;
    if (!Header)
        return NULL;

    Header->FromLookaside = FromLookaside;
    return (PCHAR)(Header + 1);
}

static VOID FreePacketData(PVOID Data)
{
    PPACKET_DATA_HEADER Header = (PPACKET_DATA_HEADER)Data - 1;

    ASSERT(Header->FromLookaside <= 1);
    if (Header->FromLookaside && ReadAcquire(&PacketDataReady))
        ExFreeToNPagedLookasideList(&PacketDataLookaside, Header);
    else
        ExFreePoolWithTag(Header, PACKET_BUFFER_TAG);
}

NTSTATUS
MapTransferBuffer(PNDIS_BUFFER Buffer, UINT Length, PCHAR *Data)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Data);
    *Data = NULL;
    if (!Length)
        return STATUS_SUCCESS;
    if (!Buffer || Length > MmGetMdlByteCount(Buffer))
        return STATUS_INVALID_BUFFER_SIZE;
    *Data = MmGetSystemAddressForMdlSafe(Buffer, NormalPagePriority);
    return *Data ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

typedef struct _PACKET_CURSOR
{
    PNDIS_BUFFER Mdl;
    UINT Offset;
} PACKET_CURSOR;

static PCHAR
MapSpan(PACKET_CURSOR *Cursor, PUINT Available)
{
    PVOID Address;
    UINT Length;

    *Available = 0;
    while (Cursor->Mdl)
    {
        Length = MmGetMdlByteCount(Cursor->Mdl);
        if (Cursor->Offset < Length)
        {
            Address = MmGetSystemAddressForMdlSafe(Cursor->Mdl, NormalPagePriority);
            if (!Address)
                return NULL;
            *Available = Length - Cursor->Offset;
            return (PCHAR)Address + Cursor->Offset;
        }
        Cursor->Offset -= Length;
        Cursor->Mdl = Cursor->Mdl->Next;
    }
    return NULL;
}

static UINT
MoveData(PACKET_CURSOR *Target, PACKET_CURSOR *Source, PCHAR Linear, UINT Length)
{
    UINT Done = 0;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Target || Source);
    ASSERT(Linear || !Length || (Target && Source));
    while (Done < Length)
    {
        UINT Input = Length - Done, Output = Input;
        PCHAR From = Source ? MapSpan(Source, &Input) : Linear + Done;
        PCHAR To = Target ? MapSpan(Target, &Output) : Linear + Done;
        UINT Chunk = min(Length - Done, min(Input, Output));

        if (!Chunk)
            break;
        ASSERT(From);
        ASSERT(To);
        RtlCopyMemory(To, From, Chunk);
        if (Source)
            Source->Offset += Chunk;
        if (Target)
            Target->Offset += Chunk;
        Done += Chunk;
    }
    return Done;
}

UINT
CopyBufferToBufferChain(PNDIS_BUFFER Destination, UINT Offset, PCHAR Source, UINT Length)
{
    PACKET_CURSOR Target = {Destination, Offset};

    return MoveData(&Target, NULL, Source, Length);
}

UINT
CopyBufferChainToBuffer(PCHAR Destination, PNDIS_BUFFER Source, UINT Offset, UINT Length)
{
    PACKET_CURSOR Input = {Source, Offset};

    return MoveData(NULL, &Input, Destination, Length);
}

UINT
CopyPacketToBuffer(PCHAR Destination, PNDIS_PACKET Packet, UINT Offset, UINT Length)
{
    PNDIS_BUFFER First;

    NdisQueryPacket(Packet, NULL, NULL, &First, NULL);
    return CopyBufferChainToBuffer(Destination, First, Offset, Length);
}

UINT
CopyPacketToBufferChain(PNDIS_BUFFER Destination, UINT Offset, PNDIS_PACKET Packet, UINT Start, UINT Length)
{
    PACKET_CURSOR Target = {Destination, Offset};
    PACKET_CURSOR Input = {NULL, Start};

    NdisQueryPacket(Packet, NULL, NULL, &Input.Mdl, NULL);
    return MoveData(&Target, &Input, NULL, Length);
}

VOID
GetDataPtr(PNDIS_PACKET Packet, UINT Offset, PCHAR *Data, PUINT Size)
{
    PACKET_CURSOR Input = {NULL, Offset};

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    NdisQueryPacket(Packet, NULL, NULL, &Input.Mdl, NULL);
    *Data = MapSpan(&Input, Size);
}

NDIS_STATUS
AllocatePacketWithBuffer(PNDIS_PACKET *Result, PCHAR Source, UINT Length)
{
    PNDIS_PACKET Frame;
    PNDIS_BUFFER Mdl;
    NDIS_STATUS Status;
    PCHAR Data;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Result);
    *Result = NULL;
    if (!Length)
        return NDIS_STATUS_INVALID_LENGTH;
    Data = AllocatePacketData(Length);
    if (!Data)
        return NDIS_STATUS_RESOURCES;
    NdisAllocatePacket(&Status, &Frame, GlobalPacketPool);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        FreePacketData(Data);
        return Status;
    }
    NdisAllocateBuffer(&Status, &Mdl, GlobalBufferPool, Data, Length);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        NdisFreePacket(Frame);
        FreePacketData(Data);
        return Status;
    }
    RtlZeroMemory(PC(Frame), sizeof(*PC(Frame)));
    if (Source)
        RtlCopyMemory(Data, Source, Length);
    NdisChainBufferAtFront(Frame, Mdl);
    *Result = Frame;
    return NDIS_STATUS_SUCCESS;
}

VOID
FreeNdisPacket(PNDIS_PACKET Frame)
{
    PNDIS_BUFFER Mdl;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Frame);
    for (;;)
    {
        PVOID Data;

        NdisUnchainBufferAtFront(Frame, &Mdl);
        if (!Mdl)
            break;
        Data = MmGetMdlVirtualAddress(Mdl);
        ASSERT(Data);
        NdisFreeBuffer(Mdl);
        FreePacketData(Data);
    }
    NdisFreePacket(Frame);
}
