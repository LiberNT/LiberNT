/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check observable loopback TCP half-close ordering
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "precomp.h"

enum shutdown_case { PeerReadsEof, PeerCloses, PeerCloseObserved };

static BOOL
ConnectLoopback(SOCKET *Listener, SOCKET *Client, SOCKET *Server)
{
    SOCKADDR_IN address = {0};
    int length = sizeof(address);

    *Server = INVALID_SOCKET;
    *Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (*Listener == INVALID_SOCKET || *Client == INVALID_SOCKET ||
        bind(*Listener, (SOCKADDR *)&address, length) || listen(*Listener, 1) ||
        getsockname(*Listener, (SOCKADDR *)&address, &length) ||
        connect(*Client, (SOCKADDR *)&address, length))
        return FALSE;
    *Server = accept(*Listener, NULL, NULL);
    return *Server != INVALID_SOCKET;
}

static BOOL
PreparePeer(enum shutdown_case Scenario, SOCKET *Client, SOCKET Server)
{
    DWORD timeout = 5000;
    u_long nonblocking = 1;
    char byte = 0;
    int result;

    if (Scenario == PeerReadsEof)
    {
        result = ioctlsocket(*Client, FIONBIO, &nonblocking);
        ok(!result, "FIONBIO failed: %d\n", WSAGetLastError());
        if (result)
            return FALSE;
        result = send(Server, "x", 1, 0);
        ok(result == 1, "send returned %d, error %d\n", result, WSAGetLastError());
        return result == 1;
    }

    result = closesocket(*Client);
    ok(!result, "closesocket failed: %d\n", WSAGetLastError());
    if (result)
        return FALSE;
    *Client = INVALID_SOCKET;
    if (Scenario != PeerCloseObserved)
        return TRUE;

    result = setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
    ok(!result, "SO_RCVTIMEO failed: %d\n", WSAGetLastError());
    if (result)
        return FALSE;
    result = recv(Server, &byte, 1, 0);
    ok(!result, "Expected peer EOF, got %d, error %d\n", result, WSAGetLastError());
    return !result;
}

static void
TestShutdown(enum shutdown_case Scenario)
{
    SOCKET listener, client, server;
    char byte = 0;
    int result;

    if (!ConnectLoopback(&listener, &client, &server))
    {
        ok(FALSE, "Loopback setup failed: %d\n", WSAGetLastError());
    }
    else if (PreparePeer(Scenario, &client, server))
    {
        result = shutdown(server, SD_SEND);
        ok(!result, "shutdown case %d returned %d, error %d\n", Scenario, result, WSAGetLastError());
        if (!result && Scenario == PeerReadsEof)
        {
            result = recv(client, &byte, 1, 0);
            ok(result == 1 && byte == 'x', "Expected data, got %d, error %d\n", result, WSAGetLastError());
            result = recv(client, &byte, 1, 0);
            ok(!result, "Expected EOF, got %d, error %d\n", result, WSAGetLastError());
        }
    }

    if (server != INVALID_SOCKET) closesocket(server);
    if (client != INVALID_SOCKET) closesocket(client);
    if (listener != INVALID_SOCKET) closesocket(listener);
}

/* Data the stack accepted before a send shutdown still reaches the peer ahead of its end */
static void
TestShutdownBehindBufferedSends(void)
{
    static char buffer[65536];
    SOCKET listener, client, server;
    DWORD timeout = 5000;
    u_long nonblocking = 1;
    int result, sent = 0, received = 0;

    if (!ConnectLoopback(&listener, &client, &server))
    {
        ok(FALSE, "Loopback setup failed: %d\n", WSAGetLastError());
    }
    else
    {
        result = ioctlsocket(client, FIONBIO, &nonblocking);
        ok(!result, "FIONBIO failed: %d\n", WSAGetLastError());
        while ((result = send(client, buffer, sizeof(buffer), 0)) > 0)
            sent += result;
        ok(result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK,
           "send returned %d, error %d\n", result, WSAGetLastError());
        ok(sent > 0, "No data accepted\n");
        result = shutdown(client, SD_SEND);
        ok(!result, "shutdown returned %d, error %d\n", result, WSAGetLastError());

        result = setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
        ok(!result, "SO_RCVTIMEO failed: %d\n", WSAGetLastError());
        while ((result = recv(server, buffer, sizeof(buffer), 0)) > 0)
            received += result;
        ok(result == 0, "Expected EOF, got %d, error %d\n", result, WSAGetLastError());
        ok(received == sent, "Received %d of %d bytes\n", received, sent);
    }

    if (server != INVALID_SOCKET) closesocket(server);
    if (client != INVALID_SOCKET) closesocket(client);
    if (listener != INVALID_SOCKET) closesocket(listener);
}

/* A send shutdown while another send still waits keeps the data accepted before it */
static void
TestShutdownBehindBlockedSend(void)
{
    static char buffer[65536];
    static char pending_buffer[65536];
    SOCKET listener, client, server;
    WSAOVERLAPPED overlapped = { 0 };
    WSABUF pending_send = { sizeof(pending_buffer), pending_buffer };
    DWORD timeout = 5000, bytes = 0, flags = 0;
    u_long mode = 1;
    BOOL pending;
    int result, sent = 0, received = 0;

    if (!ConnectLoopback(&listener, &client, &server))
    {
        ok(FALSE, "Loopback setup failed: %d\n", WSAGetLastError());
        return;
    }

    result = ioctlsocket(client, FIONBIO, &mode);
    ok(!result, "FIONBIO failed: %d\n", WSAGetLastError());
    while ((result = send(client, buffer, sizeof(buffer), 0)) > 0)
        sent += result;
    ok(result == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK,
       "send returned %d, error %d\n", result, WSAGetLastError());
    mode = 0;
    result = ioctlsocket(client, FIONBIO, &mode);
    ok(!result, "FIONBIO failed: %d\n", WSAGetLastError());

    overlapped.hEvent = WSACreateEvent();
    ok(overlapped.hEvent != WSA_INVALID_EVENT, "WSACreateEvent failed: %d\n", WSAGetLastError());
    result = WSASend(client, &pending_send, 1, &bytes, 0, &overlapped, NULL);
    pending = (result == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING);
    ok(pending, "The send did not wait: returned %d, error %d\n", result, WSAGetLastError());

    result = shutdown(client, SD_SEND);
    ok(!result, "shutdown returned %d, error %d\n", result, WSAGetLastError());

    result = setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));
    ok(!result, "SO_RCVTIMEO failed: %d\n", WSAGetLastError());
    while ((result = recv(server, buffer, sizeof(buffer), 0)) > 0)
        received += result;
    ok(result == 0, "Expected EOF, got %d, error %d\n", result, WSAGetLastError());
    ok(received >= sent, "Received %d of the %d bytes accepted before the shutdown\n", received, sent);

    if (pending)
    {
        ok(WSAWaitForMultipleEvents(1, &overlapped.hEvent, TRUE, 5000, FALSE) == WSA_WAIT_EVENT_0, "The send did not end\n");
        ok(WSAGetOverlappedResult(client, &overlapped, &bytes, FALSE, &flags) && bytes == sizeof(pending_buffer),
           "The waiting send returned %lu bytes, error %d\n", bytes, WSAGetLastError());
        ok(received == sent + (int)sizeof(pending_buffer), "Received %d of %d bytes\n", received, sent + (int)sizeof(pending_buffer));
    }

    if (overlapped.hEvent != WSA_INVALID_EVENT)
        WSACloseEvent(overlapped.hEvent);
    closesocket(server);
    closesocket(client);
    closesocket(listener);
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
    TestShutdownBehindBufferedSends();
    TestShutdownBehindBlockedSend();
    WSACleanup();
}
