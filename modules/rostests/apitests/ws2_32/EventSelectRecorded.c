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
    SOCKET Listener = INVALID_SOCKET, Client = INVALID_SOCKET, Accepted = INVALID_SOCKET;
    WSANETWORKEVENTS Events;
    HANDLE Event = NULL;
    BOOL Selected = FALSE;
    WSADATA Data;
    DWORD Wait;
    char Byte = '@';
    char Received;
    fd_set Readable;
    int Result;
    int i;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(Result == 0, "WSAStartup failed %d\n", Result);
    if (Result != 0)
        return;

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        goto Cleanup;
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Listener, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == 0, "bind failed %d\n", WSAGetLastError());
    if (Result != 0)
        goto Cleanup;
    Result = listen(Listener, 1);
    ok(Result == 0, "listen failed %d\n", WSAGetLastError());
    if (Result != 0)
        goto Cleanup;
    Result = getsockname(Listener, (struct sockaddr *)&Address, &AddressLength);
    ok(Result == 0, "getsockname failed %d\n", WSAGetLastError());
    if (Result != 0)
        goto Cleanup;

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Client != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    if (Client == INVALID_SOCKET)
        goto Cleanup;
    Result = connect(Client, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == 0, "connect failed %d\n", WSAGetLastError());
    if (Result != 0)
        goto Cleanup;
    Accepted = accept(Listener, NULL, NULL);
    ok(Accepted != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    if (Accepted == INVALID_SOCKET)
        goto Cleanup;

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed %lu\n", GetLastError());
    if (Event == NULL)
        goto Cleanup;
    Result = WSAEventSelect(Accepted, Event, FD_READ | FD_WRITE | FD_CLOSE);
    ok(Result == 0, "WSAEventSelect failed %d\n", WSAGetLastError());
    if (Result != 0)
        goto Cleanup;
    Selected = TRUE;

    Wait = WaitForSingleObject(Event, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "FD_WRITE of the connected socket not signaled (%lu)\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Cleanup;

    for (i = 0; i < 3; i++)
    {
        Result = send(Accepted, &Byte, 1, 0);
        ok(Result == 1, "send %d failed %d\n", i, WSAGetLastError());
        if (Result != 1)
            goto Cleanup;
        Wait = WaitForSingleObject(Event, 0);
        ok(Wait == WAIT_TIMEOUT, "send %d signaled the recorded FD_WRITE again (%lu)\n", i, Wait);
    }

    ZeroMemory(&Events, sizeof(Events));
    Result = WSAEnumNetworkEvents(Accepted, Event, &Events);
    ok(Result == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == FD_WRITE, "network events 0x%lx, expected FD_WRITE\n", Events.lNetworkEvents);
    ok(Events.iErrorCode[FD_WRITE_BIT] == 0, "FD_WRITE error %d\n", Events.iErrorCode[FD_WRITE_BIT]);

    Result = send(Accepted, &Byte, 1, 0);
    ok(Result == 1, "send after enumeration failed %d\n", WSAGetLastError());
    if (Result != 1)
        goto Cleanup;
    Wait = WaitForSingleObject(Event, 0);
    ok(Wait == WAIT_TIMEOUT, "send after enumeration signaled FD_WRITE again (%lu)\n", Wait);

    ZeroMemory(&Events, sizeof(Events));
    Result = WSAEnumNetworkEvents(Accepted, Event, &Events);
    ok(Result == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == 0, "network events 0x%lx after enumeration, expected none\n", Events.lNetworkEvents);

    Result = send(Client, &Byte, 1, 0);
    ok(Result == 1, "send to the selected socket failed %d\n", WSAGetLastError());
    if (Result != 1)
        goto Cleanup;
    Wait = WaitForSingleObject(Event, INFINITE);
    ok(Wait == WAIT_OBJECT_0, "FD_READ not signaled (%lu)\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        goto Cleanup;
    ZeroMemory(&Events, sizeof(Events));
    Result = WSAEnumNetworkEvents(Accepted, Event, &Events);
    ok(Result == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == FD_READ, "network events 0x%lx, expected FD_READ\n", Events.lNetworkEvents);

    Result = send(Client, &Byte, 1, 0);
    ok(Result == 1, "second send to the selected socket failed %d\n", WSAGetLastError());
    if (Result != 1)
        goto Cleanup;
    Result = recv(Accepted, &Received, 1, 0);
    ok(Result == 1, "first recv failed %d\n", WSAGetLastError());
    if (Result != 1)
        goto Cleanup;
    FD_ZERO(&Readable);
    FD_SET(Accepted, &Readable);
    Result = select(0, &Readable, NULL, NULL, NULL);
    ok(Result == 1, "select failed %d\n", WSAGetLastError());
    if (Result != 1)
        goto Cleanup;
    Result = recv(Accepted, &Received, 1, 0);
    ok(Result == 1, "second recv failed %d\n", WSAGetLastError());
    ZeroMemory(&Events, sizeof(Events));
    Result = WSAEnumNetworkEvents(Accepted, Event, &Events);
    ok(Result == 0, "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Events.lNetworkEvents == 0, "network events 0x%lx after reading everything, expected none\n",
       Events.lNetworkEvents);

Cleanup:
    if (Selected)
        ok(WSAEventSelect(Accepted, NULL, 0) == 0, "WSAEventSelect cleanup failed %d\n", WSAGetLastError());
    if (Event != NULL)
        CloseHandle(Event);
    if (Accepted != INVALID_SOCKET)
        closesocket(Accepted);
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}
