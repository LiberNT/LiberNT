/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test dissolving the association of a connected datagram socket
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

static void
TestConnected(_In_ SOCKET Socket, _In_ SOCKET Receiver, _In_ int DisconnectFamily, _In_ PCSTR Name)
{
    struct sockaddr_in Peer, Unspecified, Name2;
    int Length, Result;

    ZeroMemory(&Peer, sizeof(Peer));
    Peer.sin_family = AF_INET;
    Peer.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Receiver, (struct sockaddr *)&Peer, sizeof(Peer)) == 0, "%s: bind failed: %d\n", Name, WSAGetLastError());
    Length = sizeof(Peer);
    ok(getsockname(Receiver, (struct sockaddr *)&Peer, &Length) == 0, "%s: getsockname failed: %d\n", Name, WSAGetLastError());

    ok(connect(Socket, (struct sockaddr *)&Peer, sizeof(Peer)) == 0, "%s: connect failed: %d\n", Name, WSAGetLastError());
    Length = sizeof(Name2);
    ok(getpeername(Socket, (struct sockaddr *)&Name2, &Length) == 0, "%s: getpeername failed: %d\n", Name, WSAGetLastError());

    ZeroMemory(&Unspecified, sizeof(Unspecified));
    Unspecified.sin_family = (ADDRESS_FAMILY)DisconnectFamily;
    WSASetLastError(0xdeadbeef);
    Result = connect(Socket, (struct sockaddr *)&Unspecified, sizeof(Unspecified));
    ok(Result == 0, "%s: disconnecting connect returned %d, error %d\n", Name, Result, WSAGetLastError());

    Length = sizeof(Name2);
    WSASetLastError(0xdeadbeef);
    Result = getpeername(Socket, (struct sockaddr *)&Name2, &Length);
    ok(Result == SOCKET_ERROR, "%s: getpeername returned %d after the disconnect\n", Name, Result);
    ok(WSAGetLastError() == WSAENOTCONN, "%s: getpeername error %d\n", Name, WSAGetLastError());

    WSASetLastError(0xdeadbeef);
    Result = send(Socket, "x", 1, 0);
    ok(Result == SOCKET_ERROR, "%s: send returned %d after the disconnect\n", Name, Result);
    ok(WSAGetLastError() == WSAENOTCONN, "%s: send error %d\n", Name, WSAGetLastError());

    Result = sendto(Socket, "y", 1, 0, (struct sockaddr *)&Peer, sizeof(Peer));
    ok(Result == 1, "%s: sendto returned %d, error %d\n", Name, Result, WSAGetLastError());
}

static void
TestUdpDisconnect(_In_ int DisconnectFamily, _In_ BOOL NonBlocking, _In_ PCSTR Name)
{
    WSADATA WsaData;
    SOCKET Socket, Receiver;
    u_long Mode = 1;

    ok(WSAStartup(MAKEWORD(2, 2), &WsaData) == 0, "WSAStartup failed\n");
    Receiver = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Receiver != INVALID_SOCKET && Socket != INVALID_SOCKET, "%s: socket failed: %d\n", Name, WSAGetLastError());
    if (NonBlocking && Socket != INVALID_SOCKET)
        ok(ioctlsocket(Socket, FIONBIO, &Mode) == 0, "%s: FIONBIO failed: %d\n", Name, WSAGetLastError());
    if (Receiver != INVALID_SOCKET && Socket != INVALID_SOCKET)
        TestConnected(Socket, Receiver, DisconnectFamily, Name);

    if (Socket != INVALID_SOCKET)
        closesocket(Socket);
    if (Receiver != INVALID_SOCKET)
        closesocket(Receiver);
    WSACleanup();
}

START_TEST(UdpDisconnect)
{
    TestUdpDisconnect(AF_UNSPEC, FALSE, "AF_UNSPEC");
    TestUdpDisconnect(AF_INET, FALSE, "AF_INET");
    TestUdpDisconnect(AF_UNSPEC, TRUE, "nonblocking AF_UNSPEC");
}
