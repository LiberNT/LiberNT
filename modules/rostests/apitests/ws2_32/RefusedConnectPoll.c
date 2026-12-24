/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WSAPoll and SO_ERROR report a connection that was refused
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ws2_32.h"

#define REFUSED (POLLWRNORM | POLLERR | POLLHUP)

typedef struct _POLL_CALL
{
    WSAPOLLFD Poll[2];
    int Result, Error;
} POLL_CALL;

static int SocketError(SOCKET Socket)
{
    int Error = -1, Length = sizeof(Error);

    ok(!getsockopt(Socket, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length), "getsockopt failed with %d\n", WSAGetLastError());
    ok(Length == sizeof(Error), "the length is %d\n", Length);
    return Error;
}

static BOOL StartConnect(SOCKET Client, const struct sockaddr_in *Address)
{
    int Result = connect(Client, (const struct sockaddr *)Address, sizeof(*Address));
    int Error = Result ? WSAGetLastError() : NO_ERROR;

    ok(Result == SOCKET_ERROR && Error == WSAEWOULDBLOCK, "connect returned %d, error %d\n", Result, Error);
    return Result == SOCKET_ERROR && Error == WSAEWOULDBLOCK;
}

/* a socket and an event that is set once its connect has ended */
static BOOL OpenClient(SOCKET *Client, WSAEVENT *Event)
{
    *Event = WSACreateEvent();
    ok(*Event != WSA_INVALID_EVENT, "WSACreateEvent failed with %d\n", WSAGetLastError());
    *Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(*Client != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (*Event != WSA_INVALID_EVENT && *Client != INVALID_SOCKET)
    {
        if (!WSAEventSelect(*Client, *Event, FD_CONNECT))
            return TRUE;
        ok(FALSE, "WSAEventSelect failed with %d\n", WSAGetLastError());
    }
    if (*Client != INVALID_SOCKET)
        closesocket(*Client);
    if (*Event != WSA_INVALID_EVENT)
        WSACloseEvent(*Event);
    return FALSE;
}

#define LIMIT 300000  /* only a test that fails waits this long */

static BOOL WaitForAnswer(WSAEVENT Event)
{
    DWORD Result = WaitForSingleObject(Event, LIMIT);

    ok(Result == WAIT_OBJECT_0, "WaitForSingleObject returned %lu, error %lu\n", Result, GetLastError());
    return Result == WAIT_OBJECT_0;
}

/* the poll comes after the answer */
static void TestPoll(const struct sockaddr_in *Address)
{
    WSANETWORKEVENTS Events;
    WSAPOLLFD Poll = { 0 };
    WSAEVENT Event;
    int Error, Result;

    if (!OpenClient(&Poll.fd, &Event))
        return;
    if (StartConnect(Poll.fd, Address) && WaitForAnswer(Event))
    {
        Result = WSAPoll(&Poll, 1, 0);
        ok(Result == 0 && Poll.revents == 0, "WSAPoll for no event returned %d, revents 0x%x\n", Result, Poll.revents);
        Poll.events = POLLRDNORM;
        Result = WSAPoll(&Poll, 1, 0);
        ok(Result == 0 && Poll.revents == 0, "WSAPoll for data returned %d, revents 0x%x\n", Result, Poll.revents);
        Poll.events = POLLWRNORM;
        Result = WSAPoll(&Poll, 1, 0);
        ok(Result == 1 && Poll.revents == REFUSED, "WSAPoll returned %d, revents 0x%x\n", Result, Poll.revents);
        Error = SocketError(Poll.fd);
        ok(Error == WSAECONNREFUSED, "SO_ERROR is %d\n", Error);
        ZeroMemory(&Events, sizeof(Events));
        ok(!WSAEnumNetworkEvents(Poll.fd, Event, &Events), "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
        ok(Events.lNetworkEvents == FD_CONNECT && Events.iErrorCode[FD_CONNECT_BIT] == WSAECONNREFUSED,
           "events 0x%lx, error %d\n", Events.lNetworkEvents, Events.iErrorCode[FD_CONNECT_BIT]);
    }
    closesocket(Poll.fd);
    WSACloseEvent(Event);
}

static DWORD WINAPI PollThread(PVOID Parameter)
{
    POLL_CALL *Call = Parameter;

    Call->Result = WSAPoll(Call->Poll, _countof(Call->Poll), LIMIT);
    Call->Error = WSAGetLastError();
    return 0;
}

/* The poll waits in its thread before the connect starts. A datagram ends it once the answer is there, so that a poll that
 * does not report the answer ends as well. FALSE when the thread still runs, with its call and its sockets. */
static BOOL TestPendingPoll(const struct sockaddr_in *Address, SHORT Wanted, SHORT Expected)
{
    struct sockaddr_in WakeAddress = { AF_INET };
    int Length = sizeof(WakeAddress), Error, Result;
    DWORD Wait;
    struct timeval Limit = { LIMIT / 1000 };
    u_long NonBlocking = 1;
    BOOL Pending = FALSE;
    ULONGLONG End;
    POLL_CALL *Call;
    HANDLE Thread;
    fd_set Failed;

    Call = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Call));
    ok(Call != NULL, "no memory for the poll\n");
    if (!Call)
        return TRUE;
    WakeAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Call->Poll[0].fd = socket(AF_INET, SOCK_STREAM, 0);
    Call->Poll[0].events = Wanted;
    Call->Poll[1].fd = socket(AF_INET, SOCK_DGRAM, 0);
    Call->Poll[1].events = POLLRDNORM;
    if (Call->Poll[0].fd == INVALID_SOCKET || Call->Poll[1].fd == INVALID_SOCKET ||
        ioctlsocket(Call->Poll[0].fd, FIONBIO, &NonBlocking) ||
        bind(Call->Poll[1].fd, (struct sockaddr *)&WakeAddress, sizeof(WakeAddress)) ||
        getsockname(Call->Poll[1].fd, (struct sockaddr *)&WakeAddress, &Length))
    {
        ok(FALSE, "the sockets are not ready, error %d\n", WSAGetLastError());
        goto Done;
    }
    Result = WSAPoll(Call->Poll, _countof(Call->Poll), 0);
    ok(Result == 0, "WSAPoll of new sockets returned %d, revents 0x%x and 0x%x\n", Result, Call->Poll[0].revents,
       Call->Poll[1].revents);
    if (Result)
        goto Done;
    Thread = CreateThread(NULL, 0, PollThread, Call, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        goto Done;
    End = GetTickCount64() + LIMIT;
    while (!Pending && GetTickCount64() < End && WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT)
    {
        if (!GetThreadIOPendingFlag(Thread, &Pending))
        {
            ok(FALSE, "GetThreadIOPendingFlag failed with %lu\n", GetLastError());
            break;
        }
        SwitchToThread();
    }
    ok(Pending, "the poll does not wait\n");
    if (Pending && StartConnect(Call->Poll[0].fd, Address))
    {
        FD_ZERO(&Failed);
        FD_SET(Call->Poll[0].fd, &Failed);
        Result = select(0, NULL, NULL, &Failed, &Limit);
        ok(Result == 1 && FD_ISSET(Call->Poll[0].fd, &Failed), "select returned %d, error %d\n", Result, WSAGetLastError());
    }
    Result = sendto(Call->Poll[1].fd, "", 1, 0, (struct sockaddr *)&WakeAddress, sizeof(WakeAddress));
    ok(Result == 1, "sendto returned %d, error %d\n", Result, WSAGetLastError());
    /* a poll that was not woken ends after LIMIT */
    Wait = WaitForSingleObject(Thread, 2 * LIMIT);
    ok(Wait == WAIT_OBJECT_0, "the poll does not end, wait %lu, error %lu\n", Wait, GetLastError());
    CloseHandle(Thread);
    if (Wait != WAIT_OBJECT_0)
        return FALSE;
    if (Result == 1)
    {
        ok(Call->Result > 0, "WSAPoll returned %d, error %d\n", Call->Result, Call->Error);
        ok(Call->Poll[0].revents == Expected, "revents is 0x%x\n", Call->Poll[0].revents);
        Error = SocketError(Call->Poll[0].fd);
        ok(Error == WSAECONNREFUSED, "SO_ERROR is %d\n", Error);
    }

Done:
    if (Call->Poll[0].fd != INVALID_SOCKET)
        closesocket(Call->Poll[0].fd);
    if (Call->Poll[1].fd != INVALID_SOCKET)
        closesocket(Call->Poll[1].fd);
    HeapFree(GetProcessHeap(), 0, Call);
    return TRUE;
}

/* the error without a poll before it */
static void TestError(const struct sockaddr_in *Address)
{
    WSANETWORKEVENTS Events;
    WSAEVENT Event;
    SOCKET Client;
    int Error, Result;

    if (OpenClient(&Client, &Event))
    {
        Error = SocketError(Client);
        ok(Error == NO_ERROR, "SO_ERROR of a new socket is %d\n", Error);
        if (StartConnect(Client, Address) && WaitForAnswer(Event))
        {
            Error = SocketError(Client);
            ok(Error == WSAECONNREFUSED, "SO_ERROR is %d\n", Error);
            Error = SocketError(Client);
            ok(Error == WSAECONNREFUSED, "SO_ERROR is %d the second time\n", Error);
            Result = WSAEnumNetworkEvents(Client, Event, &Events);
            ok(!Result, "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
            Error = SocketError(Client);
            ok(Error == WSAECONNREFUSED, "SO_ERROR is %d after WSAEnumNetworkEvents\n", Error);
            /* the event is only reset when the events were read */
            if (!Result && StartConnect(Client, Address) && WaitForAnswer(Event))
            {
                Error = SocketError(Client);
                ok(Error == WSAECONNREFUSED, "SO_ERROR is %d after the second connect\n", Error);
            }
        }
        closesocket(Client);
        WSACloseEvent(Event);
    }

    Client = socket(AF_INET, SOCK_STREAM, 0);
    ok(Client != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Client == INVALID_SOCKET)
        return;
    Result = connect(Client, (const struct sockaddr *)Address, sizeof(*Address));
    Error = Result ? WSAGetLastError() : NO_ERROR;
    ok(Result == SOCKET_ERROR && Error == WSAECONNREFUSED, "a blocking connect returned %d, error %d\n", Result, Error);
    Error = SocketError(Client);
    ok(Error == NO_ERROR, "SO_ERROR is %d after a blocking connect\n", Error);
    closesocket(Client);
}

/* a connect that somebody answers */
static void TestAccepted(SOCKET Listener, const struct sockaddr_in *Address)
{
    WSAPOLLFD Poll = { INVALID_SOCKET, POLLWRNORM };
    WSAEVENT Event;
    SOCKET Server;
    int Error, Result;

    if (!OpenClient(&Poll.fd, &Event))
        return;
    if (StartConnect(Poll.fd, Address) && WaitForAnswer(Event))
    {
        Result = WSAPoll(&Poll, 1, 0);
        ok(Result == 1 && Poll.revents == POLLWRNORM, "WSAPoll returned %d, revents 0x%x\n", Result, Poll.revents);
        Error = SocketError(Poll.fd);
        ok(Error == NO_ERROR, "SO_ERROR is %d\n", Error);
        if (Result == 1 && Poll.revents == POLLWRNORM)
        {
            Server = accept(Listener, NULL, NULL);
            ok(Server != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
            if (Server != INVALID_SOCKET)
                closesocket(Server);
        }
    }
    closesocket(Poll.fd);
    WSACloseEvent(Event);
}

/* FALSE when a poll still runs */
static BOOL TestRefused(const struct sockaddr_in *Address)
{
    TestPoll(Address);
    if (!TestPendingPoll(Address, POLLWRNORM, REFUSED) || !TestPendingPoll(Address, POLLRDNORM, 0) ||
        !TestPendingPoll(Address, 0, 0))
        return FALSE;
    TestError(Address);
    return TRUE;
}

START_TEST(RefusedConnectPoll)
{
    struct sockaddr_in Address = { AF_INET };
    int Length = sizeof(Address), Result;
    SOCKET Listener;
    WSADATA Data;
    BOOL Ended;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup failed with %d\n", Result);
    if (Result)
        return;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Listener = socket(AF_INET, SOCK_STREAM, 0);
    if (Listener == INVALID_SOCKET || bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) ||
        getsockname(Listener, (struct sockaddr *)&Address, &Length))
    {
        ok(FALSE, "there is no port to refuse on, error %d\n", WSAGetLastError());
        if (Listener != INVALID_SOCKET)
            closesocket(Listener);
        WSACleanup();
        return;
    }
    winetest_push_context("nobody listens");
    Ended = TestRefused(&Address);
    winetest_pop_context();
    if (!Ended)
    {
        closesocket(Listener);
        return;
    }

    Result = listen(Listener, 1);
    ok(!Result, "listen failed with %d\n", WSAGetLastError());
    if (!Result)
        TestAccepted(Listener, &Address);
    closesocket(Listener);
    winetest_push_context("the listener is closed");
    Ended = TestRefused(&Address);
    winetest_pop_context();
    if (Ended)
        WSACleanup();
}
