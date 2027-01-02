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
        if (Table->Table[i].InterfaceIndex == Index &&
            (Table->Table[i].DadState == IpDadStatePreferred || Table->Table[i].DadState == IpDadStateDeprecated))
            return TRUE;
    }
    return FALSE;
}

static ULONG
CountWithoutAddress(const MIB_IPINTERFACE_TABLE *Interfaces, const MIB_UNICASTIPADDRESS_TABLE *Addresses)
{
    ULONG i, Without = 0;

    for (i = 0; i < Interfaces->NumEntries; i++)
    {
        if (!HasUsableAddress(Addresses, Interfaces->Table[i].InterfaceIndex))
            Without++;
    }
    return Without;
}

static void
CheckCount(void)
{
    static const struct
    {
        ULONG Rows;
        NET_IFINDEX Index;
        NL_DAD_STATE State;
        ULONG Without;
    } Cases[] =
    {
        { 0, 4, IpDadStateInvalid, 1 },
        { 1, 4, IpDadStateInvalid, 1 },
        { 1, 4, IpDadStateTentative, 1 },
        { 1, 4, IpDadStateDuplicate, 1 },
        { 1, 4, IpDadStateDeprecated, 0 },
        { 1, 4, IpDadStatePreferred, 0 },
        { 1, 5, IpDadStatePreferred, 1 },
    };
    MIB_UNICASTIPADDRESS_TABLE Addresses;
    MIB_IPINTERFACE_TABLE Interfaces;
    ULONG i, Without;

    ZeroMemory(&Interfaces, sizeof(Interfaces));
    Interfaces.NumEntries = 1;
    Interfaces.Table[0].InterfaceIndex = 4;
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        ZeroMemory(&Addresses, sizeof(Addresses));
        Addresses.NumEntries = Cases[i].Rows;
        Addresses.Table[0].InterfaceIndex = Cases[i].Index;
        Addresses.Table[0].DadState = Cases[i].State;
        Without = CountWithoutAddress(&Interfaces, &Addresses);
        ok(Without == Cases[i].Without, "Case %lu: %lu without a usable address, expected %lu\n", i, Without, Cases[i].Without);
    }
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
    ULONG i, Without;
    WSADATA Data;
    int Error;

    CheckCount();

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
            CheckIndex(Interfaces->Table[i].InterfaceIndex, NO_ERROR);
        }
        Without = CountWithoutAddress(Interfaces, Addresses);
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
