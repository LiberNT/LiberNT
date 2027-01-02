/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests when select reports a connected stream socket as writable
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"

enum { STATE_CONNECTED, STATE_FULL, STATE_DRAINED, STATE_SHUTDOWN, STATE_FULL_SHUTDOWN, STATE_SHUTDOWN_DRAINED, STATE_PEER_SHUTDOWN, STATE_PEER_RESET, STATE_COUNT };

static const char *const StateNames[] = { "connected", "full", "drained", "shutdown", "full shutdown", "shutdown drained", "peer shutdown", "peer reset" };
static const BOOL Writable[] = { TRUE, FALSE, TRUE, TRUE, FALSE, TRUE, TRUE, TRUE };

static BOOL
CreatePair(SOCKET *Client, SOCKET *Server)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address);
    SOCKET Listener;

    *Client = *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (Listener == INVALID_SOCKET)
        return FALSE;

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) &&
        !getsockname(Listener, (struct sockaddr *)&Address, &Length) &&
        !listen(Listener, 1))
    {
        *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (*Client != INVALID_SOCKET && !connect(*Client, (struct sockaddr *)&Address, sizeof(Address)))
            *Server = accept(Listener, NULL, NULL);
    }
    closesocket(Listener);
    if (*Server != INVALID_SOCKET)
        return TRUE;
    if (*Client != INVALID_SOCKET)
        closesocket(*Client);
    return FALSE;
}

static int
SelectWrite(SOCKET Socket, LONG Seconds)
{
    struct timeval Time = { Seconds, 0 };
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    return select(0, NULL, &Set, NULL, &Time);
}

static VOID
TestState(ULONG State, BOOL NonBlocking)
{
    static char Buffer[65536];
    const char *Mode = NonBlocking ? "non-blocking" : "blocking";
    struct linger Linger = { 1, 0 };
    SOCKET Client, Server;
    u_long Enable = 1, Disable = 0;
    ULONG Total = 0, Received = 0;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    ioctlsocket(Client, FIONBIO, &Enable);
    switch (State)
    {
        case STATE_FULL:
        case STATE_FULL_SHUTDOWN:
        case STATE_SHUTDOWN_DRAINED:
        case STATE_DRAINED:
            while ((Result = send(Client, Buffer, sizeof(Buffer), 0)) > 0)
                Total += Result;
            ok(WSAGetLastError() == WSAEWOULDBLOCK, "%s: error %d\n", Mode, WSAGetLastError());
            if (State == STATE_FULL)
                break;
            if (State != STATE_DRAINED)
            {
                Result = shutdown(Client, SD_SEND);
                ok(Result == 0, "%s: shutdown error %d\n", Mode, WSAGetLastError());
                if (State == STATE_FULL_SHUTDOWN)
                    break;
            }
            while (Received < Total && (Result = recv(Server, Buffer, sizeof(Buffer), 0)) > 0)
                Received += Result;
            ok(Received == Total, "%s: received %lu of %lu\n", Mode, Received, Total);
            break;

        case STATE_SHUTDOWN:
            Result = shutdown(Client, SD_SEND);
            ok(Result == 0, "%s: shutdown error %d\n", Mode, WSAGetLastError());
            break;

        case STATE_PEER_SHUTDOWN:
        case STATE_PEER_RESET:
            if (State == STATE_PEER_RESET)
            {
                setsockopt(Server, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger));
                closesocket(Server);
                Server = INVALID_SOCKET;
            }
            else
            {
                shutdown(Server, SD_SEND);
            }
            ioctlsocket(Client, FIONBIO, &Disable);
            Result = recv(Client, Buffer, 1, 0);
            ok(Result == (State == STATE_PEER_RESET ? SOCKET_ERROR : 0), "%s %s: recv %d\n", Mode, StateNames[State], Result);
            break;
    }

    ioctlsocket(Client, FIONBIO, NonBlocking ? &Enable : &Disable);
    /* A drained socket becomes writable when the last acknowledgement arrives */
    Result = SelectWrite(Client, State == STATE_DRAINED || State == STATE_SHUTDOWN_DRAINED ? 5 : 0);
    ok(Result == Writable[State], "%s %s: select %d\n", Mode, StateNames[State], Result);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
        closesocket(Server);
}

static LONG
NetworkEvents(SOCKET Socket, WSAEVENT Event)
{
    WSANETWORKEVENTS Events = { 0 };

    if (WSAEnumNetworkEvents(Socket, Event, &Events) == SOCKET_ERROR)
        return -WSAGetLastError();
    return Events.lNetworkEvents;
}

/* The end of sending is no new chance to write */
static VOID
TestEvents(BOOL Full)
{
    static char Buffer[65536];
    SOCKET Client, Server;
    WSAEVENT Event;
    LONG Events;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    Event = WSACreateEvent();
    Result = WSAEventSelect(Client, Event, FD_WRITE);
    ok(Result == 0, "full %d: WSAEventSelect error %d\n", Full, WSAGetLastError());
    Events = NetworkEvents(Client, Event);
    ok(Events == FD_WRITE, "full %d: first events %lx\n", Full, Events);
    if (Full)
    {
        while (send(Client, Buffer, sizeof(Buffer), 0) > 0)
            ;
        ok(WSAGetLastError() == WSAEWOULDBLOCK, "send error %d\n", WSAGetLastError());
    }
    Result = shutdown(Client, SD_SEND);
    ok(Result == 0, "full %d: shutdown error %d\n", Full, WSAGetLastError());
    Events = NetworkEvents(Client, Event);
    ok(Events == 0, "full %d: events after shutdown %lx\n", Full, Events);
    Result = WSAEventSelect(Client, Event, FD_WRITE);
    ok(Result == 0, "full %d: second WSAEventSelect error %d\n", Full, WSAGetLastError());
    Events = NetworkEvents(Client, Event);
    ok(Events == 0, "full %d: events after the second WSAEventSelect %lx\n", Full, Events);
    WSACloseEvent(Event);
    closesocket(Client);
    closesocket(Server);
}

static DWORD WINAPI
SelectThread(PVOID Parameter)
{
    return SelectWrite((SOCKET)Parameter, 10);
}

/* A select that waits for room ends when the peer reads, also after the end of sending */
static VOID
TestWaiting(VOID)
{
    static char Buffer[65536];
    SOCKET Client, Server;
    u_long Enable = 1;
    HANDLE Thread;
    DWORD Code = 0;
    int Result;

    if (!CreatePair(&Client, &Server))
    {
        skip("No connection\n");
        return;
    }

    ioctlsocket(Client, FIONBIO, &Enable);
    while (send(Client, Buffer, sizeof(Buffer), 0) > 0)
        ;
    Thread = CreateThread(NULL, 0, SelectThread, (PVOID)Client, 0, NULL);
    Result = shutdown(Client, SD_SEND);
    ok(Result == 0, "shutdown error %d\n", WSAGetLastError());
    while (recv(Server, Buffer, sizeof(Buffer), 0) > 0)
        ;
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Code);
    ok(Code == 1, "waiting select %lu\n", Code);
    CloseHandle(Thread);
    closesocket(Client);
    closesocket(Server);
}

static VOID
TestDatagram(VOID)
{
    struct sockaddr_in Address = { 0 };
    int Length = sizeof(Address), Result;
    SOCKET Socket;

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(Socket, (struct sockaddr *)&Address, sizeof(Address));
    getsockname(Socket, (struct sockaddr *)&Address, &Length);
    Result = connect(Socket, (struct sockaddr *)&Address, sizeof(Address));
    ok(Result == 0, "connect error %d\n", WSAGetLastError());
    Result = SelectWrite(Socket, 0);
    ok(Result == 1, "datagram: select %d\n", Result);
    Result = shutdown(Socket, SD_SEND);
    ok(Result == 0, "datagram: shutdown error %d\n", WSAGetLastError());
    Result = SelectWrite(Socket, 0);
    ok(Result == 1, "datagram after shutdown: select %d\n", Result);
    closesocket(Socket);
}

START_TEST(SelectWritable)
{
    WSADATA WsaData;
    ULONG State;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("No Winsock\n");
        return;
    }
    for (State = 0; State < STATE_COUNT; State++)
    {
        TestState(State, FALSE);
        TestState(State, TRUE);
    }
    TestEvents(FALSE);
    TestEvents(TRUE);
    TestWaiting();
    TestDatagram();
    WSACleanup();
}
