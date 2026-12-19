/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that an Ethernet adapter TCP/IP is bound to keeps broadcast and multicast frames
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <winioctl.h>
#include <iphlpapi.h>
#include <ntddndis.h>
#include <stdio.h>
#include <stdlib.h>

/* Every protocol bound to an adapter sets its own packet filter and the
 * miniport receives what any of them asked for: a protocol that only wants
 * directed frames does not take the broadcasts and multicasts TCP/IP needs for
 * DHCP, ARP and IPv6 neighbor discovery. */
START_TEST(AdapterPacketFilter)
{
    IP_ADAPTER_ADDRESSES *Adapters, *Adapter;
    ULONG Size = 0, Tested = 0;
    DWORD Error;

    Error = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                 NULL, NULL, &Size);
    if (Error != ERROR_BUFFER_OVERFLOW)
    {
        skip("no IPv4 adapter (%lu)\n", Error);
        return;
    }
    Adapters = malloc(Size);
    if (!Adapters)
    {
        skip("out of memory\n");
        return;
    }
    Error = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                 NULL, Adapters, &Size);
    ok(Error == NO_ERROR, "GetAdaptersAddresses returned %lu\n", Error);

    for (Adapter = (Error == NO_ERROR) ? Adapters : NULL; Adapter; Adapter = Adapter->Next)
    {
        CHAR Path[MAX_ADAPTER_NAME_LENGTH + 32];
        NDIS_OID Oid = OID_GEN_CURRENT_PACKET_FILTER;
        ULONG Filter = 0;
        DWORD Returned = 0;
        HANDLE Device;
        BOOL Result;

        if (Adapter->IfType != IF_TYPE_ETHERNET_CSMACD || Adapter->OperStatus != IfOperStatusUp)
            continue;

        _snprintf(Path, sizeof(Path), "\\\\.\\GLOBALROOT\\Device\\%s", Adapter->AdapterName);
        Path[sizeof(Path) - 1] = 0;
        Device = CreateFileA(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        ok(Device != INVALID_HANDLE_VALUE, "%s: CreateFile failed with %lu\n", Adapter->AdapterName, GetLastError());
        if (Device == INVALID_HANDLE_VALUE)
            continue;

        Result = DeviceIoControl(Device, IOCTL_NDIS_QUERY_GLOBAL_STATS, &Oid, sizeof(Oid),
                                 &Filter, sizeof(Filter), &Returned, NULL);
        ok(Result, "%s: the packet filter query failed with %lu\n", Adapter->AdapterName, GetLastError());
        if (Result)
        {
            ok(Returned == sizeof(Filter), "%s: returned %lu bytes\n", Adapter->AdapterName, Returned);
            ok(Filter & NDIS_PACKET_TYPE_DIRECTED, "%s: packet filter 0x%lx lacks directed frames\n",
               Adapter->AdapterName, Filter);
            ok(Filter & NDIS_PACKET_TYPE_BROADCAST, "%s: packet filter 0x%lx lacks broadcast frames\n",
               Adapter->AdapterName, Filter);
            ok(Filter & NDIS_PACKET_TYPE_MULTICAST, "%s: packet filter 0x%lx lacks multicast frames\n",
               Adapter->AdapterName, Filter);
            Tested++;
        }
        CloseHandle(Device);
    }

    if (!Tested)
        skip("no Ethernet adapter is up\n");
    free(Adapters);
}
