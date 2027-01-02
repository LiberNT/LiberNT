/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SIO_GET_INTERFACE_LIST: the order, flags and addresses of the interfaces, and a list that completes later
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ws2_32.h"
#include <iphlpapi.h>

#define MAX_INTERFACES 32

static int List(SOCKET Socket, void *Output, DWORD Size, DWORD *Returned)
{
    return WSAIoctl(Socket, SIO_GET_INTERFACE_LIST, NULL, 0, Output, Size, Returned, NULL, NULL) ? WSAGetLastError() : 0;
}

static BOOL IsAddress(const sockaddr_gen *Address, ULONG Expected)
{
    SOCKADDR_IN Wanted = {0};

    Wanted.sin_family = AF_INET;
    Wanted.sin_addr.s_addr = Expected;
    return !memcmp(&Address->AddressIn, &Wanted, sizeof(Wanted));
}

static const MIB_IPADDRROW *FindRow(const MIB_IPADDRTABLE *Table, ULONG Address)
{
    DWORD i;

    for (i = 0; i < Table->dwNumEntries; i++)
    {
        if (Table->table[i].dwAddr == Address)
            return &Table->table[i];
    }
    return NULL;
}

static void CheckEntries(const INTERFACE_INFO *Infos, DWORD Count, const MIB_IPADDRTABLE *Table)
{
    static const sockaddr_gen Nothing;
    const MIB_IPADDRROW *Row;
    DWORD Last = 0, i;
    u_long Flags;

    for (i = 0; i < Count; i++)
    {
        Row = FindRow(Table, Infos[i].iiAddress.AddressIn.sin_addr.s_addr);
        ok(Row != NULL, "%lu: the address is not in the table\n", i);
        if (!Row)
            continue;
        ok(Row->dwIndex >= Last, "%lu: interface %lu comes after %lu\n", i, Row->dwIndex, Last);
        Last = Row->dwIndex;
        ok(IsAddress(&Infos[i].iiAddress, Row->dwAddr), "%lu: the address holds more\n", i);
        ok(IsAddress(&Infos[i].iiNetmask, Row->dwMask), "%lu: wrong mask\n", i);

        Flags = IFF_MULTICAST | (Row->wType & MIB_IPADDR_DISCONNECTED ? 0 : IFF_UP);
        if ((ntohl(Row->dwAddr) >> IN_CLASSA_NSHIFT) == 127)
        {
            ok(Infos[i].iiFlags == (Flags | IFF_LOOPBACK), "%lu: loopback flags %lx\n", i, Infos[i].iiFlags);
            ok(!memcmp(&Infos[i].iiBroadcastAddress, &Nothing, sizeof(Nothing)), "%lu: loopback has a broadcast address\n", i);
        }
        else
        {
            ok(Infos[i].iiFlags == (Flags | IFF_BROADCAST), "%lu: flags %lx\n", i, Infos[i].iiFlags);
            ok(IsAddress(&Infos[i].iiBroadcastAddress, INADDR_BROADCAST), "%lu: wrong broadcast address\n", i);
        }
    }
}

static void CheckList(int Type, const MIB_IPADDRTABLE *Table)
{
    static INTERFACE_INFO Infos[MAX_INTERFACES];
    const DWORD Size = Table->dwNumEntries * sizeof(Infos[0]);
    DWORD Returned = 0xdead;
    SOCKET Socket;
    int Error;

    Socket = socket(AF_INET, Type, 0);
    ok(Socket != INVALID_SOCKET, "%d: no socket, error %d\n", Type, WSAGetLastError());
    memset(Infos, 0xcc, sizeof(Infos));
    Error = List(Socket, Infos, sizeof(Infos), &Returned);
    ok(!Error && Returned == Size, "%d: error %d, %lu bytes instead of %lu\n", Type, Error, Returned, Size);
    if (!Error)
        CheckEntries(Infos, Returned / sizeof(Infos[0]), Table);

    Error = List(Socket, Infos, Size, &Returned);
    ok(!Error && Returned == Size, "%d, just enough room: error %d, %lu bytes\n", Type, Error, Returned);
    Error = List(Socket, Infos, Size - 1, &Returned);
    ok(Error == WSAEFAULT && !Returned, "%d, one byte short: error %d, %lu bytes\n", Type, Error, Returned);
    Returned = 0xdead;
    Error = List(Socket, NULL, 0, &Returned);
    ok(Error == WSAEFAULT && !Returned, "%d, no room: error %d, %lu bytes\n", Type, Error, Returned);
    closesocket(Socket);
}

static void CheckCompletion(const MIB_IPADDRTABLE *Table)
{
    static INTERFACE_INFO Infos[MAX_INTERFACES];
    WSAOVERLAPPED Overlapped = {0};
    DWORD Returned = 0, Flags = 0;
    SOCKET Socket;
    int Error;

    Overlapped.hEvent = WSACreateEvent();
    Socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(Socket != INVALID_SOCKET, "no socket, error %d\n", WSAGetLastError());
    Error = WSAIoctl(Socket, SIO_GET_INTERFACE_LIST, NULL, 0, Infos, sizeof(Infos), &Returned, &Overlapped, NULL) ? WSAGetLastError() : 0;
    ok(!Error || Error == WSA_IO_PENDING, "overlapped: error %d\n", Error);
    ok(WaitForSingleObject(Overlapped.hEvent, 2000) == WAIT_OBJECT_0, "the event is not set\n");
    ok(WSAGetOverlappedResult(Socket, &Overlapped, &Returned, FALSE, &Flags), "no result, error %d\n", WSAGetLastError());
    CheckEntries(Infos, Table->dwNumEntries, Table);
    closesocket(Socket);
    WSACloseEvent(Overlapped.hEvent);
}

static void CheckIpv6(void)
{
    INTERFACE_INFO Info;
    DWORD Returned = 0xdead;
    SOCKET Socket;
    int Error;

    Socket = socket(AF_INET6, SOCK_STREAM, 0);
    ok(Socket != INVALID_SOCKET, "no IPv6 socket, error %d\n", WSAGetLastError());
    Error = List(Socket, &Info, sizeof(Info), &Returned);
    ok(Error == WSAEINVAL && !Returned, "IPv6: error %d, %lu bytes\n", Error, Returned);
    closesocket(Socket);
}

START_TEST(InterfaceList)
{
    static UCHAR Buffer[sizeof(MIB_IPADDRTABLE) + MAX_INTERFACES * sizeof(MIB_IPADDRROW)];
    MIB_IPADDRTABLE *Table = (MIB_IPADDRTABLE *)Buffer;
    ULONG Size = sizeof(Buffer);
    WSADATA Data;
    DWORD Error;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "Winsock does not start\n");
    Error = GetIpAddrTable(Table, &Size, FALSE);
    ok(!Error && Table->dwNumEntries, "no address table: error %lu, %lu entries\n", Error, Table->dwNumEntries);
    if (!Error && Table->dwNumEntries)
    {
        CheckList(SOCK_STREAM, Table);
        CheckList(SOCK_DGRAM, Table);
        CheckCompletion(Table);
    }
    CheckIpv6();
    WSACleanup();
}
