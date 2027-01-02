/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 header construction and raw socket transport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

NTSTATUS
RawIPStartup(VOID)
{
    return STATUS_SUCCESS;
}

NTSTATUS
RawIPShutdown(VOID)
{
    return STATUS_SUCCESS;
}

NTSTATUS
AddGenericHeaderIPv4(PADDRESS_FILE File, PIP_ADDRESS Remote, USHORT RemotePort, PIP_ADDRESS Local, USHORT LocalPort,
                     PIP_PACKET Packet, UINT Length, UINT Protocol, UINT Extra, PVOID *Transport)
{
    PIPv4_HEADER Header;
    UINT Available;

    ASSERT(Packet->NdisPacket);
    if (Length > MAXUSHORT - sizeof(*Header) || Extra > MAXUSHORT - sizeof(*Header) - Length ||
        Packet->TotalSize != sizeof(*Header) + Extra + Length)
        return STATUS_INVALID_BUFFER_SIZE;
    GetDataPtr(Packet->NdisPacket, 0, (PCHAR *)&Header, &Available);
    if (!Header || Available != Packet->TotalSize)
        return STATUS_INSUFFICIENT_RESOURCES;
    Packet->Header = Header;
    Packet->MappedHeader = TRUE;
    Packet->Type = IP_ADDRESS_V4;
    Packet->HeaderSize = sizeof(*Header);
    Packet->SrcAddr = *Local;
    Packet->DstAddr = *Remote;
    Packet->Position = sizeof(*Header) + Extra;
    Packet->Data = (PUCHAR)Header + Packet->Position;
    *Transport = Header + 1;
    Header->VerIHL = 0x45;
    Header->Tos = File->QosTos;
    Header->TotalLength = WH2N((USHORT)Packet->TotalSize);
    Header->Id = (USHORT)Random();
    Header->FlagsFragOfs = 0;
    Header->Ttl = (DN2H(Remote->Address.IPv4Address) >> 28) == 14 ? File->MulticastTTL : File->TTL;
    Header->Protocol = (UCHAR)Protocol;
    Header->Checksum = 0;
    Header->SrcAddr = Local->Address.IPv4Address;
    Header->DstAddr = Remote->Address.IPv4Address;
    return STATUS_SUCCESS;
}

NTSTATUS
BuildRawIpPacket(PADDRESS_FILE File, PIP_PACKET Packet, PIP_ADDRESS Remote, USHORT RemotePort,
                 PIP_ADDRESS Local, USHORT LocalPort, PCHAR Data, UINT Length)
{
    PIPv4_HEADER Header;
    UINT Options = File->IpOptionsSize;
    UINT Available;
    PVOID OptionData;
    NTSTATUS Status;

    IPInitializePacket(Packet, IP_ADDRESS_V4);
    if (Remote->Type != IP_ADDRESS_V4 || (Length && !Data) || Length > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;
    Packet->Flags = IP_PACKET_FLAG_RAW;
    if (File->HeaderIncl)
    {
        if (Length < sizeof(*Header))
            return STATUS_INVALID_PARAMETER;
        Status = AllocatePacketWithBuffer(&Packet->NdisPacket, Data, Length);
        if (!NT_SUCCESS(Status))
            return Status;
        GetDataPtr(Packet->NdisPacket, 0, (PCHAR *)&Header, &Available);
        if (!Header || Available != Length)
        {
            Packet->Free(Packet);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Packet->HeaderSize = (Header->VerIHL & 15) * 4;
        if ((Header->VerIHL >> 4) != 4 || Packet->HeaderSize < sizeof(*Header) ||
            Packet->HeaderSize > Length || (WN2H(Header->FlagsFragOfs) & IPv4_FRAGOFS_MASK) * 8 + Length > MAXUSHORT)
        {
            Packet->Free(Packet);
            return STATUS_INVALID_PARAMETER;
        }
        Packet->TotalSize = Length;
        Packet->Header = Header;
        Packet->MappedHeader = TRUE;
        Packet->Position = Packet->HeaderSize;
        Packet->Data = (PUCHAR)Header + Packet->Position;
        AddrInitIPv4(&Packet->SrcAddr, Header->SrcAddr);
        AddrInitIPv4(&Packet->DstAddr, Header->DstAddr);
        return STATUS_SUCCESS;
    }
    if ((Options & 3) || Options > sizeof(File->IpOptions) || Length > MAXUSHORT - sizeof(*Header) - Options)
        return STATUS_INVALID_BUFFER_SIZE;
    Packet->TotalSize = sizeof(*Header) + Length + Options;
    Status = AllocatePacketWithBuffer(&Packet->NdisPacket, NULL, Packet->TotalSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = AddGenericHeaderIPv4(File, Remote, RemotePort, Local, LocalPort, Packet, Length, File->Protocol, Options, &OptionData);
    if (!NT_SUCCESS(Status))
    {
        Packet->Free(Packet);
        return Status;
    }
    if (File->DF)
        ((PIPv4_HEADER)Packet->Header)->FlagsFragOfs = WH2N(IPv4_DF_MASK);
    if (Options)
    {
        Header = Packet->Header;
        Packet->HeaderSize += Options;
        Header->VerIHL = (UCHAR)(0x40 | (Packet->HeaderSize / 4));
        RtlCopyMemory(OptionData, File->IpOptions, Options);
    }
    if (Length)
        RtlCopyMemory(Packet->Data, Data, Length);
    return STATUS_SUCCESS;
}

static PNEIGHBOR_CACHE_ENTRY
SelectRoute(PADDRESS_FILE File, PIP_ADDRESS Local, PIP_ADDRESS Remote)
{
    PNEIGHBOR_CACHE_ENTRY Hop;
    PIP_INTERFACE Interface;
    ULONG Selector;

    ASSERT_TCPIP_OBJECT_LOCKED(File);
    if ((DN2H(Remote->Address.IPv4Address) >> 28) == 14)
    {
        Selector = File->MulticastInterface ? File->MulticastInterface : Local->Address.IPv4Address;
        return RouteGetMulticastRoute(Remote, Selector);
    }
    if (!File->UnicastInterface && AddrIsUnspecified(Local))
        return RouteGetRouteToDestination(Remote);
    Interface = File->UnicastInterface ? GetMulticastInterface(File->UnicastInterface) : AddrLocateInterface(Local);
    if (!Interface)
        return NULL;
    Hop = File->UnicastInterface ? RouteGetRouteOnInterface(Remote, Interface) : RouteGetRouteFromSource(Remote, Interface);
    IPDereferenceInterface(Interface);
    return Hop;
}

NTSTATUS
RawIPSendDatagram(PADDRESS_FILE File, PTDI_CONNECTION_INFORMATION Info, PCHAR Data, ULONG Size, PULONG Sent)
{
    PNEIGHBOR_CACHE_ENTRY Hop;
    IP_ADDRESS Remote, Local;
    USHORT Port;
    IP_PACKET Packet;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    *Sent = 0;
    if (!Info || !Info->RemoteAddress || Info->RemoteAddressLength < (LONG)sizeof(TA_IP_ADDRESS) ||
        ((PTRANSPORT_ADDRESS)Info->RemoteAddress)->Address[0].AddressType != TDI_ADDRESS_TYPE_IP)
        return STATUS_INVALID_ADDRESS;
    Status = AddrBuildAddress(Info->RemoteAddress, &Remote, &Port);
    if (!NT_SUCCESS(Status))
        return Status;
    LockObject(File);
    Local = File->Address;
    Hop = SelectRoute(File, &Local, &Remote);
    if (!Hop)
    {
        TCPIP_STATS_INC(IPSnmpStats.ipsi_outnoroutes);
        Status = File->UnicastInterface ? STATUS_INVALID_ADDRESS : STATUS_NETWORK_UNREACHABLE;
        UnlockObject(File);
        return Status;
    }
    if (AddrIsUnspecified(&Local))
        GetInterfaceSourceAddress(Hop->Interface, &Remote, &Hop->Address, &Local);
    if (File->DF && !File->HeaderIncl && File->Protocol == IPPROTO_ICMP &&
        Size + sizeof(IPv4_HEADER) + File->IpOptionsSize > Hop->Interface->MTU)
        Status = STATUS_BUFFER_OVERFLOW;
    else
        Status = BuildRawIpPacket(File, &Packet, &Remote, Port, &Local, File->Port, Data, Size);
    UnlockObject(File);
    if (NT_SUCCESS(Status))
    {
        Status = IPSendDatagram(&Packet, Hop);
        if (NT_SUCCESS(Status))
            *Sent = Size;
    }
    NBDereferenceNeighbor(Hop);
    return Status;
}

BOOLEAN
RawIpReceive(PIP_INTERFACE Interface, PIP_PACKET Packet)
{
    PIPv4_HEADER Header = Packet->Header;
    PADDRESS_FILE File;
    AF_SEARCH Search;
    BOOLEAN Delivered = FALSE;

    if (Packet->Type != IP_ADDRESS_V4 || !Header || Packet->HeaderSize > Packet->TotalSize)
        return FALSE;
    File = AddrSearchFirst(&Packet->DstAddr, 0, Header->Protocol, &Search);
    while (File)
    {
        DGDeliverData(File, &Packet->SrcAddr, &Packet->DstAddr, 0, 0, Packet, Packet->TotalSize, Interface->Index);
        Delivered = TRUE;
        DereferenceObject(File);
        File = AddrSearchNext(&Search);
    }
    return Delivered;
}
