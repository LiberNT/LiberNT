/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that an Ethernet adapter listens to the multicast groups TCP/IP joined on it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <winioctl.h>
#include <iphlpapi.h>
#include <ntddndis.h>
#include <stdio.h>
#include <stdlib.h>

#define MAC_BYTES 6

static const BYTE AllHostsMac[MAC_BYTES] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0x01 };

static BOOL
GroupMac(const SOCKADDR *Address, BYTE *Mac)
{
    const BYTE *Bytes;

    if (Address->sa_family == AF_INET)
    {
        Bytes = (const BYTE *)&((const SOCKADDR_IN *)Address)->sin_addr;
        Mac[0] = 0x01;
        Mac[1] = 0x00;
        Mac[2] = 0x5E;
        Mac[3] = Bytes[1] & 0x7F;
        Mac[4] = Bytes[2];
        Mac[5] = Bytes[3];
        return TRUE;
    }
    if (Address->sa_family == AF_INET6)
    {
        Bytes = (const BYTE *)&((const SOCKADDR_IN6 *)Address)->sin6_addr;
        Mac[0] = 0x33;
        Mac[1] = 0x33;
        memcpy(Mac + 2, Bytes + 12, 4);
        return TRUE;
    }
    return FALSE;
}

static VOID
CheckListed(PCSTR Name, const BYTE *List, DWORD Length, const BYTE *Mac)
{
    DWORD Offset;

    for (Offset = 0; Offset + MAC_BYTES <= Length; Offset += MAC_BYTES)
    {
        if (!memcmp(List + Offset, Mac, MAC_BYTES))
            break;
    }
    ok(Offset + MAC_BYTES <= Length, "%s does not listen to %02x-%02x-%02x-%02x-%02x-%02x\n", Name,
       Mac[0], Mac[1], Mac[2], Mac[3], Mac[4], Mac[5]);
}

static BOOL
CheckAdapter(const IP_ADAPTER_ADDRESSES *Adapter)
{
    CHAR Path[MAX_ADAPTER_NAME_LENGTH + 32];
    NDIS_OID Oid = OID_802_3_MULTICAST_LIST;
    const IP_ADAPTER_MULTICAST_ADDRESS *Group;
    BYTE List[256 * MAC_BYTES], Mac[MAC_BYTES];
    DWORD Returned = 0;
    HANDLE Device;
    BOOL Result;

    _snprintf(Path, sizeof(Path), "\\\\.\\GLOBALROOT\\Device\\%s", Adapter->AdapterName);
    Path[sizeof(Path) - 1] = 0;
    Device = CreateFileA(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device != INVALID_HANDLE_VALUE, "%s: CreateFile failed with %lu\n", Adapter->AdapterName, GetLastError());
    if (Device == INVALID_HANDLE_VALUE)
        return FALSE;

    Result = DeviceIoControl(Device, IOCTL_NDIS_QUERY_GLOBAL_STATS, &Oid, sizeof(Oid), List, sizeof(List),
                             &Returned, NULL);
    ok(Result, "%s: the multicast list query failed with %lu\n", Adapter->AdapterName, GetLastError());
    CloseHandle(Device);
    if (!Result)
        return TRUE;

    ok(Returned % MAC_BYTES == 0, "%s: returned %lu bytes\n", Adapter->AdapterName, Returned);
    CheckListed(Adapter->AdapterName, List, Returned, AllHostsMac);
    for (Group = Adapter->FirstMulticastAddress; Group; Group = Group->Next)
    {
        if (GroupMac(Group->Address.lpSockaddr, Mac))
            CheckListed(Adapter->AdapterName, List, Returned, Mac);
    }
    return TRUE;
}

START_TEST(AdapterMulticastList)
{
    const ULONG Flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_DNS_SERVER;
    IP_ADAPTER_ADDRESSES *Adapters, *Adapter;
    ULONG Size = 0, Tested = 0;
    DWORD Error;

    Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, NULL, &Size);
    if (Error != ERROR_BUFFER_OVERFLOW)
    {
        skip("no adapter (%lu)\n", Error);
        return;
    }
    Adapters = malloc(Size);
    if (!Adapters)
    {
        skip("out of memory\n");
        return;
    }
    Error = GetAdaptersAddresses(AF_UNSPEC, Flags, NULL, Adapters, &Size);
    ok(Error == NO_ERROR, "GetAdaptersAddresses returned %lu\n", Error);

    for (Adapter = (Error == NO_ERROR) ? Adapters : NULL; Adapter; Adapter = Adapter->Next)
    {
        if (Adapter->IfType == IF_TYPE_ETHERNET_CSMACD && Adapter->OperStatus == IfOperStatusUp && CheckAdapter(Adapter))
            Tested++;
    }

    if (!Tested)
        skip("no Ethernet adapter is up\n");
    free(Adapters);
}
