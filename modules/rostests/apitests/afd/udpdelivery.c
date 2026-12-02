/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     SPDX-License-Identifier: GPL-2.0-or-later
 * PURPOSE:     Exercise independent UDP receive queues and endpoint reuse.
 */

#include "precomp.h"

static SOCKET
OpenReceiver(struct sockaddr_in *Address)
{
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    DWORD timeout = 5000;
    int length = sizeof(*Address);

    if (s != INVALID_SOCKET &&
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&timeout, sizeof(timeout)) == 0 &&
        bind(s, (struct sockaddr *)Address, sizeof(*Address)) == 0 &&
        getsockname(s, (struct sockaddr *)Address, &length) == 0)
        return s;

    if (s != INVALID_SOCKET)
        closesocket(s);
    return INVALID_SOCKET;
}

static void
SendMarker(SOCKET Sender, struct sockaddr_in *Address, char Marker)
{
    int sent = sendto(Sender, &Marker, 1, 0, (struct sockaddr *)Address, sizeof(*Address));
    ok(sent == 1, "sendto(%c) returned %d\n", Marker, sent);
}

static void
ExpectMarker(SOCKET Receiver, char Expected)
{
    char marker = 0;
    int received = recv(Receiver, &marker, 1, 0);
    ok(received == 1 && marker == Expected,
       "Expected %c, got %d bytes with marker %#x\n", Expected, received, marker);
}

START_TEST(udpdelivery)
{
    struct sockaddr_in a = {0}, b;
    SOCKET first, second, sender;
    WSADATA data;
    char pending;
    int window = 1, error;

    error = WSAStartup(MAKEWORD(2, 2), &data);
    ok(!error, "WSAStartup returned %d\n", error);
    if (error) return;

    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    b = a;
    first = OpenReceiver(&a);
    second = OpenReceiver(&b);
    sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(first != INVALID_SOCKET && second != INVALID_SOCKET && sender != INVALID_SOCKET,
       "Socket setup failed: %d\n", WSAGetLastError());
    if (first == INVALID_SOCKET || second == INVALID_SOCKET || sender == INVALID_SOCKET)
        goto done;

    SendMarker(sender, &a, '1');
    SendMarker(sender, &a, '2');
    ExpectMarker(first, '1');
    ExpectMarker(first, '2');

    error = setsockopt(first, SOL_SOCKET, SO_RCVBUF, (char *)&window, sizeof(window));
    ok(!error, "SO_RCVBUF failed: %d\n", WSAGetLastError());
    SendMarker(sender, &a, '3');
    SendMarker(sender, &a, '4');
    SendMarker(sender, &b, 'B');
    ExpectMarker(second, 'B');
    ExpectMarker(first, '3');
    SendMarker(sender, &a, 'C');
    error = recv(first, &pending, 1, MSG_PEEK);
    ok(error == 1, "Expected a queued datagram before close, got %d\n", error);
    error = closesocket(first);
    ok(!error, "closesocket failed: %d\n", WSAGetLastError());
    error = recv(first, &pending, 1, 0);
    ok(error == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK,
       "recv on closed socket returned %d, error %d\n", error, WSAGetLastError());
    first = OpenReceiver(&a);
    ok(first != INVALID_SOCKET, "Rebind failed: %d\n", WSAGetLastError());
    if (first != INVALID_SOCKET)
    {
        SendMarker(sender, &a, 'N');
        ExpectMarker(first, 'N');
    }

done:
    if (sender != INVALID_SOCKET) closesocket(sender);
    if (first != INVALID_SOCKET) closesocket(first);
    if (second != INVALID_SOCKET) closesocket(second);
    WSACleanup();
}
