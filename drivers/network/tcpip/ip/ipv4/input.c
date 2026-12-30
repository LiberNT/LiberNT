/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IP version dispatch, IPv4 validation, local delivery and forwarding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <icmp.h>

C_ASSERT(sizeof(IPv4_HEADER) == 20);

static BOOLEAN
TransportValid(PIP_PACKET Packet, UCHAR Protocol)
{
    UINT Length = Packet->TotalSize - Packet->HeaderSize;
    PUCHAR Data = Packet->Data;

    switch (Protocol)
    {
        case IPPROTO_UDP:
            if (Length < 8)
                return FALSE;
            return ((UINT)Data[4] << 8 | Data[5]) >= 8 && ((UINT)Data[4] << 8 | Data[5]) <= Length;
        case IPPROTO_TCP:
            return Length >= 20 && (Data[12] >> 4) >= 5 && (UINT)(Data[12] >> 4) * 4 <= Length;
        case IPPROTO_ICMP:
            return Length >= sizeof(ICMP_HEADER);
        default:
            return TRUE;
    }
}

VOID
IPv4Forward(PIP_INTERFACE Interface, PIP_PACKET Packet)
{
    PIPv4_HEADER Header = Packet->Header;
    USHORT Flags = WN2H(Header->FlagsFragOfs);
    ULONG Source = DN2H(Header->SrcAddr);
    ULONG Destination = DN2H(Header->DstAddr);
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    IP_PACKET Copy;
    UINT Size;
    ULONG Flow;
    USHORT Ports[2] = {0};
    BOOLEAN CanReport;

    if (!ReadBooleanAcquire(&Interface->Forwarding) || !(Source >> 24) || (Source >> 24) == 127 || (Source >> 28) >= 14 ||
        !(Destination >> 24) || (Destination >> 24) == 127 || (Destination >> 28) >= 14)
        return;
    CanReport = !(Flags & IPv4_FRAGOFS_MASK) && Header->Protocol != IPPROTO_ICMP;
    if (Header->Ttl <= 1)
    {
        if (CanReport)
            Ip4SendTimeExceeded(Interface, Packet);
        return;
    }
    if (!(Flags & (IPv4_MF_MASK | IPv4_FRAGOFS_MASK)) &&
        (Header->Protocol == IPPROTO_TCP || Header->Protocol == IPPROTO_UDP) &&
        Packet->TotalSize - Packet->HeaderSize >= sizeof(Ports))
        RtlCopyMemory(Ports, Packet->Data, sizeof(Ports));
    Flow = RouteFlowKey(Header->SrcAddr, Header->Protocol, Ports[0], Ports[1]);
    Neighbor = RouteForwardIPv4(&Packet->DstAddr, Interface, Flow);
    if (!Neighbor)
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_outnoroutes);
        if (CanReport)
            ICMPSendDestinationUnreachable(Interface, Packet, Packet->Data, ICMP_CODE_DU_NET_UNREACH, 0);
        return;
    }
    if (!ReadBooleanAcquire(&Neighbor->Interface->Forwarding) || Neighbor->Interface == Interface ||
        IsInterfaceBroadcast(Neighbor->Interface, &Packet->DstAddr))
        goto Done;
    Size = PmtuQuery(Neighbor, Header->DstAddr);
    if (Packet->TotalSize > Size && (Flags & IPv4_DF_MASK))
    {
        if (CanReport)
            ICMPSendFragmentationNeeded(Interface, Packet, Size);
        goto Done;
    }
    IPInitializePacket(&Copy, IP_ADDRESS_V4);
    if (!NT_SUCCESS(AllocatePacketWithBuffer(&Copy.NdisPacket, Packet->Header, Packet->TotalSize)))
        goto Done;
    GetDataPtr(Copy.NdisPacket, 0, (PCHAR *)&Copy.Header, &Size);
    Copy.MappedHeader = TRUE;
    if (!Copy.Header || Size != Packet->TotalSize)
    {
        Copy.Free(&Copy);
        goto Done;
    }
    ((PIPv4_HEADER)Copy.Header)->Ttl--;
    Copy.HeaderSize = Packet->HeaderSize;
    Copy.TotalSize = Size;
    Copy.Data = (PUCHAR)Copy.Header + Copy.HeaderSize;
    Copy.SrcAddr = Packet->SrcAddr;
    Copy.DstAddr = Packet->DstAddr;
    Copy.WfpTag = Packet->WfpTag;
    Copy.Flags |= IP_PACKET_FLAG_FORWARDED;
    TCPIP_STATS_INC(IPSnmpStats.ipsi_forwdatagrams);
    IPSendDatagram(&Copy, Neighbor);
Done:
    NBDereferenceNeighbor(Neighbor);
}

/* FALSE requests deferred delivery with an owned packet. Invalid frames
 * are consumed here and must never be resubmitted. */
static BOOLEAN
ReceiveV4(PIP_INTERFACE Interface, PIP_PACKET Packet, UINT Available)
{
    IPv4_HEADER Snapshot;
    PIPv4_HEADER Header = &Snapshot;
    UINT Length, Size;
    USHORT Flags;
    BOOLEAN Forward, Fragment;
    PUCHAR Data;

    if (Available < sizeof(*Header))
        return TRUE;
    TCPIP_STATS_INC(IPSnmpStats.ipsi_inreceives);
    /* Ethernet does not guarantee natural alignment for IPv4. */
    RtlCopyMemory(Header, Packet->Header, sizeof(*Header));
    Flags = WN2H(Header->FlagsFragOfs);
    if (!Packet->NdisPacket && (Header->VerIHL != 0x45 || Header->Protocol != IPPROTO_TCP ||
                                (Flags & ~IPv4_DF_MASK)))
        return FALSE;
    Size = (Header->VerIHL & 15) * 4;
    Length = WN2H(Header->TotalLength);
    if (Size < sizeof(*Header) || Length < Size || Length > Available ||
        !IPv4CorrectChecksum(Packet->Header, Size))
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_inhdrerrors);
        return TRUE;
    }
    if (Interface != Loopback && ((DN2H(Header->DstAddr) >> 24) == 127 || (DN2H(Header->SrcAddr) >> 24) == 127))
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_inaddrerrors);
        return TRUE;
    }
    Fragment = !!(Flags & (IPv4_MF_MASK | IPv4_FRAGOFS_MASK));
    if (Fragment && ((Length == Size) || ((Flags & IPv4_MF_MASK) && ((Length - Size) & 7)) ||
                     ((Flags & IPv4_FRAGOFS_MASK) * 8 + Length > 65535)))
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_inhdrerrors);
        return TRUE;
    }
    Packet->Type = IP_ADDRESS_V4;
    Packet->TotalSize = Length;
    Packet->Position = Packet->HeaderSize = Size;
    Packet->Data = Data = (PUCHAR)Packet->Header + Size;
    AddrInitIPv4(&Packet->SrcAddr, Header->SrcAddr);
    AddrInitIPv4(&Packet->DstAddr, Header->DstAddr);
    if (!IPv4AcceptDestination(Interface, &Packet->DstAddr, &Forward))
    {
        if (Forward)
        {
            if (!Packet->NdisPacket)
                return FALSE;
            IPv4Forward(Interface, Packet);
            return TRUE;
        }
        if (Fragment || Header->Protocol != IPPROTO_UDP || Length - Size < 8 ||
            Data[2] != 0 || Data[3] != IP_DHCP_CLIENT_PORT)
        {
            TCPIP_STATS_INC(IPSnmpStats.ipsi_inaddrerrors);
            return TRUE;
        }
    }
    if (Fragment)
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_reasmreqds);
        if (!Ip4Reassemble(Interface, Packet))
            return TRUE;
    }
    if (TransportValid(Packet, Header->Protocol))
        return IPDispatchProtocol(Interface, Packet, Header->Protocol);
    return TRUE;
}

/* Receive holds interface rundown and owns the frame until we return.
 * Only the TCP handler may borrow it. LibIPInsertPacket copies into its
 * own pbuf before publishing to the TCP worker. */
BOOLEAN
IPTryReceiveTcp(PIP_INTERFACE Interface, PVOID Data, UINT Length)
{
    IP_PACKET Packet;
    BOOLEAN Consumed;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Interface && Data);
    if (Length < sizeof(IPv4_HEADER) + 20 || Length > MAXUSHORT ||
        !ReadBooleanAcquire(&Interface->Registered))
        return FALSE;

    IPInitializePacket(&Packet, IP_ADDRESS_V4);
    Packet.Header = Data;
    Packet.MappedHeader = TRUE;
    Consumed = ReceiveV4(Interface, &Packet, Length);
    ASSERT(Packet.Header == Data && Packet.MappedHeader);
    ASSERT(!Packet.NdisPacket);
    Packet.Free(&Packet);
    return Consumed;
}

VOID
IPReceive(PIP_INTERFACE Interface, PIP_PACKET Packet)
{
    UINT Available, Contiguous;
    PCHAR Data;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Interface && Packet);
    ASSERT(Packet->NdisPacket);
    if (Packet->Position >= Packet->TotalSize)
        goto Done;
    Available = Packet->TotalSize - Packet->Position;
    GetDataPtr(Packet->NdisPacket, Packet->Position, &Data, &Contiguous);
    if (!Data || Contiguous < Available)
    {
        if (Available > 65535 + sizeof(IPv6_HEADER))
            goto Done;
        Data = ExAllocatePoolWithTag(NonPagedPool, Available, PACKET_BUFFER_TAG);
        if (!Data)
        {
            TCPIP_STATS_INC(IPSnmpStats.ipsi_indiscards);
            goto Done;
        }
        Packet->MappedHeader = FALSE;
        Packet->Header = Data;
        if (CopyPacketToBuffer(Data, Packet->NdisPacket, Packet->Position, Available) != Available)
            goto Done;
    }
    else
    {
        Packet->Header = Data;
        Packet->MappedHeader = TRUE;
    }
    switch ((UCHAR)Data[0] >> 4)
    {
        case 4:
            ReceiveV4(Interface, Packet, Available);
            break;
        case 6:
            if (Interface->TCPContext && Available >= sizeof(IPv6_HEADER))
                LibIPInsertPacket(Interface->TCPContext, Data, Available);
            break;
    }
Done:
    Packet->Free(Packet);
}
