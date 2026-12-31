/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Apply a route change to one IPv4 interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define IP_ROUTE_TYPE_ADD 3
#define IP_ROUTE_TYPE_DEL 2

TDI_STATUS
InfoTdiSetRoute(PIP_INTERFACE Interface, PVOID Buffer, UINT BufferSize)
{
    IPROUTE_ENTRY Change;
    IP_ADDRESS Network, Mask, NextHop;

    if (!Interface || Interface == Loopback || !Buffer || BufferSize < sizeof(Change))
        return TDI_INVALID_PARAMETER;
    RtlCopyMemory(&Change, Buffer, sizeof(Change));
    AddrInitIPv4(&Network, Change.Dest);
    AddrInitIPv4(&Mask, Change.Mask);
    AddrInitIPv4(&NextHop, Change.Gw);
    switch (Change.Type)
    {
        case IP_ROUTE_TYPE_ADD:
            return RouterCreateRoute(&Network, &Mask, &NextHop, Interface, Change.Metric1);
        case IP_ROUTE_TYPE_DEL:
            return RouterRemoveRoute(Interface, &Network, &Mask, &NextHop);
        default:
            return TDI_INVALID_REQUEST;
    }
}
