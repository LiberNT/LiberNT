/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What send returns on a connection that the peer has closed or reset
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

static
BOOL
CreateTcpPair(
    _Out_ SOCKET *Client,
    _Out_ SOCKET *Server)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener;

    *Client = *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
        return FALSE;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0 &&
        getsockname(Listener, (struct sockaddr *)&Address, &Length) == 0 &&
        listen(Listener, 1) == 0)
    {
        *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (*Client != INVALID_SOCKET && connect(*Client, (struct sockaddr *)&Address, sizeof(Address)) == 0)
            *Server = accept(Listener, NULL, NULL);
    }
    closesocket(Listener);
    if (*Server != INVALID_SOCKET)
        return TRUE;
    if (*Client != INVALID_SOCKET)
        closesocket(*Client);
    return FALSE;
}

static
void
CheckBroken(
    _In_ SOCKET Client,
    _In_ BOOL Orderly,
    _In_ const char *When)
{
    char Buffer[16] = { 0 };
    int Result, Error;

    WSASetLastError(0);
    Result = send(Client, Buffer, sizeof(Buffer), 0);
    Error = WSAGetLastError();
    ok(Result == SOCKET_ERROR, "orderly %d, %s: send returned %d\n", Orderly, When, Result);
    ok(Error == (Orderly ? WSAECONNABORTED : WSAECONNRESET), "orderly %d, %s: send gave error %d\n", Orderly, When, Error);
}

/* The peer goes away in order or with a reset; the connection is gone for sends once one of them has failed, whatever is received after that */
static
void
TestPeerGone(
    _In_ BOOL Orderly,
    _In_ BOOL Immediate)
{
    struct linger Linger = { 1, 0 };
    static char Data[4096];
    SOCKET Client, Server;
    char Byte;
    u_long Argument = 1;
    int Result, Error;

    if (!CreateTcpPair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    if (!Orderly)
        ok(setsockopt(Server, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger)) == 0, "setsockopt failed with %d\n", WSAGetLastError());
    ok(closesocket(Server) == 0, "closesocket failed with %d\n", WSAGetLastError());

    WSASetLastError(0);
    Result = recv(Client, &Byte, 1, 0);
    Error = WSAGetLastError();
    ok(Result == (Orderly ? 0 : SOCKET_ERROR), "orderly %d: recv returned %d\n", Orderly, Result);
    if (!Orderly)
        ok(Error == WSAECONNRESET, "recv gave error %d\n", Error);

    /* After an orderly close this side may still send, and learns of the closed peer from its answer */
    do
        Result = send(Client, Data, sizeof(Data), 0);
    while (Result > 0);
    Error = WSAGetLastError();
    ok(Result == SOCKET_ERROR, "orderly %d: the last send returned %d\n", Orderly, Result);
    ok(Error == (Orderly ? WSAECONNABORTED : WSAECONNRESET), "orderly %d: the last send gave error %d\n", Orderly, Error);

    if (Immediate)
        ok(ioctlsocket(Client, FIONBIO, &Argument) == 0, "ioctlsocket failed with %d\n", WSAGetLastError());
    CheckBroken(Client, Orderly, "after a failed send");

    WSASetLastError(0);
    Result = recv(Client, &Byte, 1, 0);
    Error = WSAGetLastError();
    ok(Result == SOCKET_ERROR, "orderly %d: recv after the failed sends returned %d\n", Orderly, Result);
    ok(Error == (Orderly ? WSAECONNABORTED : WSAECONNRESET), "orderly %d: recv after the failed sends gave error %d\n", Orderly, Error);
    CheckBroken(Client, Orderly, "after a receive");
    CheckBroken(Client, Orderly, "again");

    closesocket(Client);
}

START_TEST(SendAfterReset)
{
    WSADATA Data;

    if (WSAStartup(MAKEWORD(2, 2), &Data))
    {
        skip("WSAStartup failed\n");
        return;
    }

    TestPeerGone(TRUE, FALSE);
    TestPeerGone(TRUE, TRUE);
    TestPeerGone(FALSE, FALSE);
    TestPeerGone(FALSE, TRUE);

    WSACleanup();
}
