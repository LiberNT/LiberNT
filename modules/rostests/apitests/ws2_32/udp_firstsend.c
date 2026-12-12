/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the first datagram sent by a loopback-bound UDP socket
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ws2_32.h"

#define FIRST_PING_COUNT 4
#define ARRIVAL_TIMEOUT_MS 2000

static
SOCKET
OpenLoopbackUdp(
    _Out_ struct sockaddr_in *Address)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int Length = sizeof(*Address);

    if (Socket == INVALID_SOCKET)
        return Socket;

    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (const struct sockaddr *)Address, sizeof(*Address)) != 0)
    {
        int Error = WSAGetLastError();
        closesocket(Socket);
        WSASetLastError(Error);
        return INVALID_SOCKET;
    }
    if (getsockname(Socket, (struct sockaddr *)Address, &Length) != 0)
    {
        int Error = WSAGetLastError();
        closesocket(Socket);
        WSASetLastError(Error);
        return INVALID_SOCKET;
    }
    return Socket;
}

static
int
SendText(
    _In_ SOCKET Socket,
    _In_ const struct sockaddr_in *To,
    _In_ PCSTR Text)
{
    return sendto(Socket, Text, (int)strlen(Text), 0, (const struct sockaddr *)To, sizeof(*To));
}

static
VOID
ExpectText(
    _In_ SOCKET Socket,
    _In_ const struct sockaddr_in *SenderAddress,
    _In_ PCSTR Expected,
    _In_ PCSTR Step)
{
    struct sockaddr_in From;
    struct timeval Timeout;
    fd_set ReadSet;
    char Buffer[32];
    int FromLength, Length;

    FD_ZERO(&ReadSet);
    FD_SET(Socket, &ReadSet);
    Timeout.tv_sec = ARRIVAL_TIMEOUT_MS / 1000;
    Timeout.tv_usec = (ARRIVAL_TIMEOUT_MS % 1000) * 1000;
    Length = select(0, &ReadSet, NULL, NULL, &Timeout);
    ok(Length == 1, "%s: select returned %d, error %d\n", Step, Length, WSAGetLastError());
    if (Length != 1)
        return;

    FromLength = sizeof(From);
    ZeroMemory(&From, sizeof(From));
    Length = recvfrom(Socket, Buffer, sizeof(Buffer) - 1, 0, (struct sockaddr *)&From, &FromLength);
    ok(Length == (int)strlen(Expected), "%s: recvfrom returned %d, error %d\n", Step, Length, WSAGetLastError());
    if (Length < 0)
        return;

    Buffer[Length] = ANSI_NULL;
    ok(!strcmp(Buffer, Expected), "%s: received \"%s\", expected \"%s\"\n", Step, Buffer, Expected);
    ok(From.sin_family == AF_INET, "%s: source family %u\n", Step, (unsigned int)From.sin_family);
    ok(From.sin_addr.s_addr == htonl(INADDR_LOOPBACK),
       "%s: source address 0x%08lx\n", Step, (ULONG)ntohl(From.sin_addr.s_addr));
    ok(From.sin_port == SenderAddress->sin_port,
       "%s: source port %u, expected %u\n", Step, (unsigned int)ntohs(From.sin_port), (unsigned int)ntohs(SenderAddress->sin_port));
}

static
VOID
TestBoundClientFirstSend(VOID)
{
    struct sockaddr_in ServerAddress, ClientAddress, To;
    SOCKET Server, Client;
    int Index, Length;

    Server = OpenLoopbackUdp(&ServerAddress);
    ok(Server != INVALID_SOCKET, "server bind failed with %d\n", WSAGetLastError());
    Client = OpenLoopbackUdp(&ClientAddress);
    ok(Client != INVALID_SOCKET, "client bind failed with %d\n", WSAGetLastError());
    if (Server == INVALID_SOCKET || Client == INVALID_SOCKET)
    {
        if (Server != INVALID_SOCKET) closesocket(Server);
        if (Client != INVALID_SOCKET) closesocket(Client);
        return;
    }

    ok(ServerAddress.sin_addr.s_addr == htonl(INADDR_LOOPBACK),
       "server bound to 0x%08lx instead of loopback\n", (ULONG)ntohl(ServerAddress.sin_addr.s_addr));
    ok(ServerAddress.sin_port != 0, "server has no ephemeral port\n");
    ok(ClientAddress.sin_addr.s_addr == htonl(INADDR_LOOPBACK),
       "client bound to 0x%08lx instead of loopback\n", (ULONG)ntohl(ClientAddress.sin_addr.s_addr));
    ok(ClientAddress.sin_port != 0, "client has no ephemeral port\n");

    To = ServerAddress;
    for (Index = 0; Index < FIRST_PING_COUNT; Index++)
    {
        char Step[32];
        char Text[16];

        sprintf(Step, "send %d", Index);
        sprintf(Text, "PING%04d", Index);
        Length = SendText(Client, &To, Text);
        ok(Length == (int)strlen(Text), "%s: sendto returned %d, error %d\n", Step, Length, WSAGetLastError());
        ExpectText(Server, &ClientAddress, Text, Step);
    }

    closesocket(Server);
    closesocket(Client);
}

static
VOID
TestSecondClientFirstSend(VOID)
{
    struct sockaddr_in ServerAddress, FirstAddress, SecondAddress, To;
    SOCKET Server, First, Second;
    int Length;

    Server = OpenLoopbackUdp(&ServerAddress);
    ok(Server != INVALID_SOCKET, "server bind failed with %d\n", WSAGetLastError());
    First = OpenLoopbackUdp(&FirstAddress);
    ok(First != INVALID_SOCKET, "first client bind failed with %d\n", WSAGetLastError());
    Second = OpenLoopbackUdp(&SecondAddress);
    ok(Second != INVALID_SOCKET, "second client bind failed with %d\n", WSAGetLastError());
    if (Server == INVALID_SOCKET || First == INVALID_SOCKET || Second == INVALID_SOCKET)
    {
        if (Server != INVALID_SOCKET) closesocket(Server);
        if (First != INVALID_SOCKET) closesocket(First);
        if (Second != INVALID_SOCKET) closesocket(Second);
        return;
    }

    To = ServerAddress;
    Length = SendText(First, &To, "first-one");
    ok(Length == 9, "first client: sendto returned %d, error %d\n", Length, WSAGetLastError());
    ExpectText(Server, &FirstAddress, "first-one", "first client");

    Length = SendText(Second, &To, "second-one");
    ok(Length == 10, "second client: sendto returned %d, error %d\n", Length, WSAGetLastError());
    ExpectText(Server, &SecondAddress, "second-one", "second client");

    closesocket(Server);
    closesocket(First);
    closesocket(Second);
}

START_TEST(udp_firstsend)
{
    WSADATA WsaData;
    int Error;

    Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Error == 0, "WSAStartup failed with %d\n", Error);
    if (Error != 0)
        return;

    TestBoundClientFirstSend();
    TestSecondClientFirstSend();
    WSACleanup();
}
