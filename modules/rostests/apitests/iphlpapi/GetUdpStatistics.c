/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The UDP statistics count delivered, sent and unclaimed datagrams and the bound addresses
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <iphlpapi.h>
#include <winsock2.h>

#define DATAGRAMS 8

static SOCKET
OpenBound(struct sockaddr_in *Address)
{
    SOCKET Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int Length = sizeof(*Address);
    DWORD Timeout = 1000;

    if (Socket == INVALID_SOCKET)
        return INVALID_SOCKET;
    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (struct sockaddr *)Address, sizeof(*Address)) ||
        getsockname(Socket, (struct sockaddr *)Address, &Length) ||
        setsockopt(Socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout)))
    {
        closesocket(Socket);
        return INVALID_SOCKET;
    }
    return Socket;
}

START_TEST(GetUdpStatistics)
{
    MIB_UDPSTATS Before, Bound, Data, Unclaimed;
    struct sockaddr_in ReceiverAddress, SenderAddress;
    SOCKET Receiver, Sender;
    WSADATA WsaData;
    char Buffer[64] = "udp statistics";
    int Index, Sent = 0, Received = 0, Wait;
    DWORD Error = NO_ERROR;

    ok(GetUdpStatistics(NULL) == ERROR_INVALID_PARAMETER, "a NULL buffer was accepted\n");
    ok(WSAStartup(MAKEWORD(2, 2), &WsaData) == 0, "WSAStartup failed\n");
    ok(GetUdpStatistics(&Before) == NO_ERROR, "GetUdpStatistics failed\n");

    Receiver = OpenBound(&ReceiverAddress);
    ok(Receiver != INVALID_SOCKET, "could not bind the receiver %d\n", WSAGetLastError());
    Sender = OpenBound(&SenderAddress);
    ok(Sender != INVALID_SOCKET, "could not bind the sender %d\n", WSAGetLastError());
    if (Receiver == INVALID_SOCKET || Sender == INVALID_SOCKET)
    {
        closesocket(Receiver);
        closesocket(Sender);
        WSACleanup();
        return;
    }

    ok(GetUdpStatistics(&Bound) == NO_ERROR, "GetUdpStatistics failed\n");
    ok(Bound.dwNumAddrs >= 2, "%lu addresses with two bound sockets\n", Bound.dwNumAddrs);

    for (Index = 0; Index < DATAGRAMS; Index++)
    {
        if (sendto(Sender, Buffer, sizeof(Buffer), 0, (struct sockaddr *)&ReceiverAddress,
                   sizeof(ReceiverAddress)) == sizeof(Buffer))
        {
            Sent++;
        }
        if (recv(Receiver, Buffer, sizeof(Buffer), 0) == sizeof(Buffer))
            Received++;
    }
    ok(Sent == DATAGRAMS, "sent %d of %d datagrams\n", Sent, DATAGRAMS);
    ok(Received == DATAGRAMS, "received %d of %d datagrams\n", Received, DATAGRAMS);

    ok(GetUdpStatistics(&Data) == NO_ERROR, "GetUdpStatistics failed\n");
    ok(Data.dwOutDatagrams - Bound.dwOutDatagrams >= (DWORD)Sent, "datagrams sent rose by %lu for %d\n",
       Data.dwOutDatagrams - Bound.dwOutDatagrams, Sent);
    ok(Data.dwInDatagrams - Bound.dwInDatagrams >= (DWORD)Received, "datagrams received rose by %lu for %d\n",
       Data.dwInDatagrams - Bound.dwInDatagrams, Received);

    closesocket(Receiver);
    ok(sendto(Sender, Buffer, sizeof(Buffer), 0, (struct sockaddr *)&ReceiverAddress,
              sizeof(ReceiverAddress)) == sizeof(Buffer), "sendto a closed port failed %d\n", WSAGetLastError());
    for (Wait = 0; Wait < 50; Wait++)
    {
        Error = GetUdpStatistics(&Unclaimed);
        if (Error != NO_ERROR || Unclaimed.dwNoPorts != Data.dwNoPorts)
            break;
        Sleep(10);
    }
    ok(Error == NO_ERROR, "GetUdpStatistics failed %lu\n", Error);
    ok(Unclaimed.dwNoPorts - Data.dwNoPorts >= 1, "a datagram to a closed port left dwNoPorts at %lu\n",
       Unclaimed.dwNoPorts);

    closesocket(Sender);
    WSACleanup();
}
