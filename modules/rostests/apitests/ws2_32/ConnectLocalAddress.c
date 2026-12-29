/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the local address of a TCP socket after failed and successful connects
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "ws2_32.h"
#include <mswsock.h>

#define OTHER_LOOPBACK 0x7F000005

static LPFN_CONNECTEX ConnectExFn;

static void
CheckLocal(SOCKET Socket, ULONG Address, USHORT Port, PCSTR When)
{
    SOCKADDR_IN Name = {0};
    int Length = sizeof(Name);

    ok(!getsockname(Socket, (SOCKADDR *)&Name, &Length), "%s: getsockname failed with %d\n", When, WSAGetLastError());
    ok(Name.sin_addr.s_addr == htonl(Address), "%s: address 0x%08lx, expected 0x%08lx\n",
       When, ntohl(Name.sin_addr.s_addr), Address);
    ok(Name.sin_port == Port, "%s: port %u, expected %u\n", When, ntohs(Name.sin_port), ntohs(Port));
}

static int
Connect(SOCKET Socket, const SOCKADDR_IN *Address, BOOL Extended)
{
    WSAOVERLAPPED Overlapped = {0};
    DWORD Bytes, Flags;
    int Error = NO_ERROR;

    if (!Extended)
        return connect(Socket, (const SOCKADDR *)Address, sizeof(*Address)) ? WSAGetLastError() : NO_ERROR;

    Overlapped.hEvent = WSACreateEvent();
    if (!ConnectExFn(Socket, (const SOCKADDR *)Address, sizeof(*Address), NULL, 0, NULL, &Overlapped))
        Error = WSAGetLastError();
    if (Error == WSA_IO_PENDING)
        Error = WSAGetOverlappedResult(Socket, &Overlapped, &Bytes, TRUE, &Flags) ? NO_ERROR : WSAGetLastError();
    WSACloseEvent(Overlapped.hEvent);
    return Error;
}

static void
TestLocalAddress(const SOCKADDR_IN *Open, const SOCKADDR_IN *Closed, SOCKET Listener, ULONG Bound, BOOL Extended)
{
    struct linger Linger = {1, 0};
    SOCKADDR_IN Local = {0};
    int Length = sizeof(Local), Error;
    SOCKET Socket, Peer;
    char Byte;

    winetest_push_context("%s from 0x%08lx", Extended ? "ConnectEx" : "connect", Bound);
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Local.sin_family = AF_INET;
    Local.sin_addr.s_addr = htonl(Bound);
    ok(!bind(Socket, (SOCKADDR *)&Local, sizeof(Local)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Socket, (SOCKADDR *)&Local, &Length), "getsockname failed with %d\n", WSAGetLastError());
    CheckLocal(Socket, Bound, Local.sin_port, "bound");

    Error = Connect(Socket, Closed, Extended);
    ok(Error == WSAECONNREFUSED, "First connect: error %d\n", Error);
    CheckLocal(Socket, Bound, Local.sin_port, "refused");
    Error = Connect(Socket, Closed, Extended);
    ok(Error == WSAECONNREFUSED, "Second connect: error %d\n", Error);
    CheckLocal(Socket, Bound, Local.sin_port, "refused again");

    Error = Connect(Socket, Open, Extended);
    ok(Error == NO_ERROR, "Third connect: error %d\n", Error);
    if (Error == NO_ERROR)
    {
        CheckLocal(Socket, Bound ? Bound : INADDR_LOOPBACK, Local.sin_port, "connected");
        Peer = accept(Listener, NULL, NULL);
        ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
        if (Peer != INVALID_SOCKET)
        {
            ok(!setsockopt(Peer, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger)), "SO_LINGER failed with %d\n", WSAGetLastError());
            closesocket(Peer);
            Error = recv(Socket, &Byte, 1, 0) == SOCKET_ERROR ? WSAGetLastError() : NO_ERROR;
            ok(Error == WSAECONNRESET, "recv: error %d\n", Error);
            CheckLocal(Socket, Bound ? Bound : INADDR_LOOPBACK, Local.sin_port, "reset");
        }
    }
    closesocket(Socket);
    winetest_pop_context();
}

static void
CheckMappedLocal(SOCKET Socket, ULONG Address, PCSTR When)
{
    SOCKADDR_IN6 Name = {0};
    int Length = sizeof(Name);

    ok(!getsockname(Socket, (SOCKADDR *)&Name, &Length), "%s: getsockname failed with %d\n", When, WSAGetLastError());
    ok(IN6_IS_ADDR_V4MAPPED(&Name.sin6_addr) && !memcmp(&Name.sin6_addr.s6_addr[12], &Address, sizeof(Address)),
       "%s: wrong address, it ends with %02x%02x:%02x%02x\n", When, Name.sin6_addr.s6_addr[12], Name.sin6_addr.s6_addr[13],
       Name.sin6_addr.s6_addr[14], Name.sin6_addr.s6_addr[15]);
}

static void
TestMappedWildcard(const SOCKADDR_IN *Open, const SOCKADDR_IN *Closed, SOCKET Listener)
{
    SOCKET Socket = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP), Peer;
    struct linger Linger = {1, 0};
    SOCKADDR_IN6 Address = {0};
    DWORD V6Only = FALSE;
    char Byte;

    winetest_push_context("mapped wildcard");
    ok(!setsockopt(Socket, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&V6Only, sizeof(V6Only)), "IPV6_V6ONLY failed with %d\n", WSAGetLastError());
    Address.sin6_family = AF_INET6;
    Address.sin6_addr.s6_addr[10] = Address.sin6_addr.s6_addr[11] = 0xFF;
    ok(!bind(Socket, (SOCKADDR *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    CheckMappedLocal(Socket, INADDR_ANY, "bound");

    memcpy(&Address.sin6_addr.s6_addr[12], &Closed->sin_addr, sizeof(Closed->sin_addr));
    Address.sin6_port = Closed->sin_port;
    ok(connect(Socket, (SOCKADDR *)&Address, sizeof(Address)) == SOCKET_ERROR && WSAGetLastError() == WSAECONNREFUSED,
       "connect error %d\n", WSAGetLastError());
    CheckMappedLocal(Socket, INADDR_ANY, "refused");

    Address.sin6_port = Open->sin_port;
    if (connect(Socket, (SOCKADDR *)&Address, sizeof(Address)))
    {
        ok(FALSE, "connect failed with %d\n", WSAGetLastError());
        closesocket(Socket);
        winetest_pop_context();
        return;
    }
    CheckMappedLocal(Socket, htonl(INADDR_LOOPBACK), "connected");
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Peer != INVALID_SOCKET)
    {
        ok(!setsockopt(Peer, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger)), "SO_LINGER failed with %d\n", WSAGetLastError());
        closesocket(Peer);
        ok(recv(Socket, &Byte, 1, 0) == SOCKET_ERROR && WSAGetLastError() == WSAECONNRESET, "recv error %d\n", WSAGetLastError());
        CheckMappedLocal(Socket, htonl(INADDR_LOOPBACK), "reset");
    }
    closesocket(Socket);
    winetest_pop_context();
}

START_TEST(ConnectLocalAddress)
{
    static const ULONG Addresses[] = {INADDR_ANY, OTHER_LOOPBACK};
    GUID Guid = WSAID_CONNECTEX;
    SOCKADDR_IN Open = {0}, Closed;
    int Length = sizeof(Open), i;
    SOCKET Listener, Unused;
    WSADATA Data;
    DWORD Bytes;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Unused = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Open.sin_family = AF_INET;
    Open.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Closed = Open;
    ok(!bind(Listener, (SOCKADDR *)&Open, sizeof(Open)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (SOCKADDR *)&Open, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    ok(!bind(Unused, (SOCKADDR *)&Closed, sizeof(Closed)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Unused, (SOCKADDR *)&Closed, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(!WSAIoctl(Unused, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid), &ConnectExFn, sizeof(ConnectExFn), &Bytes, NULL, NULL),
       "No ConnectEx, error %d\n", WSAGetLastError());

    for (i = 0; i < (int)RTL_NUMBER_OF(Addresses); i++)
    {
        TestLocalAddress(&Open, &Closed, Listener, Addresses[i], FALSE);
        if (ConnectExFn)
            TestLocalAddress(&Open, &Closed, Listener, Addresses[i], TRUE);
    }
    TestMappedWildcard(&Open, &Closed, Listener);

    closesocket(Unused);
    closesocket(Listener);
    WSACleanup();
}
