/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ethernet ARP resolution and IPv4 address conflict detection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define IP4_ARP_LENGTH 28

static VOID
ArpComplete(PVOID Context, PNDIS_PACKET Packet, NDIS_STATUS Status)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Status);
    FreeNdisPacket(Packet);
}

static BOOLEAN
Emit(PIP_INTERFACE Interface, USHORT Operation, ULONG Source, ULONG Target, PVOID Destination)
{
    UCHAR Bytes[IP4_ARP_LENGTH] = {0, 1, 8, 0, 6, 4};
    PNDIS_PACKET Frame;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Interface->AddressLength != 6 || !Interface->Address || !ReadBooleanAcquire(&Interface->Registered))
        return FALSE;
    RtlCopyMemory(Bytes + 6, &Operation, 2);
    RtlCopyMemory(Bytes + 8, Interface->Address, 6);
    RtlCopyMemory(Bytes + 14, &Source, 4);
    if (Destination && Operation == ARP_OPCODE_REPLY)
        RtlCopyMemory(Bytes + 18, Destination, 6);
    RtlCopyMemory(Bytes + 24, &Target, 4);
    if (!NT_SUCCESS(AllocatePacketWithBuffer(&Frame, (PCHAR)Bytes, sizeof(Bytes))))
        return FALSE;
    PC(Frame)->DLComplete = ArpComplete;
    PC(Frame)->Context = NULL;
    Interface->Transmit(Interface->Context, Frame, 0, Destination, LAN_PROTO_ARP);
    return TRUE;
}

BOOLEAN
ARPTransmitDad(PIP_INTERFACE Interface, IPv4_RAW_ADDRESS Address, BOOLEAN Announce)
{
    return Emit(Interface, ARP_OPCODE_REQUEST, Announce ? Address : 0, Address, NULL);
}

BOOLEAN
ARPTransmit(PIP_ADDRESS Address, PVOID LinkAddress, PIP_INTERFACE Interface)
{
    IP_ADDRESS Source = {0};

    if (Address->Type != IP_ADDRESS_V4 || AddrIsUnspecified(Address))
        return FALSE;
    GetInterfaceSourceAddress(Interface, Address, NULL, &Source);
    return Emit(Interface, ARP_OPCODE_REQUEST, Source.Address.IPv4Address, Address->Address.IPv4Address, LinkAddress);
}

VOID
ARPReceive(PVOID Context, PIP_PACKET Packet)
{
    PIP_INTERFACE Interface = Context;
    IP_ADDRESS Sender = {0}, Target = {0};
    UCHAR Bytes[IP4_ARP_LENGTH];
    PNEIGHBOR_CACHE_ENTRY Neighbor;
    BOOLEAN Local;
    USHORT Operation;
    ULONG Source, Destination;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Interface->AddressLength != 6 || !Interface->Address || Packet->Position > Packet->TotalSize ||
        Packet->TotalSize - Packet->Position < sizeof(Bytes) ||
        CopyPacketToBuffer((PCHAR)Bytes, Packet->NdisPacket, Packet->Position, sizeof(Bytes)) != sizeof(Bytes))
        goto Done;
    RtlCopyMemory(&Operation, Bytes + 6, 2);
    if (Bytes[0] || Bytes[1] != 1 || Bytes[2] != 8 || Bytes[3] || Bytes[4] != 6 || Bytes[5] != 4 ||
        (Operation != ARP_OPCODE_REQUEST && Operation != ARP_OPCODE_REPLY) || (Bytes[8] & 1) ||
        RtlEqualMemory(Bytes + 8, Interface->Address, 6))
        goto Done;
    RtlCopyMemory(&Source, Bytes + 14, 4);
    RtlCopyMemory(&Destination, Bytes + 24, 4);
    NteDadConflict(Interface, Source, Destination, Bytes + 8);
    AddrInitIPv4(&Sender, Source);
    AddrInitIPv4(&Target, Destination);
    Local = IsInterfaceAddress(Interface, &Target);
    if (Source && (DN2H(Source) >> 28) < 14 && (DN2H(Source) >> 24) != 127 &&
        !IsInterfaceAddress(Interface, &Sender) && !IsInterfaceBroadcast(Interface, &Sender))
    {
        Neighbor = NBLocateNeighbor(&Sender, Interface);
        if (!Neighbor && Local)
            Neighbor = NBAddNeighbor(Interface, &Sender, Bytes + 8, 6, 0);
        if (Neighbor)
        {
            NBUpdateNeighbor(Neighbor, Bytes + 8, 0);
            NBDereferenceNeighbor(Neighbor);
        }
    }
    if (Local && Operation == ARP_OPCODE_REQUEST)
        Emit(Interface, ARP_OPCODE_REPLY, Destination, Source, Bytes + 8);
Done:
    Packet->Free(Packet);
}
