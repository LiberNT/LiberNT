/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that GetAdaptersAddresses lists only default gateways
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>

static
ULONG
CountGateways(
    _In_ NET_IFINDEX IfIndex,
    _In_ DWORD Address,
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
        Error = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, NULL, List, &Size);
        if (Error != ERROR_BUFFER_OVERFLOW)
            break;
        HeapFree(GetProcessHeap(), 0, List);
    }
    ok(Error == ERROR_SUCCESS, "GetAdaptersAddresses returned %lu\n", Error);

    for (Adapter = (Error == ERROR_SUCCESS) ? List : NULL; Adapter; Adapter = Adapter->Next)
    {
        if (Adapter->IfIndex != IfIndex)
            continue;
        for (Gateway = Adapter->FirstGatewayAddress; Gateway; Gateway = Gateway->Next)
        {
            const SOCKADDR_IN *Ipv4 = (const SOCKADDR_IN *)Gateway->Address.lpSockaddr;

            (*Total)++;
            if (Ipv4->sin_family == AF_INET && Ipv4->sin_addr.s_addr == Address)
                Count++;
        }
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Count;
}

START_TEST(AdapterGateways)
{
    MIB_IPFORWARDROW Best, Route = { 0 };
    DWORD Destination = inet_addr("198.51.100.241");
    ULONG Before, After, TotalBefore, TotalAfter;
    DWORD Error;

    Error = GetBestRoute(Destination, 0, &Best);
    if (Error != NO_ERROR || Best.dwForwardDest != 0 || Best.dwForwardMask != 0 || !Best.dwForwardNextHop)
    {
        skip("A default IPv4 route through a gateway is required\n");
        return;
    }

    Before = CountGateways(Best.dwForwardIfIndex, Best.dwForwardNextHop, &TotalBefore);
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

    After = CountGateways(Best.dwForwardIfIndex, Best.dwForwardNextHop, &TotalAfter);
    ok(After == Before, "With a host route through it, the gateway is listed %lu times, %lu before\n", After, Before);
    ok(TotalAfter == TotalBefore, "The adapter lists %lu gateways with the host route, %lu before\n", TotalAfter,
       TotalBefore);

    Error = DeleteIpForwardEntry(&Route);
    ok(Error == NO_ERROR, "Deleting the host route returned %lu\n", Error);
}
