/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packet counters of an Ethernet interface follow the frames it sends and receives
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <stdlib.h>

#define DATAGRAMS 20
#define PAYLOAD 512

static BOOL
FindRoutedEthernet(NET_IFINDEX *Index, struct sockaddr_in *Source, struct sockaddr_in *Gateway)
{
    ULONG Size = 64 * 1024;
    IP_ADAPTER_ADDRESSES *List = malloc(Size), *Adapter;
    BOOL Found = FALSE;

    if (!List)
        return FALSE;
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, NULL, List, &Size) != NO_ERROR)
    {
        free(List);
        return FALSE;
    }
    for (Adapter = List; Adapter && !Found; Adapter = Adapter->Next)
    {
        if (Adapter->IfType != IF_TYPE_ETHERNET_CSMACD || Adapter->OperStatus != IfOperStatusUp ||
            !Adapter->FirstUnicastAddress || !Adapter->FirstGatewayAddress ||
            Adapter->FirstGatewayAddress->Address.lpSockaddr->sa_family != AF_INET)
        {
            continue;
        }
        *Index = Adapter->IfIndex;
        *Source = *(struct sockaddr_in *)Adapter->FirstUnicastAddress->Address.lpSockaddr;
        *Gateway = *(struct sockaddr_in *)Adapter->FirstGatewayAddress->Address.lpSockaddr;
        Found = TRUE;
    }
    free(List);
    return Found;
}

START_TEST(IfPacketCounters)
{
    WSADATA Wsa;
    NET_IFINDEX Index = 0;
    struct sockaddr_in Source, Gateway;
    MIB_IF_ROW2 Before, After;
    char Payload[PAYLOAD];
    SOCKET Socket;
    int Sent = 0, i;

    ok(WSAStartup(MAKEWORD(2, 2), &Wsa) == 0, "WSAStartup failed\n");
    if (!FindRoutedEthernet(&Index, &Source, &Gateway))
    {
        skip("no up Ethernet interface with an IPv4 gateway\n");
        WSACleanup();
        return;
    }

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Socket != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());
    Source.sin_port = 0;
    ok(bind(Socket, (struct sockaddr *)&Source, sizeof(Source)) == 0, "bind failed: %d\n", WSAGetLastError());
    Gateway.sin_port = htons(9);
    memset(Payload, 'L', sizeof(Payload));
    sendto(Socket, Payload, 1, 0, (struct sockaddr *)&Gateway, sizeof(Gateway));
    Sleep(200);

    ZeroMemory(&Before, sizeof(Before));
    Before.InterfaceIndex = Index;
    ok(GetIfEntry2(&Before) == NO_ERROR, "GetIfEntry2 failed\n");
    for (i = 0; i < DATAGRAMS; i++)
    {
        if (sendto(Socket, Payload, sizeof(Payload), 0, (struct sockaddr *)&Gateway, sizeof(Gateway)) == sizeof(Payload))
            Sent++;
    }
    ok(Sent == DATAGRAMS, "%d of %d datagrams sent\n", Sent, DATAGRAMS);
    Sleep(200);
    ZeroMemory(&After, sizeof(After));
    After.InterfaceIndex = Index;
    ok(GetIfEntry2(&After) == NO_ERROR, "GetIfEntry2 failed\n");

    ok(After.OutOctets - Before.OutOctets >= (ULONG64)DATAGRAMS * PAYLOAD, "sent %I64u bytes, expected at least %u\n",
       After.OutOctets - Before.OutOctets, DATAGRAMS * PAYLOAD);
    ok(After.OutUcastPkts - Before.OutUcastPkts >= DATAGRAMS, "sent %I64u unicast packets, expected at least %u\n",
       After.OutUcastPkts - Before.OutUcastPkts, DATAGRAMS);
    ok(After.OutUcastPkts + After.OutNUcastPkts > 0, "no packet counted as sent\n");
    ok(!After.InOctets || After.InUcastPkts + After.InNUcastPkts > 0,
       "%I64u bytes received in no packet\n", After.InOctets);

    closesocket(Socket);
    WSACleanup();
}
