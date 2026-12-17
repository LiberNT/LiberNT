/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a recorded network event is not signaled again before it is re-enabled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

START_TEST(EventSelectRecorded)
{
    struct sockaddr_in Address;
    int AddressLength = sizeof(Address);
    SOCKET Listener, Client, Accepted;
    WSANETWORKEVENTS Events;
    HANDLE Event;
    WSADATA Data;
    DWORD Wait;
    char Byte = '@';
    char Received;
    fd_set Readable;
    int i;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(listen(Listener, 1) == 0, "listen failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &AddressLength) == 0, "getsockname failed %d\n",
       WSAGetLastError());

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Client != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == 0, "connect failed %d\n", WSAGetLastError());
    Accepted = accept(Listener, NULL, NULL);
    ok(Accepted != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    if (Accepted == INVALID_SOCKET)
    {
        closesocket(Client);
        closesocket(Listener);
        WSACleanup();
        return;
    }

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed %lu\n", GetLastError());
    ok(WSAEventSelect(Accepted, Event, FD_READ | FD_WRITE | FD_CLOSE) == 0, "WSAEventSelect failed %d\n",
       WSAGetLastError());

    Wait = WaitForSingleObject(Event, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "FD_WRITE of the connected socket not signaled (%lu)\n", Wait);

    for (i = 0; i < 3; i++)
    {
        ok(send(Accepted, &Byte, 1, 0) == 1, "send %d failed %d\n", i, WSAGetLastError());
        Wait = WaitForSingleObject(Event, 0);
        ok(Wait == WAIT_TIMEOUT, "send %d signaled the recorded FD_WRITE again (%lu)\n", i, Wait);
    }

    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Accepted, Event, &Events) == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == FD_WRITE, "network events 0x%lx, expected FD_WRITE\n", Events.lNetworkEvents);
    ok(Events.iErrorCode[FD_WRITE_BIT] == 0, "FD_WRITE error %d\n", Events.iErrorCode[FD_WRITE_BIT]);

    ok(send(Accepted, &Byte, 1, 0) == 1, "send after enumeration failed %d\n", WSAGetLastError());
    Wait = WaitForSingleObject(Event, 0);
    ok(Wait == WAIT_TIMEOUT, "send after enumeration signaled FD_WRITE again (%lu)\n", Wait);

    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Accepted, Event, &Events) == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == 0, "network events 0x%lx after enumeration, expected none\n", Events.lNetworkEvents);

    ok(send(Client, &Byte, 1, 0) == 1, "send to the selected socket failed %d\n", WSAGetLastError());
    Wait = WaitForSingleObject(Event, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "FD_READ not signaled (%lu)\n", Wait);
    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Accepted, Event, &Events) == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == FD_READ, "network events 0x%lx, expected FD_READ\n", Events.lNetworkEvents);

    ok(send(Client, &Byte, 1, 0) == 1, "second send to the selected socket failed %d\n", WSAGetLastError());
    ok(recv(Accepted, &Received, 1, 0) == 1, "first recv failed %d\n", WSAGetLastError());
    FD_ZERO(&Readable);
    FD_SET(Accepted, &Readable);
    ok(select(0, &Readable, NULL, NULL, NULL) == 1, "select failed %d\n", WSAGetLastError());
    ok(recv(Accepted, &Received, 1, 0) == 1, "second recv failed %d\n", WSAGetLastError());
    ZeroMemory(&Events, sizeof(Events));
    ok(WSAEnumNetworkEvents(Accepted, Event, &Events) == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == 0, "network events 0x%lx after reading everything, expected none\n",
       Events.lNetworkEvents);

    WSAEventSelect(Accepted, NULL, 0);
    CloseHandle(Event);
    closesocket(Accepted);
    closesocket(Client);
    closesocket(Listener);
    WSACleanup();
}
