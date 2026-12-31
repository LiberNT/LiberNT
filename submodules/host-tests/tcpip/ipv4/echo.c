/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the next hop and contents of IPv4 echo replies to Ethernet peers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "../../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;
static IP_INTERFACE Link;
static IP_PROTOCOL_HANDLER Handler;
static UINT Replies;
static PNEIGHBOR_CACHE_ENTRY Expected;
static ULONG Sender;
static BOOLEAN Refused;
static const UCHAR Payload[] = {0x61, 0x62, 0x63, 0x64, 0x65};

NDIS_STATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Data, UINT Size)
{
    *Packet = TestAllocate(sizeof(**Packet) + Size);
    if (!*Packet)
        return STATUS_INSUFFICIENT_RESOURCES;
    (*Packet)->Size = Size;
    if (Data)
        memcpy((*Packet)->Data, Data, Size);
    return STATUS_SUCCESS;
}

VOID GetDataPtr(PNDIS_PACKET Packet, UINT Offset, PCHAR *Data, PUINT Size)
{
    ASSERT(Offset <= Packet->Size);
    *Data = (PCHAR)Packet->Data + Offset;
    *Size = Packet->Size - Offset;
}

VOID FreeNdisPacket(PNDIS_PACKET Packet) { TestFree(Packet); }

BOOLEAN WfpShimAuthorizeConnection(const WFP_SHIM_FLOW *Flow)
{
    HOST_CHECK(Flow->Protocol == IPPROTO_ICMP);
    HOST_CHECK(Flow->RemoteAddress == DN2H(Sender));
    HOST_CHECK(Flow->LocalPort == ICMP_TYPE_ECHO_REQUEST);
    HOST_CHECK(Flow->InterfaceIndex == Link.Index);
    return !Refused;
}

static VOID Release(PVOID Object)
{
    PIP_PACKET Packet = Object;

    ASSERT(Packet->Free == Release);
    if (Packet->NdisPacket)
        FreeNdisPacket(Packet->NdisPacket);
    Packet->Free = NULL;
}

PIP_PACKET IPInitializePacket(PIP_PACKET Packet, ULONG Type)
{
    memset(Packet, 0, sizeof(*Packet));
    Packet->Type = Type;
    Packet->Free = Release;
    return Packet;
}

VOID IPRegisterProtocol(UINT Number, IP_PROTOCOL_HANDLER Routine)
{
    ASSERT(Number == IPPROTO_ICMP);
    Handler = Routine;
}

BOOLEAN IPDispatchProtocol(PIP_INTERFACE Interface, PIP_PACKET Packet, UCHAR Protocol)
{
    ASSERT(Protocol == IPPROTO_ICMP);
    ASSERT(((PIPv4_HEADER)Packet->Header)->Protocol == Protocol);
    ASSERT(Handler);
    Handler(Interface, Packet);
    return TRUE;
}

BOOLEAN NBQueuePacket(PNEIGHBOR_CACHE_ENTRY Hop, PNDIS_PACKET Frame, PNEIGHBOR_PACKET_COMPLETE Complete, PVOID Context)
{
    PIPv4_HEADER Header = (PIPv4_HEADER)Frame->Data;
    PICMP_HEADER Message = (PICMP_HEADER)(Header + 1);

    ++Replies;
    HOST_CHECK(Hop == Expected);
    HOST_CHECK(Hop->Interface == &Link);
    HOST_CHECK(Frame->Size == sizeof(*Header) + sizeof(*Message) + sizeof(Payload));
    HOST_CHECK(Header->SrcAddr == Link.Unicast.Address.IPv4Address);
    HOST_CHECK(Header->DstAddr == Sender);
    HOST_CHECK(WN2H(Header->TotalLength) == Frame->Size);
    HOST_CHECK(Header->Protocol == IPPROTO_ICMP);
    HOST_CHECK(IPv4CorrectChecksum(Header, sizeof(*Header)));
    HOST_CHECK(IPv4CorrectChecksum(Message, sizeof(*Message) + sizeof(Payload)));
    HOST_CHECK(Message->Type == ICMP_TYPE_ECHO_REPLY);
    HOST_CHECK(!Message->Code);
    HOST_CHECK(Message->Identifier == WH2N(123));
    HOST_CHECK(Message->Seq == WH2N(42));
    HOST_CHECK(!memcmp(Message + 1, Payload, sizeof(Payload)));
    Complete(Context, Frame, NDIS_STATUS_SUCCESS);
    return TRUE;
}

BOOLEAN RawIpReceive(PIP_INTERFACE Interface, PIP_PACKET Packet) { return FALSE; }
ULONG Random(VOID) { return 1; }
ULONG PmtuQuery(PNEIGHBOR_CACHE_ENTRY Hop, ULONG Destination) { return 1500; }
ULONGLONG PathTouch(PIP_INTERFACE If, ULONG Src, ULONG Dst, ULONG Next) { return 1; }
VOID PmtuStartup(VOID) {}
VOID RdiscStartup(VOID) {}
VOID RdiscReceive(PIP_INTERFACE If, PIP_PACKET Packet) { abort(); }
VOID PmtuReceive(PIP_INTERFACE If, PIP_PACKET Packet) { abort(); }
VOID UDPReceiveUnreachable(PIP_INTERFACE If, PIP_PACKET Packet) { abort(); }
VOID LibIPInsertPacket(PVOID Context, const void *Data, ULONG Size) { abort(); }
VOID Ip4SendTimeExceeded(PIP_INTERFACE If, PIP_PACKET Packet) { abort(); }
VOID ICMPSendFragmentationNeeded(PIP_INTERFACE If, PIP_PACKET Packet, ULONG Mtu) { abort(); }
VOID ICMPSendDestinationUnreachable(PIP_INTERFACE If, PIP_PACKET Packet, PVOID Data, UCHAR Code, ULONG Size) { abort(); }
BOOLEAN Ip4Reassemble(PIP_INTERFACE If, PIP_PACKET Packet) { abort(); }
UINT CopyPacketToBuffer(PCHAR Data, PNDIS_PACKET Packet, UINT Offset, UINT Size) { abort(); }
NTSTATUS RawIPSendDatagram(PADDRESS_FILE File, PTDI_CONNECTION_INFORMATION Info, PCHAR Data, ULONG Size, PULONG Sent) { abort(); }

static VOID Feed(ULONG Source, PNEIGHBOR_CACHE_ENTRY Neighbor, BOOLEAN Corrupt, BOOLEAN Deny)
{
    IP_PACKET Packet;
    PIPv4_HEADER Header;
    PICMP_HEADER Message;
    UINT Length = sizeof(*Message) + sizeof(Payload);
    ULONG Before = Allocations;
    NTSTATUS Status;

    Sender = DH2N(Source);
    Expected = Neighbor;
    Replies = 0;
    IPInitializePacket(&Packet, IP_ADDRESS_V4);
    Packet.Position = 14;
    Packet.TotalSize = 60;
    Status = AllocatePacketWithBuffer(&Packet.NdisPacket, NULL, Packet.TotalSize);
    ASSERT(NT_SUCCESS(Status));
    Packet.NdisPacket->Data[12] = 8;
    Header = (PIPv4_HEADER)(Packet.NdisPacket->Data + Packet.Position);
    Header->VerIHL = 0x45;
    Header->TotalLength = WH2N(sizeof(*Header) + Length);
    Header->Protocol = IPPROTO_ICMP;
    Header->SrcAddr = Sender;
    Header->DstAddr = Link.Unicast.Address.IPv4Address;
    Header->Ttl = 64;
    Header->Checksum = (USHORT)IPv4Checksum(Header, sizeof(*Header), 0);
    Message = (PICMP_HEADER)(Header + 1);
    Message->Type = ICMP_TYPE_ECHO_REQUEST;
    Message->Identifier = WH2N(123);
    Message->Seq = WH2N(42);
    memcpy(Message + 1, Payload, sizeof(Payload));
    Message->Checksum = (USHORT)IPv4Checksum(Message, Length, 0) ^ Corrupt;
    Fail = Deny;
    IPReceive(&Link, &Packet);
    Fail = FALSE;
    HOST_CHECK(Replies == (Neighbor != NULL));
    HOST_CHECK(!Packet.Free);
    HOST_CHECK(!References);
    HOST_CHECK(Allocations == Before);
}

int main(void)
{
    IP_ADDRESS Network = {0}, Mask = {0}, Zero = {0};

    InitializeListHead(&NetTableListHead);
    Link.Index = 1;
    Link.Registered = TRUE;
    AddrInitIPv4(&Link.Unicast, DH2N(0xc0000201));
    AddrInitIPv4(&Network, DH2N(0xc0000200));
    AddrInitIPv4(&Mask, DH2N(0xffffff00));
    AddrInitIPv4(&Zero, 0);
    for (UINT i = 0; i < 3; ++i)
    {
        Hops[i].Interface = &Link;
        Hops[i].RefCount = 1;
        AddrInitIPv4(&Hops[i].Address, DH2N(0xc0000201 + i));
    }
    HOST_CHECK(NT_SUCCESS(RouterStartup()));
    HOST_CHECK(NT_SUCCESS(ICMPStartup()));
    HOST_CHECK(RouterAddRoute(&Network, &Mask, &Hops[0], 1));
    HOST_CHECK(RouterAddRoute(&Zero, &Zero, &Hops[2], 1));
    Feed(0xc0000202, &Hops[1], FALSE, FALSE);
    Feed(0xc6336402, &Hops[2], FALSE, FALSE);
    Feed(0xc0000202, NULL, TRUE, FALSE);
    Feed(0xc0000202, NULL, FALSE, TRUE);
    Feed(0xc0000204, NULL, FALSE, FALSE);
    Refused = TRUE;
    Feed(0xc0000202, NULL, FALSE, FALSE);
    Refused = FALSE;
    HOST_CHECK(NT_SUCCESS(ICMPShutdown()));
    RouterShutdown();
    HOST_CHECK(!Allocations);
    for (UINT i = 0; i < 3; ++i)
        HOST_CHECK(Hops[i].RefCount == 1);
    return HOST_CHECK_DONE();
}
