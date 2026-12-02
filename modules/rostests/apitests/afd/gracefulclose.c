/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check observable loopback TCP half-close ordering
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "precomp.h"

enum shutdown_case { PeerReadsEof, PeerCloses, PeerCloseObserved };

static void
TestShutdown(enum shutdown_case Scenario)
{
    SOCKET listener = INVALID_SOCKET, client = INVALID_SOCKET, server = INVALID_SOCKET;
    SOCKADDR_IN address = {0};
    int length = sizeof(address), result;
    DWORD timeout = 5000;
    u_long nonblocking = 1;
    char byte = 0;

    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (listener == INVALID_SOCKET || client == INVALID_SOCKET ||
        bind(listener, (SOCKADDR *)&address, length) || listen(listener, 1) ||
        getsockname(listener, (SOCKADDR *)&address, &length) ||
        connect(client, (SOCKADDR *)&address, length) ||
        (server = accept(listener, NULL, NULL)) == INVALID_SOCKET)
    {
        ok(FALSE, "Loopback setup failed: %d\n", WSAGetLastError());
        goto done;
    }

    if (Scenario == PeerReadsEof)
    {
        result = ioctlsocket(client, FIONBIO, &nonblocking);
        ok(!result, "FIONBIO failed: %d\n", WSAGetLastError());
        if (result) goto done;
        result = send(server, "x", 1, 0);
        ok(result == 1, "send returned %d, error %d\n", result, WSAGetLastError());
        if (result != 1) goto done;
    }
    else
    {
        result = closesocket(client);
        ok(!result, "closesocket failed: %d\n", WSAGetLastError());
        if (result) goto done;
        client = INVALID_SOCKET;
        if (Scenario == PeerCloseObserved)
        {
            result = setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
            ok(!result, "SO_RCVTIMEO failed: %d\n", WSAGetLastError());
            if (result) goto done;
            result = recv(server, &byte, 1, 0);
            ok(!result, "Expected peer EOF, got %d, error %d\n", result, WSAGetLastError());
            if (result) goto done;
        }
    }

    result = shutdown(server, SD_SEND);
    ok(!result, "shutdown case %d returned %d, error %d\n", Scenario, result, WSAGetLastError());
    if (!result && Scenario == PeerReadsEof)
    {
        result = recv(client, &byte, 1, 0);
        ok(result == 1 && byte == 'x', "Expected data, got %d, error %d\n", result, WSAGetLastError());
        result = recv(client, &byte, 1, 0);
        ok(!result, "Expected EOF, got %d, error %d\n", result, WSAGetLastError());
    }

done:
    if (server != INVALID_SOCKET) closesocket(server);
    if (client != INVALID_SOCKET) closesocket(client);
    if (listener != INVALID_SOCKET) closesocket(listener);
}

START_TEST(gracefulclose)
{
    WSADATA data;
    int error = WSAStartup(MAKEWORD(2, 2), &data);
    ok(!error, "WSAStartup returned %d\n", error);
    if (error) return;
    TestShutdown(PeerReadsEof);
    TestShutdown(PeerCloses);
    TestShutdown(PeerCloseObserved);
    WSACleanup();
}
