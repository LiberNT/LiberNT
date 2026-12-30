/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test accept with no address buffer but a length pointer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

START_TEST(AcceptNullAddress)
{
    WSADATA Data;
    SOCKET Listener, Client, Server;
    struct sockaddr_in Address = { 0 }, Peer;
    int Length = sizeof(Address);
    int PeerLength;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed %d\n", WSAGetLastError());
    ok(!listen(Listener, 1), "listen failed %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (struct sockaddr *)&Address, &Length), "getsockname failed %d\n", WSAGetLastError());
    ok(!connect(Client, (struct sockaddr *)&Address, sizeof(Address)), "connect failed %d\n", WSAGetLastError());

    PeerLength = 0;
    WSASetLastError(0xdeadbeef);
    Server = accept(Listener, (struct sockaddr *)&Peer, &PeerLength);
    ok(Server == INVALID_SOCKET, "a zero-length address buffer was accepted\n");
    ok(WSAGetLastError() == WSAEFAULT, "error %d\n", WSAGetLastError());
    if (Server != INVALID_SOCKET)
        closesocket(Server);

    PeerLength = sizeof(Peer);
    WSASetLastError(0xdeadbeef);
    Server = accept(Listener, NULL, &PeerLength);
    ok(Server != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    ok(PeerLength == sizeof(Peer), "length changed to %d\n", PeerLength);
    if (Server != INVALID_SOCKET)
        closesocket(Server);

    closesocket(Client);
    closesocket(Listener);
    WSACleanup();
}
