/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every address 127.x.y.z is this computer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ws2_32.h"

static SOCKET ListenOn(int Type, ULONG Address, struct sockaddr_in *Bound)
{
    SOCKET Socket = socket(AF_INET, Type, 0);
    int Length = sizeof(*Bound);

    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    ZeroMemory(Bound, sizeof(*Bound));
    Bound->sin_family = AF_INET;
    Bound->sin_addr.s_addr = htonl(Address);
    ok(!bind(Socket, (struct sockaddr *)Bound, sizeof(*Bound)), "bind to %08lx failed with %d\n", Address, WSAGetLastError());
    ok(!getsockname(Socket, (struct sockaddr *)Bound, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(ntohl(Bound->sin_addr.s_addr) == Address, "bound to %08lx\n", ntohl(Bound->sin_addr.s_addr));
    if (Type == SOCK_STREAM)
        ok(!listen(Socket, 1), "listen failed with %d\n", WSAGetLastError());
    return Socket;
}

static void TestStream(ULONG ListenAddress, ULONG Address)
{
    struct sockaddr_in Bound, Name;
    SOCKET Listener = ListenOn(SOCK_STREAM, ListenAddress, &Bound), Client = socket(AF_INET, SOCK_STREAM, 0), Server;
    int Length = sizeof(Name), Result;

    Bound.sin_addr.s_addr = htonl(Address);
    Result = connect(Client, (struct sockaddr *)&Bound, sizeof(Bound));
    ok(!Result, "connect failed with %d\n", WSAGetLastError());
    if (!Result)
    {
        ok(!getpeername(Client, (struct sockaddr *)&Name, &Length), "getpeername failed with %d\n", WSAGetLastError());
        ok(ntohl(Name.sin_addr.s_addr) == Address, "the client's peer is %08lx\n", ntohl(Name.sin_addr.s_addr));
        Server = accept(Listener, NULL, NULL);
        ok(Server != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
        Length = sizeof(Name);
        ok(!getsockname(Server, (struct sockaddr *)&Name, &Length), "getsockname failed with %d\n", WSAGetLastError());
        ok(ntohl(Name.sin_addr.s_addr) == Address, "the server is %08lx\n", ntohl(Name.sin_addr.s_addr));
        closesocket(Server);
    }
    closesocket(Client);
    closesocket(Listener);
}

/* a bound port where nobody listens */
static void TestRefused(ULONG Address)
{
    struct sockaddr_in Bound;
    SOCKET Server = socket(AF_INET, SOCK_STREAM, 0), Client = socket(AF_INET, SOCK_STREAM, 0);
    int Length = sizeof(Bound);

    ZeroMemory(&Bound, sizeof(Bound));
    Bound.sin_family = AF_INET;
    Bound.sin_addr.s_addr = htonl(Address);
    ok(!bind(Server, (struct sockaddr *)&Bound, sizeof(Bound)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Server, (struct sockaddr *)&Bound, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(connect(Client, (struct sockaddr *)&Bound, sizeof(Bound)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAECONNREFUSED, "connect failed with %d\n", WSAGetLastError());
    closesocket(Client);
    closesocket(Server);
}

static void TestDatagram(ULONG Address)
{
    struct sockaddr_in Bound, From;
    SOCKET Receiver = ListenOn(SOCK_DGRAM, INADDR_ANY, &Bound), Sender = socket(AF_INET, SOCK_DGRAM, 0);
    WSAEVENT Event = WSACreateEvent();
    int Length = sizeof(From);
    char Data = 0;

    ok(!WSAEventSelect(Receiver, Event, FD_READ), "WSAEventSelect failed with %d\n", WSAGetLastError());
    Bound.sin_addr.s_addr = htonl(Address);
    ok(sendto(Sender, "x", 1, 0, (struct sockaddr *)&Bound, sizeof(Bound)) == 1, "sendto failed with %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "WaitForSingleObject failed with %lu\n", GetLastError());
    ok(recvfrom(Receiver, &Data, 1, 0, (struct sockaddr *)&From, &Length) == 1 && Data == 'x', "recvfrom failed with %d\n",
       WSAGetLastError());
    closesocket(Sender);
    closesocket(Receiver);
    WSACloseEvent(Event);
}

START_TEST(LoopbackRange)
{
    static const ULONG Addresses[] = { 0x7F000001, 0x7F000002, 0x7F000015, 0x7F0000FF, 0x7F010203, 0x7FFFFFFE };
    WSADATA Data;
    ULONG i;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    for (i = 0; i < ARRAYSIZE(Addresses); i++)
    {
        winetest_push_context("%08lx", Addresses[i]);
        TestStream(INADDR_ANY, Addresses[i]);
        TestStream(Addresses[i], Addresses[i]);
        TestRefused(Addresses[i]);
        TestDatagram(Addresses[i]);
        winetest_pop_context();
    }
    WSACleanup();
}
