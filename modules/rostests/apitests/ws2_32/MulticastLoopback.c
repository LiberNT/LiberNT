/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a multicast datagram reaches a member on the sending host
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

static BOOL Arrived(SOCKET Server, DWORD Milliseconds)
{
    fd_set Set;
    struct timeval Timeout = { 0, (long)Milliseconds * 1000 };
    char Buffer[16];

    FD_ZERO(&Set);
    FD_SET(Server, &Set);
    if (select(0, &Set, NULL, NULL, &Timeout) != 1)
        return FALSE;
    return recv(Server, Buffer, sizeof(Buffer), 0) == 4;
}

START_TEST(MulticastLoopback)
{
    WSADATA Data;
    SOCKET Server, Client;
    struct sockaddr_in Address = { 0 }, Group = { 0 }, Loopback = { 0 }, Peer = { 0 };
    struct ip_mreq Request = { 0 };
    int Length = sizeof(Address);
    DWORD Loop;
    int Result;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Server = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Client = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Server != INVALID_SOCKET && Client != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    Loop = 1;
    ok(!setsockopt(Server, SOL_SOCKET, SO_REUSEADDR, (char *)&Loop, sizeof(Loop)), "SO_REUSEADDR failed %d\n", WSAGetLastError());
    ok(!setsockopt(Client, SOL_SOCKET, SO_REUSEADDR, (char *)&Loop, sizeof(Loop)), "SO_REUSEADDR failed %d\n", WSAGetLastError());
    Address.sin_family = AF_INET;
    ok(!bind(Server, (struct sockaddr *)&Address, sizeof(Address)), "bind failed %d\n", WSAGetLastError());
    ok(!bind(Client, (struct sockaddr *)&Address, sizeof(Address)), "bind failed %d\n", WSAGetLastError());
    ok(!getsockname(Server, (struct sockaddr *)&Address, &Length), "getsockname failed %d\n", WSAGetLastError());

    Loopback.sin_family = AF_INET;
    Loopback.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Loopback.sin_port = Address.sin_port;
    ok(sendto(Client, "ping", 4, 0, (struct sockaddr *)&Loopback, sizeof(Loopback)) == 4, "sendto failed %d\n", WSAGetLastError());
    ok(Arrived(Server, 1000), "the unicast datagram did not arrive\n");
    Length = sizeof(Peer);
    ok(!getsockname(Client, (struct sockaddr *)&Peer, &Length), "getsockname failed %d\n", WSAGetLastError());
    Peer.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(sendto(Server, "pong", 4, 0, (struct sockaddr *)&Peer, sizeof(Peer)) == 4, "sendto failed %d\n", WSAGetLastError());
    ok(Arrived(Client, 1000), "the reply did not arrive\n");

    Request.imr_multiaddr.s_addr = htonl(0xE00000FF);
    Request.imr_interface.s_addr = htonl(INADDR_ANY);
    Result = setsockopt(Server, IPPROTO_IP, IP_ADD_MEMBERSHIP, (char *)&Request, sizeof(Request));
    ok(Result == 0, "IP_ADD_MEMBERSHIP failed %d\n", WSAGetLastError());

    Group.sin_family = AF_INET;
    Group.sin_addr.s_addr = htonl(0xE00000FF);
    Group.sin_port = Address.sin_port;
    ok(sendto(Client, "ping", 4, 0, (struct sockaddr *)&Group, sizeof(Group)) == 4, "sendto failed %d\n", WSAGetLastError());
    ok(Arrived(Server, 1000), "the multicast datagram did not reach the member on this host\n");

    Loop = 0;
    ok(!setsockopt(Client, IPPROTO_IP, IP_MULTICAST_LOOP, (char *)&Loop, sizeof(Loop)), "IP_MULTICAST_LOOP failed %d\n", WSAGetLastError());
    ok(!setsockopt(Server, IPPROTO_IP, IP_MULTICAST_LOOP, (char *)&Loop, sizeof(Loop)), "IP_MULTICAST_LOOP failed %d\n", WSAGetLastError());
    ok(sendto(Client, "ping", 4, 0, (struct sockaddr *)&Group, sizeof(Group)) == 4, "sendto failed %d\n", WSAGetLastError());
    ok(!Arrived(Server, 300), "the datagram looped back with IP_MULTICAST_LOOP off\n");

    Loop = 1;
    setsockopt(Client, IPPROTO_IP, IP_MULTICAST_LOOP, (char *)&Loop, sizeof(Loop));
    setsockopt(Server, IPPROTO_IP, IP_MULTICAST_LOOP, (char *)&Loop, sizeof(Loop));
    ok(!setsockopt(Server, IPPROTO_IP, IP_DROP_MEMBERSHIP, (char *)&Request, sizeof(Request)), "IP_DROP_MEMBERSHIP failed %d\n", WSAGetLastError());
    ok(sendto(Client, "ping", 4, 0, (struct sockaddr *)&Group, sizeof(Group)) == 4, "sendto failed %d\n", WSAGetLastError());
    ok(!Arrived(Server, 300), "the datagram reached a socket that left the group\n");

    closesocket(Client);
    closesocket(Server);
    WSACleanup();
}
