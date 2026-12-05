/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test which conditions WSAEventSelect reports when they are already true
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

static
VOID
CheckNotResignaled(
    _In_ SOCKET Socket,
    _In_ WSAEVENT Event,
    _In_ PCSTR What)
{
    WSANETWORKEVENTS Events;
    DWORD Wait = WaitForSingleObject(Event, 500);

    ok(Wait == WAIT_TIMEOUT, "%s: recorded FD_ACCEPT signaled again before accept (%lu)\n", What, Wait);
    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Socket, Event, &Events) == 0, "%s: WSAEnumNetworkEvents failed %d\n", What,
       WSAGetLastError());
    ok(Events.lNetworkEvents == 0, "%s: network events 0x%lx before accept\n", What, Events.lNetworkEvents);
}

static
BOOL
CheckSignaled(
    _In_ SOCKET Socket,
    _In_ WSAEVENT Event,
    _In_ LONG Expected,
    _In_ PCSTR What)
{
    WSANETWORKEVENTS Events;
    DWORD Wait = WaitForSingleObject(Event, 2000);

    ok(Wait == WAIT_OBJECT_0, "%s: event not signaled (%lu)\n", What, Wait);
    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Socket, Event, &Events) == 0, "%s: WSAEnumNetworkEvents failed %d\n", What,
       WSAGetLastError());
    ok((Events.lNetworkEvents & Expected) == Expected, "%s: network events 0x%lx, expected 0x%lx\n", What,
       Events.lNetworkEvents, Expected);
    return Wait == WAIT_OBJECT_0;
}

START_TEST(EventSelectPending)
{
    struct sockaddr_in Address;
    int AddressLength = sizeof(Address);
    SOCKET Listener, Client, Accepted;
    WSAEVENT First, Second, Third, Read;
    HANDLE Duplicate = NULL;
    WSADATA Data;
    char Byte = 'x';

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &AddressLength) == 0, "getsockname failed\n");
    ok(listen(Listener, 4) == 0, "listen failed %d\n", WSAGetLastError());

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == 0, "connect failed %d\n", WSAGetLastError());

    First = WSACreateEvent();
    ok(WSAEventSelect(Listener, First, FD_ACCEPT) == 0, "first WSAEventSelect failed %d\n", WSAGetLastError());
    CheckSignaled(Listener, First, FD_ACCEPT, "pending connection, first selection");

    Second = WSACreateEvent();
    ok(WSAEventSelect(Listener, Second, FD_ACCEPT) == 0, "second WSAEventSelect failed %d\n", WSAGetLastError());
    CheckNotResignaled(Listener, Second, "pending connection, new selection");

    Third = WSACreateEvent();
    ok(DuplicateHandle(GetCurrentProcess(), (HANDLE)Listener, GetCurrentProcess(), &Duplicate, 0, FALSE,
                       DUPLICATE_SAME_ACCESS), "DuplicateHandle failed %lu\n", GetLastError());
    if (Duplicate)
    {
        ok(WSAEventSelect((SOCKET)Duplicate, Third, FD_ACCEPT) == 0, "duplicate WSAEventSelect failed %d\n",
           WSAGetLastError());
        CheckNotResignaled((SOCKET)Duplicate, Third, "pending connection, duplicated handle");
    }

    WSAEventSelect(Listener, NULL, 0);
    if (Duplicate)
        WSAEventSelect((SOCKET)Duplicate, NULL, 0);
    {
        u_long Blocking = 0;
        ioctlsocket(Listener, FIONBIO, &Blocking);
    }
    Accepted = accept(Listener, NULL, NULL);
    ok(Accepted != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());

    ok(send(Client, &Byte, 1, 0) == 1, "send failed %d\n", WSAGetLastError());
    Sleep(100);
    Read = WSACreateEvent();
    ok(WSAEventSelect(Accepted, Read, FD_READ) == 0, "read WSAEventSelect failed %d\n", WSAGetLastError());
    CheckSignaled(Accepted, Read, FD_READ, "queued data");

    closesocket(Accepted);
    closesocket(Client);
    if (Duplicate)
        closesocket((SOCKET)Duplicate);
    closesocket(Listener);
    WSACloseEvent(First);
    WSACloseEvent(Second);
    WSACloseEvent(Third);
    WSACloseEvent(Read);
    WSACleanup();
}
