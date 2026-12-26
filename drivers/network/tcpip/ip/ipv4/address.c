/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network prefix operations and dual-stack transport addresses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#if DBG
PCHAR
AddrDescribe(PIP_ADDRESS Address, PCHAR Buffer)
{
    ip_addr_t Ip = {0};

    if (!Address)
        return "<null>";
    if (Address->Type == IP_ADDRESS_V4)
        ip_addr_set_ip4_u32_val(Ip, Address->Address.IPv4Address);
    else if (Address->Type == IP_ADDRESS_V6)
    {
        ip_addr_set_zero_ip6(&Ip);
        RtlCopyMemory(ip_2_ip6(&Ip)->addr, Address->Address.IPv6Address, sizeof(IPv6_RAW_ADDRESS));
    }
    else
        return "<invalid>";
    return ipaddr_ntoa_r(&Ip, Buffer, IPADDR_STRLEN_MAX);
}
#endif

ULONG
IPv4NToHl(ULONG Address)
{
    return DN2H(Address);
}

UINT
AddrCountPrefixBits(PIP_ADDRESS Mask)
{
    const UCHAR *Bytes = (const UCHAR *)&Mask->Address;
    UINT Count, Limit = Mask->Type == IP_ADDRESS_V6 ? 128 : 32;

    ASSERT(Mask->Type == IP_ADDRESS_V4 || Mask->Type == IP_ADDRESS_V6);
    for (Count = 0; Count < Limit; ++Count)
        if (!(Bytes[Count / 8] & (0x80 >> (Count % 8))))
            break;
    return Count;
}

VOID
AddrWidenAddress(PIP_ADDRESS Network, PIP_ADDRESS Source, PIP_ADDRESS Mask)
{
    UINT Index;

    ASSERT(Source->Type == Mask->Type);
    if (Source->Type == IP_ADDRESS_V4)
    {
        AddrInitIPv4(Network, Source->Address.IPv4Address & Mask->Address.IPv4Address);
        return;
    }
    ASSERT(Source->Type == IP_ADDRESS_V6);
    Network->Type = IP_ADDRESS_V6;
    Network->ScopeId = Source->ScopeId;
    for (Index = 0; Index < RTL_NUMBER_OF(Network->Address.IPv6Address); ++Index)
        Network->Address.IPv6Address[Index] = Source->Address.IPv6Address[Index] & Mask->Address.IPv6Address[Index];
}

VOID
IPAddressFree(PVOID Object)
{
    ExFreePoolWithTag(Object, IP_ADDRESS_TAG);
}

BOOLEAN
AddrIsUnspecified(PIP_ADDRESS Address)
{
    static const IPv6_RAW_ADDRESS Zero = {0};

    if (Address->Type == IP_ADDRESS_V4)
        return !Address->Address.IPv4Address;
    return Address->Type == IP_ADDRESS_V6 && RtlEqualMemory(Address->Address.IPv6Address, Zero, sizeof(Zero));
}

static NTSTATUS
DecodeAddress(PTA_ADDRESS Entry, PIP_ADDRESS Address, PUSHORT Port)
{
    if (Entry->AddressType == TDI_ADDRESS_TYPE_IP && Entry->AddressLength >= TDI_ADDRESS_LENGTH_IP)
    {
        TDI_ADDRESS_IP V4;

        RtlCopyMemory(&V4, Entry->Address, TDI_ADDRESS_LENGTH_IP);
        AddrInitIPv4(Address, V4.in_addr);
        *Port = V4.sin_port;
        return STATUS_SUCCESS;
    }
    if (Entry->AddressType == TDI_ADDRESS_TYPE_IP6 && Entry->AddressLength >= TDI_ADDRESS_LENGTH_IP6)
    {
        TDI_ADDRESS_IP6 V6;

        RtlCopyMemory(&V6, Entry->Address, TDI_ADDRESS_LENGTH_IP6);
        Address->Type = IP_ADDRESS_V6;
        Address->ScopeId = V6.sin6_scope_id;
        RtlCopyMemory(Address->Address.IPv6Address, V6.sin6_addr, sizeof(IPv6_RAW_ADDRESS));
        *Port = V6.sin6_port;
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_ADDRESS;
}

NTSTATUS
AddrGetAddress(PTRANSPORT_ADDRESS List, PIP_ADDRESS Address, PUSHORT Port)
{
    PTA_ADDRESS Entry;
    LONG Index;

    if (!List || !Address || !Port)
        return STATUS_INVALID_PARAMETER;
    Entry = List->Address;
    for (Index = 0; Index < List->TAAddressCount; ++Index)
    {
        if (NT_SUCCESS(DecodeAddress(Entry, Address, Port)))
            return STATUS_SUCCESS;
        Entry = (PTA_ADDRESS)(Entry->Address + Entry->AddressLength);
    }
    return STATUS_INVALID_ADDRESS;
}

NTSTATUS
AddrBuildAddress(PTRANSPORT_ADDRESS List, PIP_ADDRESS Address, PUSHORT Port)
{
    if (!List || List->TAAddressCount != 1)
        return STATUS_INVALID_ADDRESS;
    return DecodeAddress(List->Address, Address, Port);
}

NTSTATUS AddrBuildTransportAddress(
    PIP_ADDRESS Address,
    USHORT Port,
    PTRANSPORT_ADDRESS TransportAddress,
    ULONG TransportAddressLength)
{
    if (Address->Type == IP_ADDRESS_V6)
    {
        PTA_IP6_ADDRESS Ta6 = (PTA_IP6_ADDRESS)TransportAddress;

        if (TransportAddressLength < sizeof(TA_IP6_ADDRESS))
            return STATUS_BUFFER_TOO_SMALL;

        Ta6->TAAddressCount = 1;
        Ta6->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP6;
        Ta6->Address[0].AddressType = TDI_ADDRESS_TYPE_IP6;
        Ta6->Address[0].Address[0].sin6_port = Port;
        Ta6->Address[0].Address[0].sin6_flowinfo = 0;
        RtlCopyMemory(Ta6->Address[0].Address[0].sin6_addr,
                      Address->Address.IPv6Address,
                      sizeof(Ta6->Address[0].Address[0].sin6_addr));
        Ta6->Address[0].Address[0].sin6_scope_id = Address->ScopeId;
    }
    else
    {
        PTA_IP_ADDRESS Ta = (PTA_IP_ADDRESS)TransportAddress;

        if (TransportAddressLength < sizeof(TA_IP_ADDRESS))
            return STATUS_BUFFER_TOO_SMALL;

        Ta->TAAddressCount = 1;
        Ta->Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
        Ta->Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
        Ta->Address[0].Address[0].sin_port = Port;
        Ta->Address[0].Address[0].in_addr = Address->Address.IPv4Address;
        RtlZeroMemory(Ta->Address[0].Address[0].sin_zero,
                      sizeof(Ta->Address[0].Address[0].sin_zero));
    }

    return STATUS_SUCCESS;
}

INT
AddrCompare(PIP_ADDRESS Left, PIP_ADDRESS Right)
{
    INT Order;
    UINT Length;

    if (Left->Type != Right->Type)
        return Left->Type < Right->Type ? -1 : 1;
    Length = Left->Type == IP_ADDRESS_V4 ? sizeof(IPv4_RAW_ADDRESS) : sizeof(IPv6_RAW_ADDRESS);
    Order = memcmp(&Left->Address, &Right->Address, Length);
    if (Order || Left->Type == IP_ADDRESS_V4 || Left->ScopeId == Right->ScopeId)
        return Order;
    return Left->ScopeId < Right->ScopeId ? -1 : 1;
}

BOOLEAN
AddrIsEqual(PIP_ADDRESS Left, PIP_ADDRESS Right)
{
    return AddrCompare(Left, Right) == 0;
}

BOOLEAN
AddrIsEqualIPv4(PIP_ADDRESS Address, IPv4_RAW_ADDRESS Value)
{
    return Address->Type == IP_ADDRESS_V4 && Address->Address.IPv4Address == Value;
}

unsigned long NTAPI
inet_addr(const char *Text)
{
    ip4_addr_t Address;

    return Text && ip4addr_aton(Text, &Address) ? Address.addr : MAXULONG;
}
