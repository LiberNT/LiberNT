/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Selecting the interface of a socket by its index, with and without an address on it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ws2_32.h"
#include <iphlpapi.h>
#include <netioapi.h>

static BOOL
HasUsableAddress(const MIB_UNICASTIPADDRESS_TABLE *Table, NET_IFINDEX Index)
{
    ULONG i;

    for (i = 0; i < Table->NumEntries; i++)
    {
        if (Table->Table[i].InterfaceIndex == Index && Table->Table[i].DadState == IpDadStatePreferred)
            return TRUE;
    }
    return FALSE;
}

static void
CheckIndex(NET_IFINDEX Index, int Expected)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    DWORD Value = htonl(Index);
    int Length = sizeof(Value), Error;

    ok(Socket != INVALID_SOCKET, "Interface %lu: no socket, error %d\n", Index, WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return;

    Error = setsockopt(Socket, IPPROTO_IP, IP_UNICAST_IF, (const char *)&Value, sizeof(Value)) ? WSAGetLastError() : 0;
    ok(Error == Expected, "Interface %lu: error %d, expected %d\n", Index, Error, Expected);

    Value = 0xdeadbeef;
    Error = getsockopt(Socket, IPPROTO_IP, IP_UNICAST_IF, (char *)&Value, &Length) ? WSAGetLastError() : 0;
    ok(!Error, "Interface %lu: the option cannot be read, error %d\n", Index, Error);
    ok(Value == (Expected ? 0 : Index), "Interface %lu: the option is %#lx\n", Index, Value);
    closesocket(Socket);
}

START_TEST(UnicastInterface)
{
    PMIB_UNICASTIPADDRESS_TABLE Addresses = NULL;
    PMIB_IPINTERFACE_TABLE Interfaces = NULL;
    ULONG i, Without = 0;
    WSADATA Data;
    int Error;

    Error = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Error, "WSAStartup failed: %d\n", Error);
    if (Error)
        return;

    Error = GetIpInterfaceTable(AF_INET, &Interfaces);
    ok(!Error, "GetIpInterfaceTable failed: %d\n", Error);
    Error = GetUnicastIpAddressTable(AF_INET, &Addresses);
    ok(!Error, "GetUnicastIpAddressTable failed: %d\n", Error);
    if (Interfaces && Addresses)
    {
        for (i = 0; i < Interfaces->NumEntries; i++)
        {
            const NET_IFINDEX Index = Interfaces->Table[i].InterfaceIndex;

            if (!HasUsableAddress(Addresses, Index))
                Without++;
            CheckIndex(Index, NO_ERROR);
        }
        trace("%lu interfaces, %lu without a usable address\n", Interfaces->NumEntries, Without);
        if (!Without)
            skip("Every interface has a usable address\n");
    }
    CheckIndex(0xffffff, WSAEINVAL);

    if (Addresses)
        FreeMibTable(Addresses);
    if (Interfaces)
        FreeMibTable(Interfaces);
    WSACleanup();
}
