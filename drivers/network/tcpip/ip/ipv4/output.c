/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 transmission, path MTU enforcement and fragmentation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <icmp.h>

static VOID
Complete(PVOID Context, PNDIS_PACKET Packet, NDIS_STATUS Status)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Status);
    FreeNdisPacket(Packet);
}

static NTSTATUS
Submit(PNEIGHBOR_CACHE_ENTRY Neighbor, PNDIS_PACKET Frame, PIPv4_HEADER Header, UINT Size, PIP_PACKET Packet)
{
    Header->TotalLength = WH2N((USHORT)Size);
    Header->Checksum = 0;
    Header->Checksum = (USHORT)IPv4Checksum(Header, Packet->HeaderSize, 0);
    PC(Frame)->WfpTag = Packet->WfpTag;
    if (NBQueuePacket(Neighbor, Frame, Complete, NULL))
        return STATUS_SUCCESS;
    FreeNdisPacket(Frame);
    return STATUS_INSUFFICIENT_RESOURCES;
}

static BOOLEAN
CopyOptions(PUCHAR Header, UINT Size)
{
    UINT Offset = sizeof(IPv4_HEADER);

    while (Offset < Size && Header[Offset])
    {
        UCHAR Type = Header[Offset];
        UINT Length;

        if (Type == 1)
        {
            Offset++;
            continue;
        }
        if (Size - Offset < 2)
            return FALSE;
        Length = Header[Offset + 1];
        if (Length < 2 || Length > Size - Offset)
            return FALSE;
        if (!(Type & IPv4_OPT_COPIED_MASK))
            RtlFillMemory(Header + Offset, Length, 1);
        Offset += Length;
    }
    return TRUE;
}

static NTSTATUS
Fragment(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor, UINT Mtu)
{
    UINT Size = Packet->HeaderSize;
    UINT Payload = Packet->TotalSize - Size;
    UINT Offset = 0;
    ULONG Later[IPv4_MAX_HEADER_SIZE / sizeof(ULONG)];
    PIPv4_HEADER Original = Packet->Header;
    USHORT Flags = WN2H(Original->FlagsFragOfs);

    if (Mtu < Size + 8 || (Flags & IPv4_DF_MASK) ||
        (Flags & IPv4_FRAGOFS_MASK) * 8 + Packet->TotalSize > 65535 ||
        ((Flags & IPv4_MF_MASK) && (Payload & 7)))
        return STATUS_INVALID_BUFFER_SIZE;
    RtlCopyMemory(Later, Original, Size);
    if (!CopyOptions((PUCHAR)Later, Size))
        return STATUS_INVALID_PARAMETER;
    while (Offset < Payload)
    {
        UINT Length = Payload - Offset;
        UINT Available;
        PNDIS_PACKET Frame;
        PIPv4_HEADER Header;
        NTSTATUS Status;
        USHORT Field = (USHORT)((Flags & IPv4_FRAGOFS_MASK) + Offset / 8);

        if (Length > Mtu - Size)
            Length = (Mtu - Size) & ~7U;
        ASSERT(Length > 0);
        if (Offset + Length < Payload || (Flags & IPv4_MF_MASK))
            Field |= IPv4_MF_MASK;
        Status = AllocatePacketWithBuffer(&Frame, NULL, Size + Length);
        if (!NT_SUCCESS(Status))
            return Status;
        GetDataPtr(Frame, 0, (PCHAR *)&Header, &Available);
        if (!Header || Available != Size + Length)
        {
            FreeNdisPacket(Frame);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlCopyMemory(Header, Offset ? (PVOID)Later : Packet->Header, Size);
        RtlCopyMemory((PUCHAR)Header + Size, (PUCHAR)Original + Size + Offset, Length);
        Header->FlagsFragOfs = WH2N(Field);
        Status = Submit(Neighbor, Frame, Header, Size + Length, Packet);
        if (!NT_SUCCESS(Status))
        {
            TCPIP_STATS_INC(IPSnmpStats.ipsi_fragfails);
            return Status;
        }
        TCPIP_STATS_INC(IPSnmpStats.ipsi_fragcreates);
        Offset += Length;
    }
    TCPIP_STATS_INC(IPSnmpStats.ipsi_fragoks);
    return STATUS_SUCCESS;
}

NTSTATUS
IPSendDatagramOnPath(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor, ULONGLONG *PathId)
{
    NTSTATUS Status = STATUS_INVALID_BUFFER_SIZE;
    PIPv4_HEADER Header = Packet->Header;
    PCHAR Data;
    UINT Available, Mtu;
    BOOLEAN Icmp = FALSE;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Neighbor && Neighbor->Interface);
    ASSERT(Packet->Free);
    ASSERT(PathId);
    *PathId = 0;
    if (!Header || !Packet->NdisPacket || Packet->Type != IP_ADDRESS_V4 ||
        Packet->HeaderSize < sizeof(*Header) || Packet->HeaderSize > IPv4_MAX_HEADER_SIZE ||
        Packet->TotalSize < Packet->HeaderSize || Packet->TotalSize > 65535)
        goto Done;
    GetDataPtr(Packet->NdisPacket, 0, &Data, &Available);
    if (Data != (PCHAR)Header || Available != Packet->TotalSize || !Packet->MappedHeader ||
        (Header->VerIHL >> 4) != 4 || (Header->VerIHL & 15) * 4 != Packet->HeaderSize)
        goto Done;
    if (!(Packet->Flags & IP_PACKET_FLAG_FORWARDED) && Header->Protocol == IPPROTO_ICMP &&
        !(WN2H(Header->FlagsFragOfs) & IPv4_FRAGOFS_MASK) && Packet->TotalSize > Packet->HeaderSize)
    {
        UCHAR Type = *((PUCHAR)Header + Packet->HeaderSize);

        TCPIP_STATS_INC(IcmpSnmpStats.icmpOutStats.dwMsgs);
        TCPIP_STATS_INC(IcmpSnmpStats.icmpOutStats.rgdwTypeCount[Type]);
        Icmp = TRUE;
    }
    if (!(Packet->Flags & IP_PACKET_FLAG_FORWARDED))
        TCPIP_STATS_INC(IPSnmpStats.ipsi_outrequests);
    Mtu = PmtuQuery(Neighbor, Header->DstAddr);
    *PathId = PathTouch(Neighbor->Interface, Header->SrcAddr, Header->DstAddr, Neighbor->Address.Address.IPv4Address);
    if (Packet->TotalSize > Mtu)
        Status = Fragment(Packet, Neighbor, Mtu);
    else
    {
        PNDIS_PACKET Frame = Packet->NdisPacket;

        Packet->NdisPacket = NULL;
        Packet->Header = NULL;
        Status = Submit(Neighbor, Frame, Header, Packet->TotalSize, Packet);
    }
Done:
    if (!NT_SUCCESS(Status))
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_outdiscards);
        if (Icmp)
            TCPIP_STATS_INC(IcmpSnmpStats.icmpOutStats.dwErrors);
    }
    Packet->Free(Packet);
    return Status;
}

NTSTATUS
IPSendDatagram(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor)
{
    ULONGLONG PathId;

    return IPSendDatagramOnPath(Packet, Neighbor, &PathId);
}
