/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare IPv4 route preference across two Ethernet gateways
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <netioapi.h>

static void CheckPair(MIB_IPFORWARD_ROW2 Routes[2], DWORD Destination, const DWORD Sources[2], unsigned int Expected)
{
    DWORD Error, i;
    MIB_IPFORWARDROW Best;

    for (i = 0; i < 2; ++i)
    {
        Error = CreateIpForwardEntry2(&Routes[i]);
        if (Error)
        {
            if (Error == ERROR_OBJECT_ALREADY_EXISTS || Error == ERROR_ACCESS_DENIED)
                skip("Two unused test routes and elevation are required, create returned %lu\n", Error);
            else
                ok(FALSE, "Creating test route %lu returned %lu\n", i, Error);
            break;
        }
    }
    if (i == 2)
    {
        Error = GetBestRoute(Destination, 0, &Best);
        ok(Error == NO_ERROR, "GetBestRoute returned %lu\n", Error);
        if (!Error)
        {
            if (Expected == 2) Expected = Best.dwForwardIfIndex == Routes[1].InterfaceIndex;
            ok(Best.dwForwardIfIndex == Routes[Expected].InterfaceIndex,
               "Selected interface %lu, expected %lu\n", Best.dwForwardIfIndex, Routes[Expected].InterfaceIndex);
            ok(Best.dwForwardNextHop == Routes[Expected].NextHop.Ipv4.sin_addr.s_addr,
               "Selected gateway %#lx, expected %#lx\n",
               Best.dwForwardNextHop, Routes[Expected].NextHop.Ipv4.sin_addr.s_addr);
        }
        for (DWORD j = 0; j < 2; ++j)
        {
            Error = GetBestRoute(Destination, Sources[j], &Best);
            ok(Error == NO_ERROR && Best.dwForwardIfIndex == Routes[j].InterfaceIndex,
               "Source %#lx selected interface %lu, expected %lu, status %lu\n",
               Sources[j], Error ? 0 : Best.dwForwardIfIndex, Routes[j].InterfaceIndex, Error);
        }
    }
    while (i)
    {
        Error = DeleteIpForwardEntry2(&Routes[--i]);
        ok(Error == NO_ERROR, "Test route cleanup returned %lu\n", Error);
    }
}

START_TEST(GetBestRoute)
{
    MIB_IPFORWARD_ROW2 Routes[2];
    PMIB_IPFORWARD_TABLE2 Table;
    PMIB_UNICASTIPADDRESS_TABLE Addresses;
    DWORD Sources[2] = {0};
    MIB_IPINTERFACE_ROW Iface = {0};
    DWORD i, Count = 0, Cost[2], Base, Error;
    DWORD Destination = inet_addr("198.51.100.239");
    WCHAR Enabled[2];

    /* Unassigned source addresses from the documentation ranges (RFC 5737):
     * they cannot be assigned on any test host.  Windows 11 returns
     * ERROR_NOT_FOUND and leaves the output row completely unchanged. */
    {
        DWORD Bogus[2];
        MIB_IPFORWARDROW Best;
        DWORD Error;
        int k;

        Bogus[0] = inet_addr("203.0.113.77");
        Bogus[1] = inet_addr("198.51.100.5");
        for (k = 0; k < 2; ++k)
        {
            memset(&Best, 0xAA, sizeof(Best));
            Error = GetBestRoute(Destination, Bogus[k], &Best);
            ok(Error == ERROR_NOT_FOUND,
               "Unassigned source %#lx returned %lu\n", Bogus[k], Error);
            ok(Best.dwForwardDest == 0xAAAAAAAA && Best.dwForwardIfIndex == 0xAAAAAAAA,
               "Output row modified on ERROR_NOT_FOUND: dest %#lx ifindex %lu\n",
               Best.dwForwardDest, Best.dwForwardIfIndex);
        }
    }

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_TWO_GATEWAYS", Enabled, ARRAYSIZE(Enabled)) != 1 || Enabled[0] != L'1')
    {
        skip("Set LIBERNT_TEST_TWO_GATEWAYS=1 on a disposable two-gateway IPv4 fixture\n");
        return;
    }
    Error = GetIpForwardTable2(AF_INET, &Table);
    ok(Error == NO_ERROR, "IPv4 route enumeration returned %lu\n", Error);
    if (Error) return;
    for (i = 0; i < Table->NumEntries && Count < 2; ++i)
    {
        const MIB_IPFORWARD_ROW2 *Entry = &Table->Table[i];
        if (Entry->DestinationPrefix.PrefixLength || !Entry->NextHop.Ipv4.sin_addr.s_addr ||
            (Count && Entry->InterfaceIndex == Routes[0].InterfaceIndex))
            continue;
        Iface.Family = AF_INET;
        Iface.InterfaceLuid.Value = 0;
        Iface.InterfaceIndex = Entry->InterfaceIndex;
        if (GetIpInterfaceEntry(&Iface)) continue;
        Cost[Count] = Iface.Metric;
        InitializeIpForwardEntry(&Routes[Count]);
        Routes[Count].InterfaceIndex = Entry->InterfaceIndex;
        Routes[Count].NextHop = Entry->NextHop;
        Routes[Count].DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
        Routes[Count].DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = Destination;
        Routes[Count].DestinationPrefix.PrefixLength = 32;
        ++Count;
    }
    FreeMibTable(Table);
    if (Count != 2)
    {
        skip("Two distinct IPv4 default gateways are required\n");
        return;
    }

    Error = GetUnicastIpAddressTable(AF_INET, &Addresses);
    ok(Error == NO_ERROR, "Enumerating source addresses returned %lu\n", Error);
    if (Error) return;
    for (i = 0; i < Addresses->NumEntries; ++i)
        for (DWORD j = 0; j < 2; ++j)
            if (Addresses->Table[i].InterfaceIndex == Routes[j].InterfaceIndex && !Sources[j])
                Sources[j] = Addresses->Table[i].Address.Ipv4.sin_addr.s_addr;
    FreeMibTable(Addresses);
    if (!Sources[0] || !Sources[1])
    {
        skip("Both gateways require a local source address\n");
        return;
    }

    Base = max(Cost[0], Cost[1]);
    if (Base > MAXDWORD - 100) return;
    for (i = 0; i < 2; ++i)
    {
        Routes[i].Metric = Base - Cost[i] + 1;
        Routes[1 - i].Metric = Base - Cost[1 - i] + 100;
        CheckPair(Routes, Destination, Sources, i);
    }
    Routes[0].Metric = Base - Cost[0] + 10;
    Routes[1].Metric = Base - Cost[1] + 10;
    CheckPair(Routes, Destination, Sources, 2);

    Routes[0].DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = inet_addr("198.51.100.128");
    Routes[0].DestinationPrefix.PrefixLength = 25;
    Routes[0].Metric = Base - Cost[0] + 100;
    Routes[1].DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = inet_addr("198.51.100.0");
    Routes[1].DestinationPrefix.PrefixLength = 24;
    Routes[1].Metric = Base - Cost[1] + 1;
    CheckPair(Routes, Destination, Sources, 0);

    Routes[0].DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = Destination;
    Routes[0].DestinationPrefix.PrefixLength = 32;
    Routes[0].NextHop.Ipv4.sin_addr.s_addr = INADDR_ANY;
    CheckPair(Routes, Destination, Sources, 0);
}
