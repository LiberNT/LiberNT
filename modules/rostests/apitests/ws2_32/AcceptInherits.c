/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What an accepted socket takes over from the listener, and what the condition function is told
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

static struct sockaddr_in ListenerName;
static ULONG ConditionCalls;

static VOID
CheckOptions(
    _In_ PCSTR Kind,
    _In_ SOCKET Socket)
{
    LINGER Linger = { 0 };
    DWORD Value = 0;
    int Length = sizeof(Linger);

    ok(!getsockopt(Socket, SOL_SOCKET, SO_LINGER, (char *)&Linger, &Length), "%s: error %d\n", Kind, WSAGetLastError());
    ok(Linger.l_onoff == 1 && Linger.l_linger == 9, "%s: linger %u, %u\n", Kind, Linger.l_onoff, Linger.l_linger);
    Length = sizeof(Value);
    ok(!getsockopt(Socket, SOL_SOCKET, SO_SNDTIMEO, (char *)&Value, &Length), "%s: error %d\n", Kind, WSAGetLastError());
    ok(Value == 300, "%s: send timeout %lu\n", Kind, Value);
    Length = sizeof(Value);
    ok(!getsockopt(Socket, SOL_SOCKET, SO_OOBINLINE, (char *)&Value, &Length), "%s: error %d\n", Kind, WSAGetLastError());
    ok(Value == TRUE, "%s: urgent data inline %lu\n", Kind, Value);
    Length = sizeof(Value);
    ok(!getsockopt(Socket, SOL_SOCKET, SO_RCVBUF, (char *)&Value, &Length), "%s: error %d\n", Kind, WSAGetLastError());
    ok(Value == 0x3000, "%s: receive buffer %#lx\n", Kind, Value);
}

static SOCKET
ListenerWithOptions(VOID)
{
    SOCKET Listener = TcpSocket();
    LINGER Linger = { 1, 9 };
    DWORD Timeout = 300, Size = 0x3000;
    BOOL Inline = TRUE;

    ok(!setsockopt(Listener, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger)), "error %d\n", WSAGetLastError());
    ok(!setsockopt(Listener, SOL_SOCKET, SO_SNDTIMEO, (char *)&Timeout, sizeof(Timeout)), "error %d\n", WSAGetLastError());
    ok(!setsockopt(Listener, SOL_SOCKET, SO_OOBINLINE, (char *)&Inline, sizeof(Inline)), "error %d\n", WSAGetLastError());
    ok(!setsockopt(Listener, SOL_SOCKET, SO_RCVBUF, (char *)&Size, sizeof(Size)), "error %d\n", WSAGetLastError());
    BindLoopback(Listener, &ListenerName);
    ok(!listen(Listener, 5), "listen failed %d\n", WSAGetLastError());
    return Listener;
}

static VOID
Options(VOID)
{
    SOCKET Listener = ListenerWithOptions(), Client = ConnectLoopback(&ListenerName), Server;
    DWORD Timeout = 500;
    u_long NonBlocking = 1;
    fd_set Ready;
    char Byte;
    int Error;

    ok(!ioctlsocket(Listener, FIONBIO, &NonBlocking), "FIONBIO failed %d\n", WSAGetLastError());
    FD_ZERO(&Ready);
    FD_SET(Listener, &Ready);
    ok(select(0, &Ready, NULL, NULL, NULL) == 1, "select failed %d\n", WSAGetLastError());
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    CheckOptions("accept", Server);

    /* The timeout only keeps a socket that blocks from waiting forever */
    setsockopt(Server, SOL_SOCKET, SO_RCVTIMEO, (char *)&Timeout, sizeof(Timeout));
    Error = recv(Server, &Byte, 1, 0) == SOCKET_ERROR ? WSAGetLastError() : 0;
    ok(Error == WSAEWOULDBLOCK, "recv on the new socket: error %d\n", Error);
    closesocket(Server);
    closesocket(Client);
    closesocket(Listener);
}

static VOID
Events(VOID)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name), Client, Server;
    WSAEVENT Event = WSACreateEvent();
    WSANETWORKEVENTS Occurred = { 0 };

    ok(!WSAEventSelect(Listener, Event, FD_ACCEPT | FD_READ | FD_CLOSE), "WSAEventSelect failed %d\n", WSAGetLastError());
    Client = ConnectLoopback(&Name);
    ok(WaitForSingleObject(Event, 5000) == WAIT_OBJECT_0, "no event for the connection\n");
    Server = accept(Listener, NULL, NULL);
    ok(Server != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    WSAResetEvent(Event);
    ok(send(Client, "a", 1, 0) == 1, "send failed %d\n", WSAGetLastError());
    ok(WaitForSingleObject(Event, 5000) == WAIT_OBJECT_0, "no event for the data on the new socket\n");
    ok(!WSAEnumNetworkEvents(Server, NULL, &Occurred), "WSAEnumNetworkEvents failed %d\n", WSAGetLastError());
    ok(Occurred.lNetworkEvents & FD_READ, "events %#lx\n", Occurred.lNetworkEvents);
    closesocket(Server);
    closesocket(Client);
    closesocket(Listener);
    WSACloseEvent(Event);
}

static VOID
AcceptContext(VOID)
{
    SOCKET Listener = ListenerWithOptions(), Server = TcpSocket(), Client, Bad = (SOCKET)0x7FFFFFF0;
    GUID Id = WSAID_ACCEPTEX;
    OVERLAPPED Overlapped = { 0 };
    LPFN_ACCEPTEX AcceptExFunction;
    char Buffer[2 * (sizeof(struct sockaddr_in) + 16)];
    DWORD Bytes;
    BOOL Result;
    int Error;

    ok(!WSAIoctl(Listener, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), &AcceptExFunction, sizeof(AcceptExFunction), &Bytes,
                 NULL, NULL), "no AcceptEx: %d\n", WSAGetLastError());
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Result = AcceptExFunction(Listener, Server, Buffer, 0, sizeof(struct sockaddr_in) + 16, sizeof(struct sockaddr_in) + 16, &Bytes,
                              &Overlapped);
    ok(Result || WSAGetLastError() == ERROR_IO_PENDING, "AcceptEx failed %d\n", WSAGetLastError());
    Client = ConnectLoopback(&ListenerName);
    ok(WaitForSingleObject(Overlapped.hEvent, 5000) == WAIT_OBJECT_0, "AcceptEx does not end\n");

    Error = setsockopt(Server, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&Listener, 4) ? WSAGetLastError() : 0;
    ok(Error == WSAEFAULT, "a short handle: error %d\n", Error);
    Error = setsockopt(Server, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&Bad, sizeof(Bad)) ? WSAGetLastError() : 0;
    ok(Error == WSAENOTSOCK, "a bad handle: error %d\n", Error);
    ok(!setsockopt(Server, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&Listener, sizeof(Listener)), "error %d\n", WSAGetLastError());
    CheckOptions("AcceptEx", Server);
    closesocket(Server);
    closesocket(Client);
    closesocket(Listener);
    CloseHandle(Overlapped.hEvent);
}

static int CALLBACK
Condition(LPWSABUF CallerId, LPWSABUF CallerData, LPQOS CallerQos, LPQOS GroupQos, LPWSABUF CalleeId, LPWSABUF CalleeData,
          GROUP *Group, DWORD_PTR CallbackData)
{
    const struct sockaddr_in *Name = CalleeId ? (const struct sockaddr_in *)CalleeId->buf : NULL;

    ConditionCalls++;
    ok(Name && CalleeId->len == sizeof(*Name), "no address of the listener\n");
    if (Name && CalleeId->len == sizeof(*Name))
        ok(Name->sin_family == AF_INET && Name->sin_port == ListenerName.sin_port && Name->sin_addr.s_addr == htonl(INADDR_LOOPBACK),
           "the listener is %u, %#lx, port %u\n", Name->sin_family, Name->sin_addr.s_addr, ntohs(Name->sin_port));
    return (int)CallbackData;
}

static VOID
Conditions(VOID)
{
    static const struct { int Answer; int Error; } Answers[] = { { CF_REJECT, WSAECONNREFUSED }, { 77, WSAEINVAL }, { CF_ACCEPT, 0 } };
    SOCKET Listener, Client, Server, Datagram = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int Error;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Answers); i++)
    {
        Listener = LoopbackListener(&ListenerName);
        Client = ConnectLoopback(&ListenerName);
        ConditionCalls = 0;
        Server = WSAAccept(Listener, NULL, NULL, Condition, Answers[i].Answer);
        Error = Server == INVALID_SOCKET ? WSAGetLastError() : 0;
        ok(Error == Answers[i].Error, "answer %d: error %d\n", Answers[i].Answer, Error);
        ok(ConditionCalls == 1, "answer %d: %lu calls\n", Answers[i].Answer, ConditionCalls);
        if (Server != INVALID_SOCKET)
            closesocket(Server);
        closesocket(Client);
        closesocket(Listener);
    }
    Error = accept(Datagram, NULL, NULL) == INVALID_SOCKET ? WSAGetLastError() : 0;
    ok(Error == WSAEOPNOTSUPP, "accept on a datagram socket: error %d\n", Error);
    closesocket(Datagram);
}

START_TEST(AcceptInherits)
{
    WSADATA Data;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    Options();
    Events();
    AcceptContext();
    Conditions();
    WSACleanup();
}
