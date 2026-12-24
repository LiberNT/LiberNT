/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UDP ancillary message parsing and per-packet routing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "options.h"

static NTSTATUS UDPReadControlInt(
    const TDI_CMSGHDR *Header,
    ULONG DataLength,
    LONG Minimum,
    LONG Maximum,
    PLONG Value)
{
    if (DataLength < sizeof(*Value))
        return STATUS_INVALID_PARAMETER;
    RtlCopyMemory(Value, TDI_CMSG_DATA(Header), sizeof(*Value));
    if (*Value < Minimum || *Value > Maximum)
        return STATUS_INVALID_PARAMETER;
    return STATUS_SUCCESS;
}

NTSTATUS UDPParseSendControl(
    PTDI_CONNECTION_INFORMATION ConnInfo,
    BOOLEAN IgnorePktInfo,
    BOOLEAN Ipv6,
    PUDP_SEND_CONTROL Control)
{
    const UCHAR *Buffer = ConnInfo->Options;
    const TDI_CMSGHDR *Header, *SendMsgSize = NULL;
    ULONG Length, Offset, DataLength, Space, PktInfoLength;
    LONG Level = Ipv6 ? WS_IPPROTO_IPV6 : WS_IPPROTO_IP;
    NTSTATUS Status;
    LONG Value;

    C_ASSERT(WS_IP_PKTINFO == WS_IPV6_PKTINFO && WS_IP_HOPLIMIT == WS_IPV6_HOPLIMIT);
    C_ASSERT(WS_IP_ECN == WS_IPV6_ECN && WS_IP_DONTFRAGMENT == WS_IPV6_DONTFRAG);

    RtlZeroMemory(Control, sizeof(*Control));
    if (!Buffer || ConnInfo->OptionsLength <= 0)
        return STATUS_SUCCESS;

    PktInfoLength = Ipv6 ? sizeof(IPv6_RAW_ADDRESS) + sizeof(ULONG) : 2 * sizeof(ULONG);
    Length = (ULONG)ConnInfo->OptionsLength;
    for (Offset = 0; Length - Offset >= sizeof(TDI_CMSGHDR); Offset += Space)
    {
        Header = (const TDI_CMSGHDR *)(Buffer + Offset);
        ASSERT(((ULONG_PTR)Header & (TYPE_ALIGNMENT(TDI_CMSGHDR) - 1)) == 0);
        if (Header->cmsg_len < TDI_CMSG_LEN(0) || Header->cmsg_len > Length - Offset)
            return STATUS_INVALID_PARAMETER;
        Space = (ULONG)TDI_CMSGHDR_ALIGN(Header->cmsg_len);
        if (Space > Length - Offset)
            return STATUS_INVALID_PARAMETER;
        DataLength = (ULONG)(Header->cmsg_len - TDI_CMSG_LEN(0));
        Status = STATUS_SUCCESS;

        if (Header->cmsg_level == Level && Header->cmsg_type == WS_IP_PKTINFO)
        {
            if (!Control->PktInfo && !IgnorePktInfo)
            {
                if (DataLength < PktInfoLength)
                    return STATUS_INVALID_PARAMETER;
                if (Ipv6)
                {
                    Control->Source.Type = IP_ADDRESS_V6;
                    RtlCopyMemory(Control->Source.Address.IPv6Address, TDI_CMSG_DATA(Header), sizeof(IPv6_RAW_ADDRESS));
                }
                else
                {
                    RtlCopyMemory(&Value, TDI_CMSG_DATA(Header), sizeof(Value));
                    AddrInitIPv4(&Control->Source, (ULONG)Value);
                }
                RtlCopyMemory(&Control->InterfaceIndex, TDI_CMSG_DATA(Header) + PktInfoLength - sizeof(ULONG), sizeof(ULONG));
                Control->PktInfo = TRUE;
            }
        }
        else if (Header->cmsg_level == Level && Header->cmsg_type == WS_IP_HOPLIMIT)
        {
            if (!Control->HopLimit)
            {
                Status = UDPReadControlInt(Header, DataLength, 0, MAXUCHAR, &Value);
                if (!NT_SUCCESS(Status))
                    return Status;
                Control->Ttl = (UCHAR)Value;
                Control->HopLimit = TRUE;
            }
        }
        else if (Header->cmsg_level == Level && Header->cmsg_type == WS_IP_ECN)
        {
            Status = UDPReadControlInt(Header, DataLength, 0, 2, &Value);
            if (!NT_SUCCESS(Status))
                return Status;
            Control->Ecn = (UCHAR)Value;
        }
        else if (Header->cmsg_level == Level && Header->cmsg_type == WS_IP_DONTFRAGMENT)
        {
            Status = UDPReadControlInt(Header, DataLength, MINLONG, MAXLONG, &Value);
            if (!NT_SUCCESS(Status))
                return Status;
            Control->DontFragment = (Value != 0);
            Control->DontFragmentSet = TRUE;
        }
        else if (!Ipv6 && Header->cmsg_level == WS_IPPROTO_IP && Header->cmsg_type == WS_IP_TOS)
        {
            Status = UDPReadControlInt(Header, DataLength, MINLONG, MAXLONG, &Value);
        }
        else if (Header->cmsg_level == WS_IPPROTO_UDP && Header->cmsg_type == WS_UDP_SEND_MSG_SIZE)
        {
            SendMsgSize = Header;
        }
        else
        {
            return STATUS_INVALID_PARAMETER;
        }

        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (SendMsgSize)
    {
        if (SendMsgSize->cmsg_len != TDI_CMSG_LEN(sizeof(ULONG)))
            return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(&Control->SendMsgSize, TDI_CMSG_DATA(SendMsgSize), sizeof(ULONG));
        if (Control->SendMsgSize > (Ipv6 ? UDP_MAX_SEND_MSG_SIZE6 : UDP_MAX_SEND_MSG_SIZE))
            return STATUS_INVALID_PARAMETER;
        Control->SendMsgSizeSet = TRUE;
    }

    ASSERT(Control->Ecn <= 2);
    ASSERT(!Control->PktInfo || Control->Source.Type == (Ipv6 ? IP_ADDRESS_V6 : IP_ADDRESS_V4));
    return STATUS_SUCCESS;
}

static BOOLEAN UDPIsLoopbackAddress(
    PIP_ADDRESS Address)
{
    return Address->Type == IP_ADDRESS_V4 && (DN2H(Address->Address.IPv4Address) >> 24) == 127;
}

static NTSTATUS UDPRoutePktInfoOnInterface(
    const UDP_SEND_CONTROL *Control,
    ULONG MulticastSelector,
    ULONG Flow,
    PIP_ADDRESS RemoteAddress,
    BOOLEAN IsMulticast,
    BOOLEAN IsBroadcast,
    PIP_INTERFACE Interface,
    PNEIGHBOR_CACHE_ENTRY *Route)
{
    PIP_INTERFACE Selected;
    PNEIGHBOR_CACHE_ENTRY NCE;

    ASSERT(!(IsMulticast && IsBroadcast));

    if (IsMulticast)
    {
        if (!Control->InterfaceIndex && MulticastSelector)
        {
            Selected = GetMulticastInterface(MulticastSelector);
            if (Selected)
                IPDereferenceInterface(Selected);
            if (Selected != Interface)
                return STATUS_INVALID_ADDRESS;
        }
        NCE = RouteGetMulticastRouteOnInterface(RemoteAddress, Interface);
        if (!NCE)
            return STATUS_NETWORK_UNREACHABLE;
        *Route = NCE;
        return STATUS_SUCCESS;
    }

    if (IsBroadcast)
    {
        NCE = RouteIPv4(RemoteAddress, Interface, Flow);
        if (!NCE)
            return STATUS_NETWORK_UNREACHABLE;
        *Route = NCE;
        return STATUS_SUCCESS;
    }

    NCE = RouteIPv4(RemoteAddress, NULL, Flow);
    if (!NCE)
        return STATUS_INVALID_ADDRESS;

    if (UDPIsLoopbackAddress(RemoteAddress) != (Interface == Loopback))
    {
        NBDereferenceNeighbor(NCE);
        return Interface == Loopback ? STATUS_NETWORK_UNREACHABLE : STATUS_INVALID_ADDRESS;
    }

    if (Interface != Loopback && NCE->Interface != Interface)
    {
        Selected = IPLocateUnicastInterface(RemoteAddress);
        if (Selected)
            IPDereferenceInterface(Selected);
        if (Selected != Interface)
        {
            NBDereferenceNeighbor(NCE);
            NCE = RouteIPv4(RemoteAddress, Interface, Flow);
            if (!NCE)
                return STATUS_NETWORK_UNREACHABLE;
        }
    }

    *Route = NCE;
    return STATUS_SUCCESS;
}

NTSTATUS UDPRoutePktInfo(
    const UDP_SEND_CONTROL *Control,
    ULONG MulticastSelector,
    ULONG Flow,
    PIP_ADDRESS RemoteAddress,
    BOOLEAN IsMulticast,
    BOOLEAN IsBroadcast,
    PIP_ADDRESS LocalAddress,
    PNEIGHBOR_CACHE_ENTRY *Route)
{
    PIP_INTERFACE Interface;
    PNEIGHBOR_CACHE_ENTRY NCE;
    NTSTATUS Status;

    Status = UDPLocatePktInfoInterface(Control, &Interface);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Interface)
    {
        Status = UDPRoutePktInfoOnInterface(Control, MulticastSelector, Flow, RemoteAddress, IsMulticast, IsBroadcast, Interface, &NCE);
        IPDereferenceInterface(Interface);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else
    {
        ASSERT(Control->Source.Address.IPv4Address == 0 && Control->InterfaceIndex == 0);
        if (IsMulticast)
            NCE = RouteGetMulticastRoute(RemoteAddress, MulticastSelector);
        else
            NCE = RouteIPv4(RemoteAddress, NULL, Flow);
        if (!NCE)
            return STATUS_NETWORK_UNREACHABLE;
    }

    ASSERT(NCE != NULL);
    *LocalAddress = Control->Source;
    *Route = NCE;
    return STATUS_SUCCESS;
}
