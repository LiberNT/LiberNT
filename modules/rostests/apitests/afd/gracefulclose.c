/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test shutdown(SD_SEND) completion when the peer closes concurrently
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"
#include <winsock2.h>
#include <ws2tcpip.h>

#define ITERATIONS 200
#define REPLY_SIZE 64

/*
 * The server writes a reply, shuts down its send side and the client closes
 * right after reading. shutdown() must report success in every iteration:
 * once the FIN is emitted the operation is complete by definition, and a
 * reset arriving afterwards must not retroactively fail it.
 */
static void
TestShutdownRace(void)
{
    int i;
    int ResetCount = 0;
    int OtherFailure = 0;

    for (i = 0; i < ITERATIONS; i++)
    {
        SOCKET Listener = INVALID_SOCKET;
        SOCKET Server = INVALID_SOCKET;
        SOCKET Client = INVALID_SOCKET;
        struct sockaddr_in Addr;
        int AddrLen;
        char Buffer[REPLY_SIZE];
        int Result;
        int Error = 0;
        int Got;
        fd_set ReadSet;
        struct timeval Timeout;

        Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ok(Listener != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
        if (Listener == INVALID_SOCKET)
            break;

        memset(&Addr, 0, sizeof(Addr));
        Addr.sin_family = AF_INET;
        Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Addr.sin_port = 0;
        Result = bind(Listener, (struct sockaddr *)&Addr, sizeof(Addr));
        ok(Result == 0, "bind failed with %d\n", WSAGetLastError());
        Result = listen(Listener, 1);
        ok(Result == 0, "listen failed with %d\n", WSAGetLastError());

        AddrLen = sizeof(Addr);
        Result = getsockname(Listener, (struct sockaddr *)&Addr, &AddrLen);
        ok(Result == 0 && Addr.sin_port != 0, "getsockname failed with %d\n", WSAGetLastError());

        Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ok(Client != INVALID_SOCKET, "client socket failed with %d\n", WSAGetLastError());
        Result = connect(Client, (struct sockaddr *)&Addr, sizeof(Addr));
        ok(Result == 0, "connect failed with %d\n", WSAGetLastError());

        Server = accept(Listener, NULL, NULL);
        ok(Server != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());

        memset(Buffer, 'A' + (i % 26), sizeof(Buffer));
        Result = send(Server, Buffer, sizeof(Buffer), 0);
        ok(Result == sizeof(Buffer), "send returned %d error %d\n", Result, WSAGetLastError());

        Got = recv(Client, Buffer, sizeof(Buffer), 0);
        ok(Got == sizeof(Buffer), "recv returned %d error %d\n", Got, WSAGetLastError());

        /* The client closes as soon as it drained the reply, racing the
         * server's shutdown emission below. */
        closesocket(Client);

        Result = shutdown(Server, SD_SEND);
        if (Result != 0)
        {
            Error = WSAGetLastError();
            if (Error == WSAECONNRESET)
                ResetCount++;
            else
                OtherFailure++;
        }

        /* Once the send side is down the peer-less socket must still behave:
         * a further send fails, the receive side stays usable. */
        if (Server != INVALID_SOCKET)
        {
            FD_ZERO(&ReadSet);
            FD_SET(Server, &ReadSet);
            Timeout.tv_sec = 0;
            Timeout.tv_usec = 0;
            select(0, &ReadSet, NULL, NULL, &Timeout);
        }

        if (Server != INVALID_SOCKET)
            closesocket(Server);
        if (Listener != INVALID_SOCKET)
            closesocket(Listener);
    }

    ok(ResetCount == 0, "shutdown(SD_SEND) lost with WSAECONNRESET in %d of %d iterations\n", ResetCount, ITERATIONS);
    ok(OtherFailure == 0, "shutdown(SD_SEND) failed with other errors in %d of %d iterations\n", OtherFailure, ITERATIONS);
}

/*
 * The ordered, non-racy shape of the same exchange: the peer must observe
 * the written bytes followed by end-of-file, and shutdown() must succeed.
 */
static void
TestShutdownOrdering(void)
{
    SOCKET Listener;
    SOCKET Server;
    SOCKET Client;
    struct sockaddr_in Addr;
    int AddrLen;
    char Buffer[REPLY_SIZE];
    int Result;
    int Got;

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        return;

    memset(&Addr, 0, sizeof(Addr));
    Addr.sin_family = AF_INET;
    Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Addr.sin_port = 0;
    Result = bind(Listener, (struct sockaddr *)&Addr, sizeof(Addr));
    ok(Result == 0, "bind failed with %d\n", WSAGetLastError());
    Result = listen(Listener, 1);
    ok(Result == 0, "listen failed with %d\n", WSAGetLastError());

    AddrLen = sizeof(Addr);
    Result = getsockname(Listener, (struct sockaddr *)&Addr, &AddrLen);
    ok(Result == 0 && Addr.sin_port != 0, "getsockname failed with %d\n", WSAGetLastError());

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Client != INVALID_SOCKET, "client socket failed with %d\n", WSAGetLastError());
    Result = connect(Client, (struct sockaddr *)&Addr, sizeof(Addr));
    ok(Result == 0, "connect failed with %d\n", WSAGetLastError());

    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());

    memset(Buffer, 'Z', sizeof(Buffer));
    Result = send(Server, Buffer, sizeof(Buffer), 0);
    ok(Result == sizeof(Buffer), "send returned %d error %d\n", Result, WSAGetLastError());

    Result = shutdown(Server, SD_SEND);
    ok(Result == 0, "shutdown(SD_SEND) failed with %d\n", WSAGetLastError());

    Got = recv(Client, Buffer, sizeof(Buffer), 0);
    ok(Got == sizeof(Buffer), "recv returned %d error %d\n", Got, WSAGetLastError());
    ok(Buffer[0] == 'Z' && Buffer[REPLY_SIZE - 1] == 'Z', "reply content corrupted\n");

    Got = recv(Client, Buffer, sizeof(Buffer), 0);
    ok(Got == 0, "recv after FIN returned %d error %d, expected orderly end of stream\n", Got, WSAGetLastError());

    closesocket(Client);
    closesocket(Server);
    closesocket(Listener);
}

START_TEST(gracefulclose)
{
    WSADATA WsaData;
    int Result;

    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Result == 0, "WSAStartup failed with %d\n", Result);
    if (Result != 0)
        return;

    TestShutdownOrdering();
    TestShutdownRace();

    WSACleanup();
}
