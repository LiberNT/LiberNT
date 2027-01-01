/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The options and control codes of TCP, UDP and raw sockets over IPv4 and IPv6
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <mstcpip.h>

#ifndef IP_USER_MTU
#define IP_USER_MTU 76
#endif

enum { Tcp4, Udp4, Raw4, Tcp6, Udp6, KindCount };

static SOCKET
OpenKind(ULONG Kind)
{
    static const int Types[KindCount] = { SOCK_STREAM, SOCK_DGRAM, SOCK_RAW, SOCK_STREAM, SOCK_DGRAM };
    static const int Protocols[KindCount] = { IPPROTO_TCP, IPPROTO_UDP, IPPROTO_ICMP, IPPROTO_TCP, IPPROTO_UDP };
    SOCKET Socket = socket(Kind < Tcp6 ? AF_INET : AF_INET6, Types[Kind], Protocols[Kind]);

    ok(Socket != INVALID_SOCKET, "Kind %lu: no socket, error %d\n", Kind, WSAGetLastError());
    return Socket;
}

/* The value in a buffer of the given length, or the error with the sign changed */
static LONGLONG
Get(SOCKET Socket, int Level, int Name, int Room, int *Length)
{
    ULONG Value = 0;

    *Length = Room;
    if (getsockopt(Socket, Level, Name, (char *)&Value, Length))
        return -(LONGLONG)WSAGetLastError();
    return Value;
}

static int
Set(SOCKET Socket, int Level, int Name, ULONG Value, int Length)
{
    return setsockopt(Socket, Level, Name, (char *)&Value, Length) ? WSAGetLastError() : 0;
}

/* After is what the option reads once 256 was written in four bytes, or the error of that. Short is the answer in one byte */
static VOID
Options(VOID)
{
    static const struct { UCHAR Kind; int Level, Name; LONGLONG Default; int Length; BOOL Short; LONGLONG After; } Rows[] =
    {
        { Tcp4, SOL_SOCKET, SO_KEEPALIVE, 0, 1, TRUE, 0 },
        { Udp4, SOL_SOCKET, SO_DONTROUTE, 0, 1, TRUE, 0 },
        { Raw4, IPPROTO_IP, IP_HDRINCL, 0, 4, FALSE, 1 },
        { Udp4, IPPROTO_IP, IP_HDRINCL, -WSAEINVAL, 0, FALSE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_TOS, 0, 4, TRUE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_TTL, 128, 4, TRUE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_MULTICAST_TTL, 1, 4, TRUE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_MULTICAST_LOOP, 1, 4, TRUE, 1 },
        { Tcp4, IPPROTO_IP, IP_MULTICAST_LOOP, -WSAEINVAL, 0, FALSE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_DONTFRAGMENT, 0, 4, TRUE, 1 },
        { Tcp4, IPPROTO_IP, IP_DONTFRAGMENT, 1, 4, TRUE, 1 },
        { Udp4, IPPROTO_IP, IP_PKTINFO, 0, 4, FALSE, 1 },
        { Tcp4, IPPROTO_IP, IP_PKTINFO, -WSAEINVAL, 0, FALSE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_RECEIVE_BROADCAST, 1, 4, FALSE, 1 },
        { Udp4, IPPROTO_IP, IP_UNICAST_IF, 0, 4, FALSE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_USER_MTU, MAXULONG, 4, FALSE, -WSAEINVAL },
        { Udp4, IPPROTO_IP, IP_ADD_MEMBERSHIP, -WSAENOPROTOOPT, 0, FALSE, -WSAEFAULT },
        { Udp4, IPPROTO_IP, 99, -WSAENOPROTOOPT, 0, FALSE, -WSAENOPROTOOPT },
        { Udp6, IPPROTO_IP, IP_TTL, 128, 4, TRUE, -WSAEINVAL },
        { Udp6, IPPROTO_IPV6, IPV6_UNICAST_HOPS, 128, 4, TRUE, -WSAEINVAL },
        { Udp6, IPPROTO_IPV6, IPV6_PKTINFO, 0, 4, FALSE, 1 },
        { Udp6, IPPROTO_IPV6, IPV6_PROTECTION_LEVEL, 10, 4, FALSE, -WSAEINVAL },
        { Udp6, IPPROTO_IPV6, IPV6_V6ONLY, 1, 1, TRUE, 0 },
        { Tcp6, IPPROTO_IPV6, IPV6_V6ONLY, 1, 4, FALSE, 1 },
        { Tcp4, IPPROTO_TCP, TCP_NODELAY, 0, 1, TRUE, 0 },
        { Tcp4, IPPROTO_TCP, TCP_KEEPALIVE, 7200, 4, FALSE, 256 },
        { Tcp4, IPPROTO_TCP, TCP_KEEPINTVL, 1, 4, FALSE, 256 },
        { Tcp4, IPPROTO_TCP, TCP_KEEPCNT, 10, 4, FALSE, -WSAEINVAL },
        { Tcp4, IPPROTO_TCP, 99, -WSAENOPROTOOPT, 0, FALSE, -WSAENOPROTOOPT },
        { Udp4, IPPROTO_TCP, TCP_NODELAY, -WSAEINVAL, 0, FALSE, -WSAEINVAL },
        { Udp4, IPPROTO_UDP, UDP_NOCHECKSUM, 0, 1, TRUE, 0 },
        { Udp4, IPPROTO_UDP, 99, -WSAEINVAL, 0, FALSE, -WSAEINVAL },
        { Tcp4, 99, 1, -WSAEINVAL, 0, FALSE, -WSAEINVAL }
    };
    LONGLONG Value;
    SOCKET Socket;
    int Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        Socket = OpenKind(Rows[i].Kind);
        Value = Get(Socket, Rows[i].Level, Rows[i].Name, 4, &Length);
        ok(Value == Rows[i].Default, "Row %lu: value %I64d\n", i, Value);
        ok(Length == Rows[i].Length, "Row %lu: length %d\n", i, Length);
        Value = Get(Socket, Rows[i].Level, Rows[i].Name, 1, &Length);
        if (Rows[i].Short)
            ok(Value == Rows[i].Default && Length == 1, "Row %lu: value %I64d, length %d in one byte\n", i, Value, Length);
        else
            ok(Value == (Rows[i].Default < 0 ? Rows[i].Default : -WSAEFAULT), "Row %lu: value %I64d in one byte\n", i, Value);
        Value = -(LONGLONG)Set(Socket, Rows[i].Level, Rows[i].Name, 0x100, 4);
        if (!Value)
            Value = Get(Socket, Rows[i].Level, Rows[i].Name, 4, &Length);
        ok(Value == Rows[i].After, "Row %lu: %I64d after a change\n", i, Value);
        closesocket(Socket);
    }
}

/* A socket for both families keeps the options of each. One for IPv6 alone has no IPv4 options to change */
static VOID
Families(VOID)
{
    SOCKET Socket = OpenKind(Udp6);
    struct sockaddr_in6 Name = { AF_INET6 };
    LONGLONG Value;
    int Length;

    ok(Set(Socket, IPPROTO_IP, IP_TTL, 5, 4) == WSAEINVAL, "An IPv4 option was changed\n");
    ok(!Set(Socket, IPPROTO_IPV6, IPV6_UNICAST_HOPS, 11, 4), "The hop limit failed: %d\n", WSAGetLastError());
    Value = Get(Socket, IPPROTO_IP, IP_TTL, 4, &Length);
    ok(Value == 11, "IPv6 alone: %I64d\n", Value);
    ok(!Set(Socket, IPPROTO_IPV6, IPV6_V6ONLY, 0, 4), "Both families failed: %d\n", WSAGetLastError());
    Value = Get(Socket, IPPROTO_IP, IP_TTL, 4, &Length);
    ok(Value == 128, "Both families: %I64d\n", Value);
    ok(!Set(Socket, IPPROTO_IP, IP_TTL, 5, 4), "The IPv4 option failed: %d\n", WSAGetLastError());
    Value = Get(Socket, IPPROTO_IPV6, IPV6_UNICAST_HOPS, 4, &Length);
    ok(Value == 11, "The IPv6 option became %I64d\n", Value);
    ok(!bind(Socket, (struct sockaddr *)&Name, sizeof(Name)), "bind failed: %d\n", WSAGetLastError());
    ok(Set(Socket, IPPROTO_IPV6, IPV6_V6ONLY, 1, 4) == WSAEINVAL, "The families were changed after bind\n");
    closesocket(Socket);
}

static int
Control(SOCKET Socket, DWORD Code, const VOID *Input, DWORD InputLength, PVOID Output, DWORD OutputLength, DWORD *Returned)
{
    *Returned = 0;
    return WSAIoctl(Socket, Code, (PVOID)Input, InputLength, Output, OutputLength, Returned, NULL, NULL) ? WSAGetLastError() : 0;
}

static VOID
Codes(VOID)
{
    static const struct { DWORD Code; int Errors[KindCount]; } Rows[] =
    {
        { 0x1234, { WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP } },
        { SIO_FLUSH, { WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP } },
        { SIO_ASSOCIATE_HANDLE, { WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT } },
        { SIO_ENABLE_CIRCULAR_QUEUEING, { WSAEINVAL, 0, 0, WSAEINVAL, 0 } },
        { SIO_MULTIPOINT_LOOPBACK, { WSAEINVAL, 0, 0, WSAEINVAL, 0 } },
        { SIO_MULTICAST_SCOPE, { WSAEINVAL, 0, 0, WSAEINVAL, 0 } },
        { SIO_GET_BROADCAST_ADDRESS, { WSAEINVAL, 0, 0, WSAEINVAL, WSAENOPROTOOPT } },
        { SIO_UDP_CONNRESET, { WSAEINVAL, 0, 0, WSAEINVAL, 0 } },
        { SIO_UDP_NETRESET, { WSAEINVAL, 0, 0, WSAEINVAL, 0 } },
        { SIO_KEEPALIVE_VALS, { WSAEFAULT, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEFAULT, WSAEOPNOTSUPP } },
        { SIO_TCP_INITIAL_RTO, { 0, WSAEOPNOTSUPP, WSAEOPNOTSUPP, 0, WSAEOPNOTSUPP } }
    };
    ULONG Input = 1, i, Kind;
    UCHAR Output[32];
    DWORD Returned;
    SOCKET Socket;
    int Error;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        for (Kind = 0; Kind < KindCount; Kind++)
        {
            Socket = OpenKind(Kind);
            Error = Control(Socket, Rows[i].Code, &Input, sizeof(Input), Output, sizeof(Output), &Returned);
            ok(Error == Rows[i].Errors[Kind], "Code %#lx kind %lu: error %d\n", Rows[i].Code, Kind, Error);
            closesocket(Socket);
        }
    }
}

static VOID
KeepAlive(VOID)
{
    struct tcp_keepalive Values[2] = { { 1, 9000, 2000 } };
    SOCKET Socket = OpenKind(Tcp4);
    DWORD Returned;
    int Length;

    ok(!Control(Socket, SIO_KEEPALIVE_VALS, Values, sizeof(Values), NULL, 0, &Returned), "failed: %d\n", WSAGetLastError());
    ok(Get(Socket, SOL_SOCKET, SO_KEEPALIVE, 4, &Length) == 1, "It is not on\n");
    ok(Get(Socket, IPPROTO_TCP, TCP_KEEPALIVE, 4, &Length) == 9, "The time is another\n");
    ok(Get(Socket, IPPROTO_TCP, TCP_KEEPINTVL, 4, &Length) == 2, "The interval is another\n");
    Values[0].onoff = 0;
    Values[0].keepalivetime = 5000;
    ok(!Control(Socket, SIO_KEEPALIVE_VALS, Values, sizeof(Values[0]), NULL, 0, &Returned), "failed: %d\n", WSAGetLastError());
    ok(Get(Socket, SOL_SOCKET, SO_KEEPALIVE, 4, &Length) == 0, "It is still on\n");
    ok(Get(Socket, IPPROTO_TCP, TCP_KEEPALIVE, 4, &Length) == 9, "The time changed\n");
    closesocket(Socket);
}

static VOID
SortAddresses(VOID)
{
    struct { SOCKET_ADDRESS_LIST List; SOCKET_ADDRESS More; } Input, Output;
    const DWORD Size = FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address[2]);
    struct sockaddr_in6 Addresses[2] = { { AF_INET6 }, { AF_INET6 } };
    SOCKET Socket = OpenKind(Udp6), Socket4 = OpenKind(Udp4);
    SOCKET_ADDRESS *Sorted = Output.List.Address;
    DWORD Returned;
    ULONG i;

    Addresses[1].sin6_addr.s6_addr[15] = 1;
    Input.List.iAddressCount = 2;
    for (i = 0; i < 2; i++)
    {
        (&Input.List.Address[0])[i].lpSockaddr = (struct sockaddr *)&Addresses[i];
        (&Input.List.Address[0])[i].iSockaddrLength = sizeof(Addresses[i]);
    }
    ok(!Control(Socket, SIO_ADDRESS_LIST_SORT, &Input, Size, &Output, Size, &Returned), "failed: %d\n", WSAGetLastError());
    ok(Returned == Size && Output.List.iAddressCount == 2, "%lu bytes, %d addresses\n", Returned, Output.List.iAddressCount);
    ok(Sorted[0].lpSockaddr == (struct sockaddr *)&Addresses[1], "The first address is %p\n", Sorted[0].lpSockaddr);
    ok((&Sorted[0])[1].lpSockaddr == (struct sockaddr *)&Addresses[0], "The second address is another\n");
    ok(Control(Socket, SIO_ADDRESS_LIST_SORT, &Input, Size, &Output, Size - 1, &Returned) == WSAEINVAL, "A small buffer was taken\n");
    ok(!Returned, "%lu bytes\n", Returned);
    ok(Control(Socket, SIO_ADDRESS_LIST_SORT, &Input, Size - 1, &Output, Size, &Returned) == WSAEINVAL, "A short list was taken\n");
    ok(Control(Socket4, SIO_ADDRESS_LIST_SORT, &Input, Size, &Output, Size, &Returned) == WSAEINVAL, "An IPv4 socket sorted it\n");
    closesocket(Socket);
    closesocket(Socket4);
}

START_TEST(ProtocolOptions)
{
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Options();
    Families();
    Codes();
    KeepAlive();
    SortAddresses();
    WSACleanup();
}
