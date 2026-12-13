/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that a socket reports its peer as soon as its nonblocking connect is signaled
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

#define CONNECT_ROUNDS 300

START_TEST(ConnectPeerName)
{
    struct sockaddr_in Address, Peer;
    int Length = sizeof(Address), PeerLength;
    WSANETWORKEVENTS Events;
    SOCKET Listener, Socket, Accepted;
    WSAEVENT Event;
    ULONG Round, NotConnected = 0, Signaled = 0;
    WSADATA Data;
    int Error;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed %d\n", WSAGetLastError());
    ok(getsockname(Listener, (struct sockaddr *)&Address, &Length) == 0, "getsockname failed %d\n", WSAGetLastError());
    ok(listen(Listener, SOMAXCONN) == 0, "listen failed %d\n", WSAGetLastError());

    /* The wait is not alertable, so nothing but the connect itself runs between the event and getpeername */
    for (Round = 0; Round < CONNECT_ROUNDS; Round++)
    {
        Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        Event = WSACreateEvent();
        ok(WSAEventSelect(Socket, Event, FD_CONNECT) == 0, "WSAEventSelect failed %d\n", WSAGetLastError());
        if (connect(Socket, (struct sockaddr *)&Address, sizeof(Address)) == SOCKET_ERROR)
        {
            Error = WSAGetLastError();
            ok(Error == WSAEWOULDBLOCK, "connect error %d\n", Error);
        }
        if (WaitForSingleObject(Event, 120000) == WAIT_OBJECT_0 &&
            WSAEnumNetworkEvents(Socket, Event, &Events) == 0 &&
            (Events.lNetworkEvents & FD_CONNECT) && Events.iErrorCode[FD_CONNECT_BIT] == 0)
        {
            Signaled++;
            PeerLength = sizeof(Peer);
            if (getpeername(Socket, (struct sockaddr *)&Peer, &PeerLength) != 0 ||
                Peer.sin_port != Address.sin_port || Peer.sin_addr.s_addr != Address.sin_addr.s_addr)
            {
                NotConnected++;
            }
        }
        Accepted = accept(Listener, NULL, NULL);
        ok(Accepted != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
        closesocket(Accepted);
        closesocket(Socket);
        WSACloseEvent(Event);
    }

    ok(Signaled == CONNECT_ROUNDS, "%lu of %u connects were signaled as successful\n", Signaled, CONNECT_ROUNDS);
    ok(NotConnected == 0, "getpeername did not report the peer after %lu of %lu signaled connects\n", NotConnected, Signaled);

    closesocket(Listener);
    WSACleanup();
}
