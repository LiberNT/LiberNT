/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise independent UDP receive queues and endpoint reuse.
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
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

static SOCKET
CheckDelivery(SOCKET First, SOCKET Second, SOCKET Sender, struct sockaddr_in *A, struct sockaddr_in *B)
{
    char pending;
    int window = 1, error;

    SendMarker(Sender, A, '1');
    SendMarker(Sender, A, '2');
    ExpectMarker(First, '1');
    ExpectMarker(First, '2');

    error = setsockopt(First, SOL_SOCKET, SO_RCVBUF, (char *)&window, sizeof(window));
    ok(!error, "SO_RCVBUF failed: %d\n", WSAGetLastError());
    SendMarker(Sender, A, '3');
    SendMarker(Sender, A, '4');
    SendMarker(Sender, B, 'B');
    ExpectMarker(Second, 'B');
    ExpectMarker(First, '3');
    SendMarker(Sender, A, 'C');
    error = recv(First, &pending, 1, MSG_PEEK);
    ok(error == 1, "Expected a queued datagram before close, got %d\n", error);
    error = closesocket(First);
    ok(!error, "closesocket failed: %d\n", WSAGetLastError());
    error = recv(First, &pending, 1, 0);
    ok(error == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK,
       "recv on closed socket returned %d, error %d\n", error, WSAGetLastError());

    First = OpenReceiver(A);
    ok(First != INVALID_SOCKET, "Rebind failed: %d\n", WSAGetLastError());
    if (First != INVALID_SOCKET)
    {
        SendMarker(Sender, A, 'N');
        ExpectMarker(First, 'N');
    }
    return First;
}

START_TEST(udpdelivery)
{
    struct sockaddr_in a = {0}, b;
    SOCKET first, second, sender;
    WSADATA data;
    int error;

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
    if (first != INVALID_SOCKET && second != INVALID_SOCKET && sender != INVALID_SOCKET)
        first = CheckDelivery(first, second, sender, &a, &b);

    if (sender != INVALID_SOCKET) closesocket(sender);
    if (first != INVALID_SOCKET) closesocket(first);
    if (second != INVALID_SOCKET) closesocket(second);
    WSACleanup();
}
