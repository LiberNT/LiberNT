/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The TCP statistics count opens, established connections, segments and resets
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <winsock2.h>

#define PAIRS 4
#define TRANSFER_CHUNKS 16

static BOOL
OpenPair(SOCKET Listener, const struct sockaddr_in *Address, SOCKET *Client, SOCKET *Server)
{
    *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (*Client == INVALID_SOCKET)
        return FALSE;
    if (connect(*Client, (const struct sockaddr *)Address, sizeof(*Address)))
    {
        closesocket(*Client);
        return FALSE;
    }
    *Server = accept(Listener, NULL, NULL);
    if (*Server == INVALID_SOCKET)
    {
        closesocket(*Client);
        return FALSE;
    }
    return TRUE;
}

static void
CloseGracefully(SOCKET Client, SOCKET Server)
{
    char Byte;

    shutdown(Client, SD_SEND);
    while (recv(Server, &Byte, 1, 0) > 0)
        ;
    shutdown(Server, SD_SEND);
    while (recv(Client, &Byte, 1, 0) > 0)
        ;
    closesocket(Client);
    closesocket(Server);
}

START_TEST(GetTcpStatistics)
{
    MIB_TCPSTATS Before, Open, Data, Graceful, Aborted;
    SOCKET Listener, Client[PAIRS], Server[PAIRS];
    struct sockaddr_in Address;
    int Length = sizeof(Address), Index, Opened = 0;
    struct linger Linger = { 1, 0 };
    static char Buffer[65536];
    WSADATA WsaData;
    int Sent = 0, Received, Got, Chunk;

    ok(GetTcpStatistics(NULL) == ERROR_INVALID_PARAMETER, "a NULL buffer was accepted\n");
    ok(WSAStartup(MAKEWORD(2, 2), &WsaData) == 0, "WSAStartup failed\n");

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed %d\n", WSAGetLastError());
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(listen(Listener, PAIRS) == 0, "listen failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &Length) == 0, "getsockname failed %d\n", WSAGetLastError());

    ok(GetTcpStatistics(&Before) == NO_ERROR, "GetTcpStatistics failed\n");
    ok(Before.dwMaxConn == (DWORD)-1, "dwMaxConn is %lu\n", Before.dwMaxConn);

    for (Index = 0; Index < PAIRS; Index++)
    {
        if (!OpenPair(Listener, &Address, &Client[Index], &Server[Index]))
            break;
        Opened++;
    }
    ok(Opened == PAIRS, "opened %d of %d connections\n", Opened, PAIRS);

    ok(GetTcpStatistics(&Open) == NO_ERROR, "GetTcpStatistics failed\n");
    ok(Open.dwActiveOpens - Before.dwActiveOpens >= (DWORD)Opened, "active opens rose by %lu\n",
       Open.dwActiveOpens - Before.dwActiveOpens);
    ok(Open.dwPassiveOpens - Before.dwPassiveOpens >= (DWORD)Opened, "passive opens rose by %lu\n",
       Open.dwPassiveOpens - Before.dwPassiveOpens);
    ok(Open.dwCurrEstab >= (DWORD)(2 * Opened), "%lu established for %d loopback pairs\n", Open.dwCurrEstab, Opened);
    ok(Open.dwNumConns >= Open.dwCurrEstab, "%lu connections but %lu established\n", Open.dwNumConns, Open.dwCurrEstab);

    if (Opened)
    {
        for (Sent = 0, Index = 0; Index < TRANSFER_CHUNKS; Index++)
        {
            Got = send(Client[0], Buffer, sizeof(Buffer), 0);
            if (Got <= 0)
                break;
            Sent += Got;
            for (Received = 0; Received < Got; Received += Chunk)
            {
                Chunk = recv(Server[0], Buffer, sizeof(Buffer), 0);
                if (Chunk <= 0)
                    break;
            }
        }
        ok(Sent == TRANSFER_CHUNKS * (int)sizeof(Buffer), "sent %d bytes\n", Sent);
    }
    ok(GetTcpStatistics(&Data) == NO_ERROR, "GetTcpStatistics failed\n");
    ok(Data.dwOutSegs - Open.dwOutSegs >= TRANSFER_CHUNKS, "segments sent rose by %lu\n",
       Data.dwOutSegs - Open.dwOutSegs);
    ok(Data.dwInSegs - Open.dwInSegs >= TRANSFER_CHUNKS, "segments received rose by %lu\n",
       Data.dwInSegs - Open.dwInSegs);
    ok(Data.dwOutSegs - Open.dwOutSegs + PAIRS >= Data.dwInSegs - Open.dwInSegs,
       "loopback sent %lu segments but received %lu\n",
       Data.dwOutSegs - Open.dwOutSegs, Data.dwInSegs - Open.dwInSegs);

    for (Index = 1; Index < Opened; Index++)
        CloseGracefully(Client[Index], Server[Index]);
    ok(GetTcpStatistics(&Graceful) == NO_ERROR, "GetTcpStatistics failed\n");
    ok(Graceful.dwEstabResets - Data.dwEstabResets < (DWORD)(Opened - 1),
       "%d graceful closes counted %lu resets\n", Opened - 1, Graceful.dwEstabResets - Data.dwEstabResets);

    if (Opened)
    {
        setsockopt(Client[0], SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger));
        closesocket(Client[0]);
        Sleep(50);
        closesocket(Server[0]);
    }
    ok(GetTcpStatistics(&Aborted) == NO_ERROR, "GetTcpStatistics failed\n");
    ok(Aborted.dwEstabResets - Graceful.dwEstabResets >= 1, "an abortive close counted %lu resets\n",
       Aborted.dwEstabResets - Graceful.dwEstabResets);

    closesocket(Listener);
    WSACleanup();
}
