/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that a UDP receive flood at an open socket does not starve TCP input
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"
#include <winsock2.h>
#include <ws2tcpip.h>

#define FLOOD_DATAGRAMS 4000
#define TCP_PINGS 200

typedef struct _ECHO_SERVER
{
    SOCKET Socket;
    HANDLE Thread;
    volatile LONG Stop;
    volatile LONG Errors;
} ECHO_SERVER;

typedef struct _FLOOD
{
    SOCKET Socket;
    HANDLE Thread;
    struct sockaddr_in Target;
    volatile LONG Stop;
    volatile LONG Sent;
} FLOOD;

static DWORD WINAPI
EchoServerProc(
    _In_ LPVOID Parameter)
{
    ECHO_SERVER *Server = Parameter;
    char Buffer[256];
    int Got;

    while (!Server->Stop)
    {
        Got = recv(Server->Socket, Buffer, sizeof(Buffer), 0);
        if (Got <= 0)
            break;
        if (send(Server->Socket, Buffer, Got, 0) != Got)
            break;
    }
    return 0;
}

static DWORD WINAPI
FloodProc(
    _In_ LPVOID Parameter)
{
    FLOOD *Flood = Parameter;
    char Datagram[64];

    memset(Datagram, 0x5a, sizeof(Datagram));
    while (!Flood->Stop)
    {
        int Result = sendto(Flood->Socket,
                            Datagram,
                            sizeof(Datagram),
                            0,
                            (struct sockaddr *)&Flood->Target,
                            sizeof(Flood->Target));
        if (Result == sizeof(Datagram))
            InterlockedIncrement(&Flood->Sent);
    }
    return 0;
}

static SOCKET
ConnectLoopback(
    _In_ USHORT Port)
{
    SOCKET Client;
    struct sockaddr_in Addr;

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Client == INVALID_SOCKET)
        return INVALID_SOCKET;

    memset(&Addr, 0, sizeof(Addr));
    Addr.sin_family = AF_INET;
    Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Addr.sin_port = htons(Port);
    if (connect(Client, (struct sockaddr *)&Addr, sizeof(Addr)) != 0)
    {
        closesocket(Client);
        return INVALID_SOCKET;
    }
    return Client;
}

static SOCKET
ListenLoopback(
    _Out_ PUSHORT Port)
{
    SOCKET Listener;
    struct sockaddr_in Addr;
    int AddrLen = sizeof(Addr);

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
        return INVALID_SOCKET;

    memset(&Addr, 0, sizeof(Addr));
    Addr.sin_family = AF_INET;
    Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Addr.sin_port = 0;
    if (bind(Listener, (struct sockaddr *)&Addr, sizeof(Addr)) != 0 ||
        listen(Listener, 1) != 0 ||
        getsockname(Listener, (struct sockaddr *)&Addr, &AddrLen) != 0)
    {
        closesocket(Listener);
        return INVALID_SOCKET;
    }

    *Port = ntohs(Addr.sin_port);
    return Listener;
}

static int
MeasureTcpPings(
    _In_ SOCKET Client,
    _In_ int Count)
{
    char Out[8] = "pong";
    char In[8];
    int Done = 0;
    int i;

    for (i = 0; i < Count; i++)
    {
        int Got;
        if (send(Client, Out, 4, 0) != 4)
            break;
        Got = recv(Client, In, 4, 0);
        if (Got != 4)
            break;
        Done++;
    }
    return Done;
}

/*
 * Measure TCP echo round trips on loopback while a UDP flood targets either
 * an open socket (whose receive queue fills up) or a closed port. On Windows
 * the flood at the open socket costs some CPU but TCP keeps making progress
 * at a substantial fraction of its unflooded rate; before the fix the single
 * receive worker was busy completing user-visible UDP delivery and concurrent
 * TCP input stalled.
 */
static void
TestFloodStarvation(
    _In_ BOOL OpenTarget,
    _Out_ int* PingsDuringFlood,
    _Out_ LONG* FloodSent)
{
    SOCKET Listener = INVALID_SOCKET;
    SOCKET ServerSide = INVALID_SOCKET;
    SOCKET Client = INVALID_SOCKET;
    SOCKET UdpSink = INVALID_SOCKET;
    ECHO_SERVER Server;
    FLOOD Flood;
    USHORT Port = 0;
    USHORT UdpPort = 0;
    struct sockaddr_in Addr;
    int AddrLen;
    int Baseline;
    int During;

    *PingsDuringFlood = 0;
    *FloodSent = 0;

    Listener = ListenLoopback(&Port);
    ok(Listener != INVALID_SOCKET, "listen failed with %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        return;

    Client = ConnectLoopback(Port);
    ok(Client != INVALID_SOCKET, "connect failed with %d\n", WSAGetLastError());
    ServerSide = accept(Listener, NULL, NULL);
    ok(ServerSide != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Client == INVALID_SOCKET || ServerSide == INVALID_SOCKET)
        goto Cleanup;

    ZeroMemory(&Server, sizeof(Server));
    Server.Socket = ServerSide;
    Server.Thread = CreateThread(NULL, 0, EchoServerProc, &Server, 0, NULL);
    ok(Server.Thread != NULL, "echo thread failed with %lu\n", GetLastError());

    UdpSink = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(UdpSink != INVALID_SOCKET, "udp socket failed with %d\n", WSAGetLastError());
    if (UdpSink == INVALID_SOCKET)
        goto Cleanup;

    memset(&Addr, 0, sizeof(Addr));
    Addr.sin_family = AF_INET;
    Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (OpenTarget)
    {
        Addr.sin_port = 0;
        if (bind(UdpSink, (struct sockaddr *)&Addr, sizeof(Addr)) != 0)
            goto Cleanup;
        AddrLen = sizeof(Addr);
        if (getsockname(UdpSink, (struct sockaddr *)&Addr, &AddrLen) != 0)
            goto Cleanup;
    }
    else
    {
        /* closed port: bind a probe socket, remember the port, close it */
        Addr.sin_port = 0;
        if (bind(UdpSink, (struct sockaddr *)&Addr, sizeof(Addr)) != 0)
            goto Cleanup;
        AddrLen = sizeof(Addr);
        if (getsockname(UdpSink, (struct sockaddr *)&Addr, &AddrLen) != 0)
            goto Cleanup;
        closesocket(UdpSink);
        UdpSink = INVALID_SOCKET;
    }
    UdpPort = ntohs(Addr.sin_port);

    /* warm up and measure the unflooded rate over a fixed iteration count */
    Baseline = MeasureTcpPings(Client, TCP_PINGS);
    ok(Baseline == TCP_PINGS, "baseline TCP echo broke after %d of %d pings\n", Baseline, TCP_PINGS);

    ZeroMemory(&Flood, sizeof(Flood));
    Flood.Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Flood.Socket != INVALID_SOCKET, "flood socket failed with %d\n", WSAGetLastError());
    Flood.Target = Addr;
    Flood.Target.sin_port = htons(UdpPort);
    Flood.Thread = CreateThread(NULL, 0, FloodProc, &Flood, 0, NULL);
    ok(Flood.Thread != NULL, "flood thread failed with %lu\n", GetLastError());
    if (Flood.Thread == NULL)
        goto Cleanup;

    /* let the flood reach steady state, then measure TCP progress */
    Sleep(500);
    InterlockedExchange(&Flood.Sent, 0);
    During = MeasureTcpPings(Client, TCP_PINGS);

    InterlockedExchange(&Flood.Stop, 1);
    WaitForSingleObject(Flood.Thread, 5000);
    closesocket(Flood.Socket);

    *PingsDuringFlood = During;
    *FloodSent = Flood.Sent;

Cleanup:
    if (Server.Thread)
    {
        InterlockedExchange(&Server.Stop, 1);
        shutdown(ServerSide, SD_BOTH);
        WaitForSingleObject(Server.Thread, 5000);
        CloseHandle(Server.Thread);
    }
    if (Flood.Thread)
        CloseHandle(Flood.Thread);
    if (ServerSide != INVALID_SOCKET)
        closesocket(ServerSide);
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (UdpSink != INVALID_SOCKET)
        closesocket(UdpSink);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
}

START_TEST(udpflood)
{
    WSADATA WsaData;
    int Result;
    int OpenPings;
    int ClosedPings;
    LONG OpenSent;
    LONG ClosedSent;

    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Result == 0, "WSAStartup failed with %d\n", Result);
    if (Result != 0)
        return;

    /* control: flooding a closed port must not disturb TCP anywhere */
    TestFloodStarvation(FALSE, &ClosedPings, &ClosedSent);
    trace("closed-port flood: %d/%d pings during flood, %ld datagrams sent\n",
          ClosedPings, TCP_PINGS, ClosedSent);
    ok(ClosedPings == TCP_PINGS, "closed-port flood disturbed TCP: %d of %d pings\n", ClosedPings, TCP_PINGS);

    /* the discriminating case: flooding an open socket must not starve TCP */
    TestFloodStarvation(TRUE, &OpenPings, &OpenSent);
    trace("open-socket flood: %d/%d pings during flood, %ld datagrams sent\n",
          OpenPings, TCP_PINGS, OpenSent);
    ok(OpenSent > 100, "flood did not reach the target: %ld datagrams\n", OpenSent);
    ok(OpenPings >= TCP_PINGS / 2, "open-socket UDP flood starved TCP input: %d of %d pings\n", OpenPings, TCP_PINGS);

    WSACleanup();
}
