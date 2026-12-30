/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise IP input and output with synchronous and deferred link completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

PIP_INTERFACE Loopback;
ULONG Changes, Allocations;
BOOLEAN Fail;
ULONGLONG TestClock;
static UINT Count, Delivered, Received6, Mtu, Split, Reject;
static IP_INTERFACE Link, Incoming;
static UINT Routed, Timeouts, TooBig;
static USHORT ExpectedPort;
static UCHAR Transport = IPPROTO_UDP;
static NEIGHBOR_CACHE_ENTRY Neighbor;
static PNDIS_PACKET Frames[256];
static PNEIGHBOR_PACKET_COMPLETE Callbacks[256];
static UCHAR Last[2048];
static UINT Length, Largest;

PVOID TestAllocate(UINT Size)
{
    if (Fail) return NULL;
    Allocations++;
    return calloc(1, Size);
}

VOID TestFree(PVOID Pointer)
{
    ASSERT(Allocations && Pointer);
    Allocations--;
    free(Pointer);
}

NDIS_STATUS AllocatePacketWithBuffer(PNDIS_PACKET *Packet, PCHAR Data, UINT Size)
{
    *Packet = TestAllocate(sizeof(**Packet) + Size);
    if (!*Packet) return STATUS_INSUFFICIENT_RESOURCES;
    (*Packet)->Size = Size;
    if (Data) memcpy((*Packet)->Data, Data, Size);
    return STATUS_SUCCESS;
}

VOID GetDataPtr(PNDIS_PACKET Packet, UINT Offset, PCHAR *Data, PUINT Size)
{
    ASSERT(Offset <= Packet->Size);
    *Data = (PCHAR)Packet->Data + Offset;
    *Size = Split ? Split : Packet->Size - Offset;
}

UINT CopyPacketToBuffer(PCHAR Data, PNDIS_PACKET Packet, UINT Offset, UINT Size)
{
    ASSERT(Size <= Packet->Size - Offset);
    memcpy(Data, Packet->Data + Offset, Size);
    return Size;
}

VOID FreeNdisPacket(PNDIS_PACKET Packet) { TestFree(Packet); }
ULONG PmtuQuery(PNEIGHBOR_CACHE_ENTRY Hop, ULONG Destination) { return Mtu; }
ULONGLONG PathTouch(PIP_INTERFACE If, ULONG Src, ULONG Dst, ULONG Next) { return 0x100000001ULL; }
BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE If, PIP_ADDRESS Address) { return FALSE; }
BOOLEAN IPv4AcceptDestination(PIP_INTERFACE If, PIP_ADDRESS Address, PBOOLEAN Forward)
{
    *Forward = If == &Incoming;
    return !*Forward;
}
VOID Ip4SendTimeExceeded(PIP_INTERFACE If, PIP_PACKET Packet) { ASSERT(If == &Incoming); Timeouts++; }
VOID ICMPSendFragmentationNeeded(PIP_INTERFACE If, PIP_PACKET Packet, ULONG Size) { ASSERT(If == &Incoming && Size == Mtu); TooBig++; }
VOID ICMPSendDestinationUnreachable(PIP_INTERFACE If, PIP_PACKET Packet, PVOID Data, UCHAR Code, ULONG Size) { ASSERT(FALSE); }
ULONG RouteFlowKey(ULONG Src, UCHAR Proto, USHORT Sport, USHORT Dport)
{
    ASSERT(Src == DH2N(0xc0000201) && Proto == Transport);
    ASSERT(Sport == ExpectedPort && Dport == (ExpectedPort ? WH2N(53) : 0));
    return 17;
}

PNEIGHBOR_CACHE_ENTRY RouteForwardIPv4(PIP_ADDRESS Dst, PIP_INTERFACE If, ULONG Flow)
{
    ASSERT(If == &Incoming && Flow == 17 && !Routed);
    Routed++;
    return &Neighbor;
}

VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY Entry)
{
    ASSERT(Entry == &Neighbor && Routed == 1);
    Routed--;
}

static VOID Release(PVOID Object)
{
    PIP_PACKET Packet = Object;

    ASSERT(Packet->Free == Release);
    if (Packet->Header && !Packet->MappedHeader) TestFree(Packet->Header);
    if (Packet->NdisPacket) FreeNdisPacket(Packet->NdisPacket);
    Packet->Free = NULL;
}

PIP_PACKET IPInitializePacket(PIP_PACKET Packet, ULONG Type)
{
    memset(Packet, 0, sizeof(*Packet));
    Packet->Type = Type;
    Packet->Free = Release;
    return Packet;
}

VOID LibIPInsertPacket(PVOID Context, const void *Data, ULONG Size)
{
    ASSERT(Size == 40 && Context == &Link);
    Received6++;
}

BOOLEAN IPDispatchProtocol(PIP_INTERFACE If, PIP_PACKET Packet, UCHAR Protocol)
{
    ASSERT(Packet->Position == Packet->HeaderSize);
    ASSERT(IPv4CorrectChecksum(Packet->Header, Packet->HeaderSize));
    Length = Packet->TotalSize - Packet->HeaderSize;
    ASSERT(Length <= sizeof(Last));
    memcpy(Last, Packet->Data, Length);
    Largest = Packet->LargestFragment;
    Delivered++;
    return TRUE;
}

BOOLEAN NBQueuePacket(PNEIGHBOR_CACHE_ENTRY Entry, PNDIS_PACKET Frame, PNEIGHBOR_PACKET_COMPLETE Complete, PVOID Context)
{
    ASSERT(Entry == &Neighbor && !Context);
    if (Reject && Reject == Count + 1) return FALSE;
    ASSERT(Count < RTL_NUMBER_OF(Frames));
    ASSERT(PC(Frame)->WfpTag == 123);
    Frames[Count] = Frame;
    Callbacks[Count++] = Complete;
    return TRUE;
}

static VOID Finish(void)
{
    while (Count)
    {
        Count--;
        Callbacks[Count](NULL, Frames[Count], 0);
    }
}

static VOID Make(PIP_PACKET Packet, UINT Start, UINT Size, USHORT Flags, UINT HeaderSize)
{
    IPInitializePacket(Packet, IP_ADDRESS_V4);
    Packet->HeaderSize = HeaderSize;
    Packet->TotalSize = Size + HeaderSize;
    ASSERT(!AllocatePacketWithBuffer(&Packet->NdisPacket, NULL, Packet->TotalSize));
    Packet->MappedHeader = TRUE;
    Packet->Header = Packet->NdisPacket->Data;
    Packet->WfpTag = 123;
    PIPv4_HEADER Header = Packet->Header;
    Header->VerIHL = 0x40 | (HeaderSize / 4);
    Header->TotalLength = WH2N(Packet->TotalSize);
    Header->FlagsFragOfs = WH2N((Start / 8) | Flags);
    Header->SrcAddr = DH2N(0xc0000201);
    Header->DstAddr = DH2N(0xc6336401);
    Header->Protocol = 253;
    Header->Id = 7;
    Header->Ttl = 64;
    Header->Checksum = (USHORT)IPv4Checksum(Header, HeaderSize, 0);
    for (UINT i = 0; i < Size; i++)
        Packet->NdisPacket->Data[HeaderSize + i] = (UCHAR)(Start + i);
}

static VOID Feed(UINT Offset, UINT Size, BOOLEAN More)
{
    IP_PACKET Packet;
    Make(&Packet, Offset, Size, More ? IPv4_MF_MASK : 0, 20);
    IPReceive(&Link, &Packet);
    ASSERT(!Packet.Free);
}

static VOID Forward(USHORT Flags, UCHAR Ttl, UINT Size)
{
    IP_PACKET Packet;
    USHORT Ports[4] = {WH2N(5000), WH2N(53), WH2N(Size), 0};
    PIPv4_HEADER Header;

    Make(&Packet, 0, Size, Flags, 20);
    Header = Packet.Header;
    Header->Protocol = Transport;
    Header->Ttl = Ttl;
    Header->Checksum = 0;
    Header->Checksum = (USHORT)IPv4Checksum(Header, 20, 0);
    RtlCopyMemory(Packet.NdisPacket->Data + 20, Ports, sizeof(Ports));
    if (Transport == IPPROTO_TCP) Packet.NdisPacket->Data[32] = 0x50;
    ExpectedPort = Flags & (IPv4_MF_MASK | IPv4_FRAGOFS_MASK) ? 0 : Ports[0];
    IPReceive(&Incoming, &Packet);
    ASSERT(!Routed && !Packet.Free);
}

static VOID CheckInlineTcp(void)
{
    struct { IPv4_HEADER Header; UCHAR Payload[23]; } Frame = {0};
    UCHAR Wire[sizeof(Frame) + 1];
    PIPv4_HEADER Header = &Frame.Header;
    UINT Size = sizeof(*Header) + sizeof(Frame.Payload);

    Header->VerIHL = 0x45;
    Header->TotalLength = WH2N(Size);
    Header->Protocol = IPPROTO_TCP;
    Header->Ttl = 64;
    Header->SrcAddr = DH2N(0xc0000201);
    Header->DstAddr = DH2N(0xc6336401);
    Frame.Payload[12] = 0x50;
    Frame.Payload[22] = 0xa5;
    for (unsigned i = 0; i < 6; ++i)
    {
        Header->FlagsFragOfs = i == 3 ? WH2N(IPv4_MF_MASK) : 0;
        Header->Protocol = i == 4 ? 253 : IPPROTO_TCP;
        Header->Checksum = 0;
        Header->Checksum = (USHORT)IPv4Checksum(Header, sizeof(*Header), 0);
        if (i == 1) Header->Checksum ^= 1;
        if (i == 5) Frame.Payload[12] = 0x40;
        memcpy(Wire + 1, &Frame, Size);
        BOOLEAN Consumed = IPTryReceiveTcp(&Link, Wire + 1, i == 2 ? Size - 1 : Size);
        ASSERT(Consumed == (i != 3 && i != 4));
        ASSERT(!memcmp(Wire + 1, &Frame, Size));
        ASSERT(!Allocations);
        ASSERT(Delivered == 1 && Length == sizeof(Frame.Payload) && Last[22] == 0xa5);
    }
    Frame.Payload[12] = 0x50;
    Incoming.Registered = TRUE;
    ASSERT(!IPTryReceiveTcp(&Incoming, &Frame, Size));
    Incoming.Registered = FALSE;
    ASSERT(!IPTryReceiveTcp(&Incoming, &Frame, Size));
    ASSERT(!IPTryReceiveTcp(&Link, &Frame, 39));
    ASSERT(!IPTryReceiveTcp(&Link, &Frame, 65536));
    ASSERT(!Routed && !Count && !Allocations && Delivered == 1);
    Delivered = 0;
}

int main(void)
{
    UCHAR Vector[] = {0xff, 0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};

    ASSERT(ChecksumFold(ChecksumCompute(Vector + 1, 8, 0)) == WH2N(0xddf2));
    ASSERT(ChecksumFold(ChecksumCompute(Vector + 1, 7, 0)) == WH2N(0xdcfb));
    ASSERT(ChecksumFold(ChecksumCompute(Vector + 1, 8, MAXULONG)) == WH2N(0xddf2));
    IP_PACKET Packet;

    Link.Index = 1;
    Link.Registered = TRUE;
    Link.TCPContext = &Link;
    Neighbor.Interface = &Link;
    Ip4StartReassembly(1 << 20);
    CheckInlineTcp();
    Mtu = 68;
    Make(&Packet, 0, 32, 0, 20);
    PNDIS_PACKET Original = Packet.NdisPacket;
    ULONGLONG Id;
    NTSTATUS Status = IPSendDatagramOnPath(&Packet, &Neighbor, &Id);
    ASSERT(Status == STATUS_SUCCESS && Id == 0x100000001ULL);
    ASSERT(Count == 1 && Frames[0] == Original && !Packet.Free);
    Finish();
    Make(&Packet, 0, 100, IPv4_DF_MASK, 20);
    ASSERT(IPSendDatagram(&Packet, &Neighbor) == STATUS_INVALID_BUFFER_SIZE);
    ASSERT(!Count && !Allocations);
    Make(&Packet, 0, 100, 0, 28);
    memcpy(Packet.NdisPacket->Data + 20, "\x44\x04\x00\x00\x94\x04\x00\x00", 8);
    ASSERT(!IPSendDatagram(&Packet, &Neighbor));
    ASSERT(Count == 3);
    for (UINT i = 0; i < Count; i++)
    {
        PIPv4_HEADER H = (PIPv4_HEADER)Frames[i]->Data;
        ASSERT(Frames[i]->Size <= Mtu && IPv4CorrectChecksum(H, 28));
        ASSERT(WN2H(H->FlagsFragOfs) == (i * 5 + (i == 2 ? 0 : IPv4_MF_MASK)));
        ASSERT(Frames[i]->Data[20] == (i ? 1 : 0x44) && Frames[i]->Data[24] == 0x94);
    }
    for (UINT i = Count; i > 0; i--)
    {
        IPInitializePacket(&Packet, 0);
        Packet.TotalSize = Frames[i - 1]->Size;
        ASSERT(!AllocatePacketWithBuffer(&Packet.NdisPacket, (PCHAR)Frames[i - 1]->Data, Packet.TotalSize));
        Split = 5;
        IPReceive(&Link, &Packet);
        Split = 0;
    }
    ASSERT(Delivered == 1 && Largest == 68 && Length == 100);
    for (UINT i = 0; i < Length; i++) ASSERT(Last[i] == i);
    Finish();
    ASSERT(!Allocations);

    Reject = 2;
    Make(&Packet, 0, 100, 0, 20);
    ASSERT(IPSendDatagram(&Packet, &Neighbor) == STATUS_INSUFFICIENT_RESOURCES && Count == 1);
    Finish();
    Reject = 0;
    ASSERT(!Allocations);

    Feed(0, 16, TRUE);
    Feed(0, 16, TRUE);
    Feed(8, 8, TRUE);
    Feed(16, 24, FALSE);
    ASSERT(Delivered == 2 && !Allocations);
    Feed(0, 16, TRUE);
    Feed(8, 16, TRUE);
    ASSERT(Delivered == 2 && !Allocations);
    for (UINT i = 0; i < 200; i++) Feed(i * 8, 8, i != 199);
    ASSERT(Delivered == 3 && !Allocations);
    for (UINT i = 32; i; i--) Feed(i * 8, 8, i != 32);
    Feed(0, 8, TRUE);
    ASSERT(Delivered == 4 && !Allocations);
    for (UINT i = 33; i; i--) Feed(i * 8, 8, i != 33);
    ASSERT(Delivered == 4 && !Allocations);
    Feed(0, 8, TRUE);
    IP_INTERFACE Replacement = Link;
    Link.Registered = FALSE;
    Make(&Packet, 8, 8, 0, 20);
    IPReceive(&Replacement, &Packet);
    ASSERT(Delivered == 4);
    Ip4FlushReassembly(&Link);
    ASSERT(Allocations);
    Link.Registered = TRUE;
    TestClock += 600000000;
    IPDatagramReassemblyTimeout();
    ASSERT(!Allocations);
    Ip4StartReassembly(1);
    Feed(0, 8, TRUE);
    ASSERT(!Allocations);
    Ip4StartReassembly(1 << 20);
    Make(&Packet, 0, 8, IPv4_MF_MASK, 20);
    Fail = TRUE;
    IPReceive(&Link, &Packet);
    Fail = FALSE;
    ASSERT(!Allocations);
    Make(&Packet, 0, 8, 0, 20);
    Packet.NdisPacket->Data[10] ^= 1;
    IPReceive(&Link, &Packet);
    ASSERT(Delivered == 4);
    Make(&Packet, 0, 20, 0, 20);
    Packet.NdisPacket->Data[0] = 0x60;
    IPReceive(&Link, &Packet);
    ASSERT(Received6 == 1 && !Allocations);
    Incoming.Forwarding = Link.Forwarding = TRUE;
    Forward(0, 64, 16);
    ASSERT(Count == 1 && ((PIPv4_HEADER)Frames[0]->Data)->Ttl == 63);
    ASSERT(IPv4CorrectChecksum((PIPv4_HEADER)Frames[0]->Data, 20));
    Finish();
    Transport = IPPROTO_TCP;
    Forward(0, 64, 24);
    ASSERT(Count == 1 && ((PIPv4_HEADER)Frames[0]->Data)->Protocol == IPPROTO_TCP);
    Finish();
    Transport = IPPROTO_UDP;
    Forward(IPv4_MF_MASK, 64, 16);
    Forward(2, 64, 16);
    ASSERT(Count == 2);
    Finish();
    Forward(0, 1, 16);
    Forward(2, 1, 16);
    ASSERT(Timeouts == 1 && !Count);
    Forward(IPv4_DF_MASK, 64, 64);
    ASSERT(TooBig == 1 && !Count && !Allocations);
    puts("IPv4 input, forwarding, reassembly, output and IPv6 dispatch passed");
    return 0;
}
