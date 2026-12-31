/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 control message validation and echo replies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <icmp.h>

static BOOLEAN
ICMPEchoAllowed(PIP_INTERFACE Interface, PIP_PACKET Packet, PICMP_HEADER Message)
{
    WFP_SHIM_FLOW Flow;

    RtlZeroMemory(&Flow, sizeof(Flow));
    Flow.Protocol = IPPROTO_ICMP;
    Flow.LocalAddress = DN2H(Packet->DstAddr.Address.IPv4Address);
    Flow.RemoteAddress = DN2H(Packet->SrcAddr.Address.IPv4Address);
    Flow.Loopback = (Flow.RemoteAddress >> 24) == 127 || Flow.RemoteAddress == Flow.LocalAddress;
    /* The filtering platform carries the ICMP type and code in the port fields */
    Flow.LocalPort = Message->Type;
    Flow.RemotePort = Message->Code;
    Flow.InterfaceType = Flow.Loopback ? IF_TYPE_SOFTWARE_LOOPBACK : IF_TYPE_ETHERNET_CSMACD;
    Flow.InterfaceIndex = Interface->Index;

    return WfpShimAuthorizeConnection(&Flow);
}

NTSTATUS
ICMPStartup(VOID)
{
    RdiscStartup();
    PmtuStartup();
    IPRegisterProtocol(IPPROTO_ICMP, ICMPReceive);
    return STATUS_SUCCESS;
}

NTSTATUS
ICMPShutdown(VOID)
{
    IPRegisterProtocol(IPPROTO_ICMP, NULL);
    return STATUS_SUCCESS;
}

NTSTATUS
ICMPSendDatagram(PADDRESS_FILE File, PTDI_CONNECTION_INFORMATION Info, PCHAR Data, ULONG Size, PULONG Sent)
{
    ASSERT(File->Protocol == IPPROTO_ICMP);
    return RawIPSendDatagram(File, Info, Data, Size, Sent);
}

VOID
ICMPReply(PIP_INTERFACE Interface, PIP_PACKET Request, UCHAR Type, UCHAR Code)
{
    IP_ADDRESS Source;
    IP_PACKET Reply;
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    PIPv4_HEADER Header;
    PICMP_HEADER Message;
    UINT Length, Available;

    ASSERT(Request->TotalSize >= Request->HeaderSize + sizeof(ICMP_HEADER));
    if (IsInterfaceBroadcast(Interface, &Request->DstAddr) ||
        IsInterfaceBroadcast(Interface, &Request->SrcAddr) || AddrIsUnspecified(&Request->SrcAddr) ||
        (DN2H(Request->DstAddr.Address.IPv4Address) >> 28) >= 14 ||
        (DN2H(Request->SrcAddr.Address.IPv4Address) >> 28) >= 14)
        return;

    Neighbor = RouteGetRouteToDestination(&Request->SrcAddr);
    if (!Neighbor)
        return;
    ASSERT(Neighbor->Interface);
    ASSERT(Neighbor->Address.Type == IP_ADDRESS_V4);
    if (IsInterfaceAddress(Interface, &Request->DstAddr))
        Source = Request->DstAddr;
    else if (!GetInterfaceSourceAddress(Neighbor->Interface, &Request->SrcAddr, &Neighbor->Address, &Source))
        goto Done;
    Length = Request->TotalSize - Request->HeaderSize;
    IPInitializePacket(&Reply, IP_ADDRESS_V4);
    Reply.HeaderSize = Reply.Position = sizeof(*Header);
    Reply.TotalSize = Reply.HeaderSize + Length;
    if (AllocatePacketWithBuffer(&Reply.NdisPacket, NULL, Reply.TotalSize) != NDIS_STATUS_SUCCESS)
        goto Done;
    GetDataPtr(Reply.NdisPacket, 0, (PCHAR *)&Header, &Available);
    if (!Header || Available != Reply.TotalSize)
    {
        Reply.Free(&Reply);
        goto Done;
    }
    Reply.MappedHeader = TRUE;
    Reply.Header = Header;
    Reply.Data = Message = (PICMP_HEADER)(Header + 1);
    Reply.SrcAddr = Source;
    Reply.DstAddr = Request->SrcAddr;

    RtlZeroMemory(Header, sizeof(*Header));
    Header->VerIHL = 0x45;
    Header->Ttl = 128;
    Header->Protocol = IPPROTO_ICMP;
    Header->Id = (USHORT)Random();
    Header->SrcAddr = Source.Address.IPv4Address;
    Header->DstAddr = Request->SrcAddr.Address.IPv4Address;
    RtlCopyMemory(Message, Request->Data, Length);
    Message->Type = Type;
    Message->Code = Code;
    Message->Checksum = 0;
    Message->Checksum = (USHORT)IPv4Checksum(Message, Length, 0);
    IPSendDatagram(&Reply, Neighbor);
Done:
    NBDereferenceNeighbor(Neighbor);
}

VOID
ICMPReceive(PIP_INTERFACE Interface, PIP_PACKET Packet)
{
    PICMP_HEADER Message = Packet->Data;

    ASSERT(Packet->Type == IP_ADDRESS_V4);
    if (Packet->TotalSize < Packet->HeaderSize + sizeof(*Message) ||
        !IPv4CorrectChecksum(Message, Packet->TotalSize - Packet->HeaderSize))
        return;
    if (Message->Type == ICMP_TYPE_ECHO_REQUEST && !ICMPEchoAllowed(Interface, Packet, Message))
        return;
    RawIpReceive(Interface, Packet);
    switch (Message->Type)
    {
        case ICMP_TYPE_ECHO_REQUEST:
            if (!Message->Code)
                ICMPReply(Interface, Packet, ICMP_TYPE_ECHO_REPLY, 0);
            break;
        case ICMP_TYPE_ROUTER_ADVERT:
            RdiscReceive(Interface, Packet);
            break;
        case ICMP_TYPE_DEST_UNREACH:
            if (Message->Code == ICMP_CODE_DU_FRAG_DF_SET)
                PmtuReceive(Interface, Packet);
            else if (Message->Code == ICMP_CODE_DU_PORT_UNREACH)
                UDPReceiveUnreachable(Interface, Packet);
            break;
    }
}
