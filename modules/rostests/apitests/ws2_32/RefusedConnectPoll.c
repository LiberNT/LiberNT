/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WSAPoll and SO_ERROR report a connection that was refused
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ws2_32.h"

static void TestPoll(const struct sockaddr_in *Address)
{
    SOCKET Client = socket(AF_INET, SOCK_STREAM, 0);
    WSAEVENT Event = WSACreateEvent();
    WSANETWORKEVENTS Events;
    WSAPOLLFD Poll = { Client, POLLOUT };
    int Error = 0, Length = sizeof(Error), Result;
    u_long NonBlocking = 1;

    ok(!WSAEventSelect(Client, Event, FD_CONNECT), "WSAEventSelect failed with %d\n", WSAGetLastError());
    ok(connect(Client, (const struct sockaddr *)Address, sizeof(*Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "connect failed with %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "WaitForSingleObject failed with %lu\n", GetLastError());
    Result = WSAPoll(&Poll, 1, 0);
    ok(Result == 1, "WSAPoll returned %d\n", Result);
    ok(Poll.revents == (POLLOUT | POLLERR | POLLHUP), "revents is 0x%x\n", Poll.revents);
    ok(!getsockopt(Client, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length), "getsockopt failed with %d\n", WSAGetLastError());
    ok(Error == WSAECONNREFUSED, "SO_ERROR is %d\n", Error);
    ok(!WSAEnumNetworkEvents(Client, Event, &Events), "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == FD_CONNECT && Events.iErrorCode[FD_CONNECT_BIT] == WSAECONNREFUSED, "events 0x%lx, error %d\n",
       Events.lNetworkEvents, Events.iErrorCode[FD_CONNECT_BIT]);
    closesocket(Client);

    if (Result != 1)
    {
        WSACloseEvent(Event);
        return;
    }

    /* the poll is there before the answer */
    Client = Poll.fd = socket(AF_INET, SOCK_STREAM, 0);
    ok(!ioctlsocket(Client, FIONBIO, &NonBlocking), "ioctlsocket failed with %d\n", WSAGetLastError());
    ok(connect(Client, (const struct sockaddr *)Address, sizeof(*Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "connect failed with %d\n", WSAGetLastError());
    Result = WSAPoll(&Poll, 1, -1);
    ok(Result == 1, "WSAPoll returned %d\n", Result);
    ok(Poll.revents == (POLLOUT | POLLERR | POLLHUP), "revents is 0x%x\n", Poll.revents);
    Length = sizeof(Error);
    ok(!getsockopt(Client, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length), "getsockopt failed with %d\n", WSAGetLastError());
    ok(Error == WSAECONNREFUSED, "SO_ERROR is %d\n", Error);
    closesocket(Client);
    WSACloseEvent(Event);
}

static int SocketError(SOCKET Socket)
{
    int Error = -1, Length = sizeof(Error);

    ok(!getsockopt(Socket, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length), "getsockopt failed with %d\n", WSAGetLastError());
    ok(Length == sizeof(Error), "the length is %d\n", Length);
    return Error;
}

/* the error without a poll before it */
static void TestError(const struct sockaddr_in *Address)
{
    SOCKET Client = socket(AF_INET, SOCK_STREAM, 0);
    WSAEVENT Event = WSACreateEvent();
    WSANETWORKEVENTS Events;
    int Error;

    Error = SocketError(Client);
    ok(Error == NO_ERROR, "SO_ERROR of a new socket is %d\n", Error);
    ok(!WSAEventSelect(Client, Event, FD_CONNECT), "WSAEventSelect failed with %d\n", WSAGetLastError());
    ok(connect(Client, (const struct sockaddr *)Address, sizeof(*Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "connect failed with %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "WaitForSingleObject failed with %lu\n", GetLastError());
    Error = SocketError(Client);
    ok(Error == WSAECONNREFUSED, "SO_ERROR is %d\n", Error);
    Error = SocketError(Client);
    ok(Error == WSAECONNREFUSED, "SO_ERROR is %d the second time\n", Error);
    ok(!WSAEnumNetworkEvents(Client, Event, &Events), "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
    Error = SocketError(Client);
    ok(Error == WSAECONNREFUSED, "SO_ERROR is %d after WSAEnumNetworkEvents\n", Error);
    ok(connect(Client, (const struct sockaddr *)Address, sizeof(*Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "the second connect failed with %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "WaitForSingleObject failed with %lu\n", GetLastError());
    Error = SocketError(Client);
    ok(Error == WSAECONNREFUSED, "SO_ERROR is %d after the second connect\n", Error);
    closesocket(Client);

    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(connect(Client, (const struct sockaddr *)Address, sizeof(*Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAECONNREFUSED, "connect failed with %d\n", WSAGetLastError());
    Error = SocketError(Client);
    ok(Error == NO_ERROR, "SO_ERROR is %d after a blocking connect\n", Error);
    closesocket(Client);
    WSACloseEvent(Event);
}

START_TEST(RefusedConnectPoll)
{
    SOCKET Listener, Client, Server;
    struct sockaddr_in Address;
    int Length = sizeof(Address);
    WSADATA Data;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Listener = socket(AF_INET, SOCK_STREAM, 0);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (struct sockaddr *)&Address, &Length), "getsockname failed with %d\n", WSAGetLastError());
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    winetest_push_context("nobody listens");
    TestPoll(&Address);
    TestError(&Address);
    winetest_pop_context();

    ok(!listen(Listener, 1), "listen failed with %d\n", WSAGetLastError());
    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(!connect(Client, (struct sockaddr *)&Address, sizeof(Address)), "connect failed with %d\n", WSAGetLastError());
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    closesocket(Server);
    closesocket(Listener);
    winetest_push_context("the listener is closed");
    TestPoll(&Address);
    winetest_pop_context();
    closesocket(Client);
    WSACleanup();
}
