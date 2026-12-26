/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that GetAdaptersAddresses lists only default gateways
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

static
ULONG
CountGateways(
    _In_ NET_IFINDEX IfIndex,
    _In_ const SOCKADDR_INET *Address,
    _Out_ PULONG Total)
{
    PIP_ADAPTER_ADDRESSES List = NULL, Adapter;
    PIP_ADAPTER_GATEWAY_ADDRESS Gateway;
    ULONG Size = 16384, Count = 0, Error;

    *Total = 0;
    for (;;)
    {
        List = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!List)
            return 0;
        Error = GetAdaptersAddresses(Address->si_family, GAA_FLAG_INCLUDE_GATEWAYS, NULL, List, &Size);
        if (Error != ERROR_BUFFER_OVERFLOW)
            break;
        HeapFree(GetProcessHeap(), 0, List);
    }
    ok(Error == ERROR_SUCCESS, "GetAdaptersAddresses returned %lu\n", Error);

    for (Adapter = (Error == ERROR_SUCCESS) ? List : NULL; Adapter; Adapter = Adapter->Next)
    {
        if ((Address->si_family == AF_INET ? Adapter->IfIndex : Adapter->Ipv6IfIndex) != IfIndex)
            continue;
        for (Gateway = Adapter->FirstGatewayAddress; Gateway; Gateway = Gateway->Next)
        {
            const SOCKADDR_INET *Listed = (const SOCKADDR_INET *)Gateway->Address.lpSockaddr;

            (*Total)++;
            if (Listed->si_family != Address->si_family)
                continue;
            if (Listed->si_family == AF_INET)
                Count += Listed->Ipv4.sin_addr.s_addr == Address->Ipv4.sin_addr.s_addr;
            else
                Count += !memcmp(&Listed->Ipv6.sin6_addr, &Address->Ipv6.sin6_addr, sizeof(IN6_ADDR));
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Count;
}

static
NET_IFINDEX
FindIpv6Interface(VOID)
{
    PIP_ADAPTER_ADDRESSES List = NULL, Adapter;
    NET_IFINDEX IfIndex = 0;
    ULONG Size = 16384, Error;

    for (;;)
    {
        List = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!List)
            return 0;
        Error = GetAdaptersAddresses(AF_INET6, 0, NULL, List, &Size);
        if (Error != ERROR_BUFFER_OVERFLOW)
            break;
        HeapFree(GetProcessHeap(), 0, List);
    }
    ok(Error == ERROR_SUCCESS || Error == ERROR_NO_DATA, "GetAdaptersAddresses returned %lu\n", Error);

    for (Adapter = (Error == ERROR_SUCCESS) ? List : NULL; Adapter && !IfIndex; Adapter = Adapter->Next)
    {
        if (Adapter->OperStatus == IfOperStatusUp && Adapter->IfType != IF_TYPE_SOFTWARE_LOOPBACK &&
            Adapter->IfType != IF_TYPE_TUNNEL && Adapter->FirstUnicastAddress)
        {
            IfIndex = Adapter->Ipv6IfIndex;
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return IfIndex;
}

START_TEST(AdapterGatewaysIpv6)
{
    static const IN6_ADDR Host = { { { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02, 0x41 } } };
    static const IN6_ADDR Router = { { { 0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02, 0x41 } } };
    NET_IFINDEX IfIndex;
    MIB_IPFORWARD_ROW2 Route;
    ULONG Before, After, TotalBefore, TotalAfter;
    DWORD Error;

    IfIndex = FindIpv6Interface();
    if (!IfIndex)
    {
        skip("A connected interface with an IPv6 address is required\n");
        return;
    }

    InitializeIpForwardEntry(&Route);
    Route.InterfaceIndex = IfIndex;
    Route.DestinationPrefix.Prefix.si_family = AF_INET6;
    Route.DestinationPrefix.Prefix.Ipv6.sin6_addr = Host;
    Route.DestinationPrefix.PrefixLength = 128;
    Route.NextHop.si_family = AF_INET6;
    Route.NextHop.Ipv6.sin6_addr = Router;
    Route.Protocol = MIB_IPPROTO_NETMGMT;
    Route.Metric = 5000;

    Before = CountGateways(IfIndex, &Route.NextHop, &TotalBefore);
    ok(Before == 0, "The IPv6 router is listed %lu times without a route\n", Before);

    Error = CreateIpForwardEntry2(&Route);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Changing IPv6 routes requires elevation\n");
        return;
    }
    ok(Error == NO_ERROR, "Creating the IPv6 host route returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    After = CountGateways(IfIndex, &Route.NextHop, &TotalAfter);
    ok(After == 0, "With an IPv6 host route through it, the router is listed %lu times\n", After);
    ok(TotalAfter == TotalBefore, "The adapter lists %lu IPv6 gateways with the host route, %lu before\n", TotalAfter,
       TotalBefore);
    Error = DeleteIpForwardEntry2(&Route);
    ok(Error == NO_ERROR, "Deleting the IPv6 host route returned %lu\n", Error);

    ZeroMemory(&Route.DestinationPrefix.Prefix.Ipv6.sin6_addr, sizeof(IN6_ADDR));
    Route.DestinationPrefix.PrefixLength = 0;
    Error = CreateIpForwardEntry2(&Route);
    ok(Error == NO_ERROR, "Creating the IPv6 default route returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    After = CountGateways(IfIndex, &Route.NextHop, &TotalAfter);
    ok(After == 1, "With an IPv6 default route through it, the router is listed %lu times\n", After);
    ok(TotalAfter == TotalBefore + 1, "The adapter lists %lu IPv6 gateways with the default route, %lu before\n",
       TotalAfter, TotalBefore);
    Error = DeleteIpForwardEntry2(&Route);
    ok(Error == NO_ERROR, "Deleting the IPv6 default route returned %lu\n", Error);
}

START_TEST(AdapterGateways)
{
    MIB_IPFORWARDROW Best, Route = { 0 };
    SOCKADDR_INET Gateway = { { 0 } };
    DWORD Destination = inet_addr("198.51.100.241");
    ULONG Before, After, TotalBefore, TotalAfter;
    DWORD Error;

    Error = GetBestRoute(Destination, 0, &Best);
    if (Error != NO_ERROR || Best.dwForwardDest != 0 || Best.dwForwardMask != 0 || !Best.dwForwardNextHop)
    {
        skip("A default IPv4 route through a gateway is required\n");
        return;
    }

    Gateway.Ipv4.sin_family = AF_INET;
    Gateway.Ipv4.sin_addr.s_addr = Best.dwForwardNextHop;
    Before = CountGateways(Best.dwForwardIfIndex, &Gateway, &TotalBefore);
    ok(Before == 1, "The default gateway is listed %lu times\n", Before);

    Route.dwForwardDest = Destination;
    Route.dwForwardMask = INADDR_NONE;
    Route.dwForwardIfIndex = Best.dwForwardIfIndex;
    Route.dwForwardNextHop = Best.dwForwardNextHop;
    Route.dwForwardProto = MIB_IPPROTO_NETMGMT;
    Route.dwForwardType = MIB_IPROUTE_TYPE_INDIRECT;
    Route.dwForwardMetric1 = Best.dwForwardMetric1;
    Error = CreateIpForwardEntry(&Route);
    if (Error == ERROR_ACCESS_DENIED)
    {
        skip("Changing IPv4 routes requires elevation\n");
        return;
    }
    ok(Error == NO_ERROR, "Creating the host route returned %lu\n", Error);
    if (Error != NO_ERROR)
        return;

    After = CountGateways(Best.dwForwardIfIndex, &Gateway, &TotalAfter);
    ok(After == Before, "With a host route through it, the gateway is listed %lu times, %lu before\n", After, Before);
    ok(TotalAfter == TotalBefore, "The adapter lists %lu gateways with the host route, %lu before\n", TotalAfter,
       TotalBefore);

    Error = DeleteIpForwardEntry(&Route);
    ok(Error == NO_ERROR, "Deleting the host route returned %lu\n", Error);
}
