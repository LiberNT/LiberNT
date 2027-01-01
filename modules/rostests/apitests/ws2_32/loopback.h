/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sockets on the loopback address for the provider tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ws2_32.h"
#include <mswsock.h>

static __inline SOCKET
TcpSocket(VOID)
{
    SOCKET Socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);

    ok(Socket != INVALID_SOCKET, "WSASocketW failed %d\n", WSAGetLastError());
    return Socket;
}

/* Bound to the loopback address; Name gets the port */
static __inline BOOL
BindLoopback(
    _In_ SOCKET Socket,
    _Out_ struct sockaddr_in *Name)
{
    int Length = sizeof(*Name);

    ZeroMemory(Name, sizeof(*Name));
    Name->sin_family = AF_INET;
    Name->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (struct sockaddr *)Name, sizeof(*Name)) || getsockname(Socket, (struct sockaddr *)Name, &Length))
    {
        ok(0, "a socket cannot be bound: %d\n", WSAGetLastError());
        return FALSE;
    }
    return TRUE;
}

static __inline SOCKET
LoopbackListener(
    _Out_ struct sockaddr_in *Name)
{
    SOCKET Socket = TcpSocket();

    if (BindLoopback(Socket, Name) && !listen(Socket, 5))
        return Socket;
    ok(0, "no listener: %d\n", WSAGetLastError());
    closesocket(Socket);
    return INVALID_SOCKET;
}

static __inline SOCKET
ConnectLoopback(
    _In_ const struct sockaddr_in *Name)
{
    SOCKET Socket = TcpSocket();

    ok(!connect(Socket, (const struct sockaddr *)Name, sizeof(*Name)), "connect failed %d\n", WSAGetLastError());
    return Socket;
}
