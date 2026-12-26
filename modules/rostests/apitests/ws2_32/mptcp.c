/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify explicit MPTCP selection, negotiation and TCP fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <libernt/ws2mptcp.h>

static
void
CheckProtocol(
    SOCKET Socket,
    int Expected)
{
    int Value = -1;
    int Length = sizeof(Value);
    int Result = getsockopt(Socket, IPPROTO_TCP, TCP_IS_MPTCP, (char *)&Value, &Length);

    ok(Result == 0, "TCP_IS_MPTCP failed with %d\n", WSAGetLastError());
    ok(Length == sizeof(Value), "returned length %d\n", Length);
    ok(Value == Expected, "negotiated %d, expected %d\n", Value, Expected);
}

static
BOOL
Transfer(
    SOCKET Sender,
    SOCKET Receiver,
    char Fill)
{
    char Data[4096], Received[sizeof(Data)];
    int Offset, Count;

    memset(Data, Fill, sizeof(Data));
    Count = send(Sender, Data, sizeof(Data), 0);
    ok(Count == sizeof(Data), "sent %d bytes, error %d\n", Count, WSAGetLastError());
    if (Count != sizeof(Data))
        return FALSE;
    for (Offset = 0; Offset < sizeof(Data); Offset += Count)
    {
        Count = recv(Receiver, Received + Offset, sizeof(Data) - Offset, 0);
        ok(Count > 0, "recv returned %d at %d, error %d\n", Count, Offset, WSAGetLastError());
        if (Count <= 0)
            return FALSE;
    }
    ok(!memcmp(Data, Received, sizeof(Data)), "stream payload changed\n");
    return TRUE;
}

static
void
Exercise(
    int Family,
    int ListenProtocol,
    int ConnectProtocol)
{
    struct sockaddr_storage Address = {0};
    struct sockaddr *Peer = (struct sockaddr *)&Address;
    int Length, Result;
    int Expected = ListenProtocol == IPPROTO_MPTCP && ConnectProtocol == IPPROTO_MPTCP;
    SOCKET Listener, Client, Server = INVALID_SOCKET;
    char Byte;

    trace("family %d listener %d client %d\n", Family, ListenProtocol, ConnectProtocol);
    Address.ss_family = Family;
    if (Family == AF_INET6)
    {
        ((struct sockaddr_in6 *)&Address)->sin6_addr.u.Byte[15] = 1;
        Length = sizeof(struct sockaddr_in6);
    }
    else
    {
        ((struct sockaddr_in *)&Address)->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Length = sizeof(struct sockaddr_in);
    }

    Listener = socket(Family, SOCK_STREAM, ListenProtocol);
    ok(Listener != INVALID_SOCKET, "listener socket error %d\n", WSAGetLastError());
    Client = socket(Family, SOCK_STREAM, ConnectProtocol);
    ok(Client != INVALID_SOCKET, "client socket error %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET || Client == INVALID_SOCKET)
        goto Cleanup;
    Result = bind(Listener, Peer, Length);
    ok(Result == 0, "bind error %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    Result = getsockname(Listener, Peer, &Length);
    ok(Result == 0, "getsockname error %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    Result = listen(Listener, 1);
    ok(Result == 0, "listen error %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    Result = connect(Client, Peer, Length);
    ok(Result == 0, "connect error %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept error %d\n", WSAGetLastError());
    if (Server == INVALID_SOCKET)
        goto Cleanup;
    CheckProtocol(Client, Expected);
    CheckProtocol(Server, Expected);
    if (!Transfer(Client, Server, 'A') || !Transfer(Server, Client, 'B'))
        goto Cleanup;
    CheckProtocol(Client, Expected);
    CheckProtocol(Server, Expected);
    Result = shutdown(Client, SD_SEND);
    ok(Result == 0, "shutdown error %d\n", WSAGetLastError());
    if (!Result)
    {
        Result = recv(Server, &Byte, 1, 0);
        ok(Result == 0, "expected EOF, got %d\n", Result);
        if (!Result)
            Transfer(Server, Client, 'C');
    }

Cleanup:
    if (Server != INVALID_SOCKET)
        closesocket(Server);
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
}

static
void
CheckCatalog(void)
{
    WSAPROTOCOL_INFOW *Entries;
    DWORD Size = 0;
    int Index, Count, V4 = 0, V6 = 0;

    Count = WSAEnumProtocolsW(NULL, NULL, &Size);
    ok(Count == SOCKET_ERROR && Size, "catalog size %lu, result %d\n", Size, Count);
    if (!Size)
        return;
    Entries = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Entries != NULL, "catalog allocation failed\n");
    if (!Entries)
        return;
    Count = WSAEnumProtocolsW(NULL, Entries, &Size);
    ok(Count > 0, "protocol enumeration failed with %d\n", WSAGetLastError());
    for (Index = 0; Index < Count; ++Index)
    {
        if (Entries[Index].iProtocol != IPPROTO_MPTCP)
            continue;
        ok(Entries[Index].iSocketType == SOCK_STREAM, "socket type %d\n", Entries[Index].iSocketType);
        V4 += Entries[Index].iAddressFamily == AF_INET;
        V6 += Entries[Index].iAddressFamily == AF_INET6;
    }
    ok(V4 == 1 && V6 == 1, "MPTCP providers IPv4 %d IPv6 %d out of %d\n", V4, V6, Count);
    HeapFree(GetProcessHeap(), 0, Entries);
}

START_TEST(mptcp)
{
    WSADATA Data;
    int Families[] = {AF_INET, AF_INET6};
    unsigned int Index;
    int Result = WSAStartup(MAKEWORD(2, 2), &Data);

    ok(Result == 0, "WSAStartup returned %d\n", Result);
    if (Result)
        return;
    CheckCatalog();
    for (Index = 0; Index < ARRAYSIZE(Families); Index++)
    {
        int Family = Families[Index];
        SOCKET Datagram = socket(Family, SOCK_DGRAM, IPPROTO_MPTCP);

        ok(Datagram == INVALID_SOCKET, "unexpected datagram socket\n");
        if (Datagram != INVALID_SOCKET)
            closesocket(Datagram);
        Exercise(Family, IPPROTO_MPTCP, IPPROTO_MPTCP);
        Exercise(Family, IPPROTO_TCP, IPPROTO_MPTCP);
        Exercise(Family, IPPROTO_MPTCP, IPPROTO_TCP);
        Exercise(Family, 0, 0);
    }
    WSACleanup();
}
