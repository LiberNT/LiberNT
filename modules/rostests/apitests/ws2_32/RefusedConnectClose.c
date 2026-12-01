/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test closing an event-selected socket after a refused connect
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

static
DWORD
WINAPI
CloseThread(
    _In_ PVOID Parameter)
{
    return closesocket((SOCKET)Parameter) == 0 ? NO_ERROR : WSAGetLastError();
}

static
VOID
ConnectAndWait(
    _In_ SOCKET Socket,
    _In_ WSAEVENT Event,
    _In_ const struct sockaddr_in *Address,
    _In_ int ExpectedError,
    _In_ PCSTR What)
{
    WSANETWORKEVENTS Events;

    ok(connect(Socket, (const struct sockaddr *)Address, sizeof(*Address)) == SOCKET_ERROR, "%s: connect succeeded\n", What);
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "%s: connect error %d\n", What, WSAGetLastError());
    ok(WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0, "%s: no network event\n", What);
    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Socket, Event, &Events) == 0, "%s: WSAEnumNetworkEvents failed %d\n", What, WSAGetLastError());
    ok(Events.lNetworkEvents & FD_CONNECT, "%s: events 0x%lx\n", What, Events.lNetworkEvents);
    ok(Events.iErrorCode[FD_CONNECT_BIT] == ExpectedError, "%s: connect status %d\n", What, Events.iErrorCode[FD_CONNECT_BIT]);
}

START_TEST(RefusedConnectClose)
{
    struct sockaddr_in Address;
    int AddressLength = sizeof(Address);
    WSANETWORKEVENTS Events;
    struct sockaddr_in ListenAddress;
    SOCKET Closed, Socket, Listener;
    WSAEVENT Event;
    HANDLE Thread;
    DWORD Result = 0xFFFFFFFF;
    int Error, ErrorLength = sizeof(Error);
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");

    Closed = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Closed, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(getsockname(Closed, (struct sockaddr *)&Address, &AddressLength) == 0, "getsockname failed\n");

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Event = WSACreateEvent();
    ok(WSAEventSelect(Socket, Event, FD_READ | FD_WRITE | FD_OOB | FD_ACCEPT | FD_CONNECT | FD_CLOSE) == 0,
       "WSAEventSelect failed %d\n", WSAGetLastError());
    ok(connect(Socket, (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR, "connect succeeded\n");
    ok(WSAGetLastError() == WSAEWOULDBLOCK, "connect error %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0, "no network event\n");
    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Socket, Event, &Events) == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents & FD_CONNECT, "events 0x%lx\n", Events.lNetworkEvents);
    ok(Events.iErrorCode[FD_CONNECT_BIT] == WSAECONNREFUSED, "connect status %d\n", Events.iErrorCode[FD_CONNECT_BIT]);
    ok(getsockopt(Socket, SOL_SOCKET, SO_ERROR, (char *)&Error, &ErrorLength) == 0, "SO_ERROR failed\n");
    ok(getpeername(Socket, (struct sockaddr *)&Address, &AddressLength) == SOCKET_ERROR &&
       WSAGetLastError() == WSAENOTCONN, "getpeername after refused connect %d\n", WSAGetLastError());

    ConnectAndWait(Socket, Event, &Address, WSAECONNREFUSED, "second refused connect");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ListenAddress = Address;
    ListenAddress.sin_port = 0;
    AddressLength = sizeof(ListenAddress);
    ok(bind(Listener, (struct sockaddr *)&ListenAddress, sizeof(ListenAddress)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&ListenAddress, &AddressLength) == 0, "getsockname failed\n");
    ok(listen(Listener, 1) == 0, "listen failed %d\n", WSAGetLastError());
    ConnectAndWait(Socket, Event, &ListenAddress, 0, "connect after refused attempts");
    AddressLength = sizeof(Address);
    ok(getpeername(Socket, (struct sockaddr *)&Address, &AddressLength) == 0 &&
       Address.sin_port == ListenAddress.sin_port, "getpeername after the retried connect %d\n", WSAGetLastError());

    Thread = CreateThread(NULL, 0, CloseThread, (PVOID)Socket, 0, NULL);
    ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "closesocket did not return\n");
    GetExitCodeThread(Thread, &Result);
    ok(Result == NO_ERROR, "closesocket returned %lu\n", Result);
    CloseHandle(Thread);

    WSACloseEvent(Event);
    closesocket(Listener);
    closesocket(Closed);
    WSACleanup();
}
