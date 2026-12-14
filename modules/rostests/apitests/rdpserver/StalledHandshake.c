/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Remote Desktop server ends a connection that stalls before it signs in
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <openssl/ssl.h>
#include <apitest.h>
#include "rdpclient.h"

#define CLOSE_LIMIT_MS 150000

static SOCKET
ConnectionRequest(VOID)
{
    static const BYTE Request[] = { 3, 0, 0, 19, 14, 0xE0, 0, 0, 0, 0, 0, 1, 0, 8, 0, 0x0B, 0, 0, 0 };
    struct sockaddr_in Address = { 0 };
    BYTE Reply[64];
    SOCKET Socket;
    int Got;

    Address.sin_family = AF_INET;
    Address.sin_port = htons(3389);
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Socket == INVALID_SOCKET)
        return INVALID_SOCKET;
    if (connect(Socket, (struct sockaddr *)&Address, sizeof(Address)) ||
        send(Socket, (const char *)Request, sizeof(Request), 0) != sizeof(Request) ||
        (Got = recv(Socket, (char *)Reply, sizeof(Reply), 0)) != 19 || Reply[5] != 0xD0 || Reply[11] != 2)
    {
        closesocket(Socket);
        return INVALID_SOCKET;
    }
    return Socket;
}

static BOOL
ClosedByServer(SOCKET Socket)
{
    DWORD Start = GetTickCount();
    char Buffer[4096];
    struct timeval Timeout = { 1, 0 };
    fd_set Read;

    while (GetTickCount() - Start < CLOSE_LIMIT_MS)
    {
        FD_ZERO(&Read);
        FD_SET(Socket, &Read);
        if (select(0, &Read, NULL, NULL, &Timeout) == 1 && recv(Socket, Buffer, sizeof(Buffer), 0) <= 0)
        {
            trace("closed after %lu ms\n", GetTickCount() - Start);
            return TRUE;
        }
    }
    return FALSE;
}

static VOID
StallInTls(VOID)
{
    static const BYTE Record[] = { 0x16, 3, 1, 2, 0 };
    SOCKET Socket = ConnectionRequest();

    ok(Socket != INVALID_SOCKET, "the server did not answer the connection request\n");
    if (Socket == INVALID_SOCKET)
        return;
    ok(send(Socket, (const char *)Record, sizeof(Record), 0) == sizeof(Record), "cannot start the TLS handshake\n");
    ok(ClosedByServer(Socket), "the server kept a connection that stopped in the TLS handshake\n");
    closesocket(Socket);
}

static VOID
StallInNla(VOID)
{
    SOCKET Socket = ConnectionRequest();
    SSL_CTX *Context;
    SSL *Ssl = NULL;

    ok(Socket != INVALID_SOCKET, "the server did not answer the connection request\n");
    if (Socket == INVALID_SOCKET)
        return;
    Context = SSL_CTX_new(TLS_client_method());
    if (Context)
        Ssl = SSL_new(Context);
    ok(Ssl != NULL, "cannot create a TLS client\n");
    if (Ssl && SSL_set_fd(Ssl, (int)Socket) == 1)
    {
        ok(SSL_connect(Ssl) == 1, "the TLS handshake failed\n");
        ok(ClosedByServer(Socket), "the server kept a connection that sent nothing after TLS\n");
    }
    SSL_free(Ssl);
    SSL_CTX_free(Context);
    closesocket(Socket);
}

START_TEST(StalledHandshake)
{
    RDP_TEST_SETUP Setup;

    if (!RdpTestStart(&Setup))
        return;
    StallInTls();
    StallInNla();
    RdpTestEnd(&Setup);
}
