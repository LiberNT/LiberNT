/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What both sides of a connection see when a program shuts its socket down or closes it with something left to do
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"
#include <ntstatus.h>

#define TO_SEND POLLWRNORM
#define BROKEN (POLLWRNORM | POLLHUP | POLLERR)
#define CHECK(Expected, Call) \
    do \
    { \
        int Seen = (Call); \
        ok(Seen == (int)(Expected), "%s: %d, expected %d\n", #Call, Seen, (int)(Expected)); \
    } while (0)
#define CHECK_REQUEST(Request, Expected, Bytes) \
    ok((NTSTATUS)(Request)->Internal == (Expected) && (Request)->InternalHigh == (Bytes), "status %#lx, %lu bytes, expected %#lx, %lu\n", \
       (ULONG)(Request)->Internal, (ULONG)(Request)->InternalHigh, (ULONG)(Expected), (ULONG)(Bytes))

typedef enum
{
    ByCloseSocket,
    ByCloseHandle,
    Ways
} CLOSING;

static SOCKET Socket, Peer;
static CHAR Large[0x40000], Small[3][16];
static WSAOVERLAPPED Requests[32];

/* A result, or the error with a minus */
static int
Result(
    _In_ int Value)
{
    return Value == SOCKET_ERROR ? -WSAGetLastError() : Value;
}

static BOOL
Connect(
    _In_ PCSTR Case,
    _In_ int Variant)
{
    struct sockaddr_in Name;
    SOCKET Listener = LoopbackListener(&Name);
    DWORD Limit = 3000;

    winetest_push_context("%s, %d", Case, Variant);
    Peer = ConnectLoopback(&Name);
    Socket = accept(Listener, NULL, NULL);
    closesocket(Listener);
    ok(Socket != INVALID_SOCKET, "accept failed %d\n", WSAGetLastError());
    setsockopt(Socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Limit, sizeof(Limit));
    setsockopt(Peer, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Limit, sizeof(Limit));
    return Socket != INVALID_SOCKET;
}

static VOID
Disconnect(VOID)
{
    ULONG Index;

    if (Socket != INVALID_SOCKET)
        closesocket(Socket);
    closesocket(Peer);
    for (Index = 0; Index < ARRAYSIZE(Requests); Index++)
    {
        if (Requests[Index].hEvent)
            WSACloseEvent(Requests[Index].hEvent);
    }
    ZeroMemory(Requests, sizeof(Requests));
    winetest_pop_context();
}

static VOID
Close(
    _In_ CLOSING Way)
{
    if (Way == ByCloseHandle)
        ok(CloseHandle((HANDLE)Socket), "CloseHandle failed %lu\n", GetLastError());
    else
        CHECK(0, Result(closesocket(Socket)));
    Socket = INVALID_SOCKET;
}

/* The events of a socket, after a while if they are not the expected ones */
static int
Poll(
    _In_ SOCKET Which,
    _In_ int Expected)
{
    WSAPOLLFD Entry = { Which, POLLRDNORM | POLLRDBAND | POLLWRNORM, 0 };
    ULONG Tries;

    for (Tries = 0; Tries < 100; Tries++)
    {
        if (WSAPoll(&Entry, 1, 0) < 0)
            return -WSAGetLastError();
        if (Entry.revents == Expected)
            break;
        Sleep(10);
    }
    return Entry.revents;
}

/* What the peer gets until the connection ends, and how it ends */
static VOID
CheckPeer(
    _In_ int Bytes,
    _In_ int Ending)
{
    int Total = 0, Got;

    while ((Got = Result(recv(Peer, Large, sizeof(Large), 0))) > 0)
        Total += Got;
    ok(Total == Bytes, "the peer got %d bytes, expected %d\n", Total, Bytes);

    /* Which of the two it is depends on whether the peer has got a graceful end before */
    if (Ending == -WSAECONNABORTED)
        ok(Got == -WSAECONNABORTED || Got == -WSAECONNRESET, "the peer got %d\n", Got);
    else
        ok(Got == Ending, "the peer got %d, expected %d\n", Got, Ending);
}

static VOID
Start(
    _In_ ULONG Index,
    _In_ BOOL Sends,
    _In_ DWORD Flags)
{
    WSABUF Buffer = { Sends ? sizeof(Large) : 8, Sends ? Large : Small[Index] };
    int Seen;

    ZeroMemory(&Requests[Index], sizeof(Requests[Index]));
    Requests[Index].hEvent = WSACreateEvent();
    if (Sends)
        Seen = Result(WSASend(Socket, &Buffer, 1, NULL, Flags, &Requests[Index], NULL));
    else
        Seen = Result(WSARecv(Socket, &Buffer, 1, NULL, &Flags, &Requests[Index], NULL));
    ok(!Seen || Seen == -WSA_IO_PENDING, "request %lu: %d\n", Index, Seen);
}

static BOOL
Ends(
    _In_ ULONG Index)
{
    return WaitForSingleObject(Requests[Index].hEvent, 3000) == WAIT_OBJECT_0;
}

static VOID
PeerSends(
    _In_ PCSTR Data,
    _In_ int Flags)
{
    CHECK(strlen(Data), Result(send(Peer, Data, (int)strlen(Data), Flags)));
    Sleep(50);
}

/* This side has given the connection up, and no further shutdown changes what its calls say */
static VOID
CheckAborted(VOID)
{
    WSANETWORKEVENTS Found = { 0 };
    WSAEVENT Event = WSACreateEvent();
    u_long Unread = 99;
    int How;

    CHECK(BROKEN, Poll(Socket, BROKEN));
    CHECK(0, Result(ioctlsocket(Socket, FIONREAD, &Unread)));
    ok(Unread == 0, "%lu bytes unread\n", Unread);
    CHECK(0, Result(WSAEventSelect(Socket, Event, FD_CLOSE)));
    CHECK(WAIT_OBJECT_0, WaitForSingleObject(Event, 1000));
    CHECK(0, Result(WSAEnumNetworkEvents(Socket, Event, &Found)));
    ok(Found.lNetworkEvents == FD_CLOSE && Found.iErrorCode[FD_CLOSE_BIT] == WSAECONNABORTED, "events %#lx, closed with %d\n",
       Found.lNetworkEvents, Found.iErrorCode[FD_CLOSE_BIT]);
    WSAEventSelect(Socket, NULL, 0);
    WSACloseEvent(Event);
    for (How = SD_RECEIVE; How <= SD_BOTH; How++)
    {
        CHECK(-WSAECONNABORTED, Result(recv(Socket, Small[0], 8, 0)));
        CHECK(-WSAECONNABORTED, Result(send(Socket, "x", 1, 0)));
        CHECK(0, Result(shutdown(Socket, How)));
    }
}

/* The shutdown itself is not an event, and the socket stays writable */
static VOID
Quiet(
    _In_ int How)
{
    WSANETWORKEVENTS Found = { 0 };
    WSAEVENT Event = WSACreateEvent();

    if (Connect("nothing unread", How))
    {
        WSAEventSelect(Socket, Event, FD_READ | FD_WRITE | FD_OOB | FD_CLOSE);
        WaitForSingleObject(Event, 1000);
        WSAEnumNetworkEvents(Socket, Event, &Found);
        CHECK(0, Result(shutdown(Socket, How)));
        CHECK(WAIT_TIMEOUT, WaitForSingleObject(Event, 100));
        CHECK(TO_SEND, Poll(Socket, TO_SEND));
        CHECK(0, Result(shutdown(Socket, How)));
        CHECK(-(How == SD_SEND ? WSAEWOULDBLOCK : WSAESHUTDOWN), Result(recv(Socket, Small[0], 8, 0)));
        CHECK(How == SD_RECEIVE ? 1 : -WSAESHUTDOWN, Result(send(Socket, "x", 1, 0)));
    }
    Disconnect();
    WSACloseEvent(Event);
}

static VOID
WithData(
    _In_ int How)
{
    int Flags;

    for (Flags = 0; Flags <= MSG_OOB; Flags += MSG_OOB)
    {
        if (Connect("unread data", How + 10 * Flags))
        {
            PeerSends("a", Flags);
            CHECK(0, Result(shutdown(Socket, How)));
            CheckAborted();
            CheckPeer(0, -WSAECONNRESET);
        }
        Disconnect();

        if (Connect("data after the shutdown", How + 10 * Flags))
        {
            CHECK(0, Result(shutdown(Socket, How)));
            PeerSends("a", Flags);
            CheckAborted();
            CheckPeer(0, -WSAECONNABORTED);
        }
        Disconnect();
    }

    /* The peer has the end already, and keeps what was sent in front of it */
    if (Connect("unread data behind the own end", How))
    {
        CHECK(5, Result(send(Socket, "reply", 5, 0)));
        PeerSends("ab", 0);
        CHECK(0, Result(shutdown(Socket, SD_SEND)));
        Sleep(50);
        CHECK(0, Result(shutdown(Socket, How)));
        CheckAborted();
        CheckPeer(5, 0);
    }
    Disconnect();

    /* A receive that waits already gets what comes, and what is left over finds nobody */
    if (Connect("a waiting receive", How))
    {
        Start(0, FALSE, 0);
        CHECK(0, Result(shutdown(Socket, How)));
        CHECK(WAIT_TIMEOUT, WaitForSingleObject(Requests[0].hEvent, 50));
        PeerSends("abcd", 0);
        ok(Ends(0), "the receive still waits\n");
        CHECK_REQUEST(&Requests[0], STATUS_SUCCESS, 4);
        CHECK(TO_SEND, Poll(Socket, TO_SEND));
        PeerSends("e", 0);
        CheckAborted();
    }
    Disconnect();

    if (Connect("waiting receives and an urgent byte", How))
    {
        Start(0, FALSE, 0);
        Start(1, FALSE, MSG_OOB);
        CHECK(0, Result(shutdown(Socket, How)));
        PeerSends("!", MSG_OOB);
        ok(Ends(0) && Ends(1), "a receive still waits\n");
        CHECK_REQUEST(&Requests[0], STATUS_CONNECTION_ABORTED, 0);
        CHECK_REQUEST(&Requests[1], STATUS_LOCAL_DISCONNECT, 0);
        CheckAborted();
    }
    Disconnect();
}

/* How much the buffers on the way hold is not fixed. The last send that is started finds no room there and waits */
static BOOL
FillConnection(
    _Out_ PULONG Last)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Requests); Index++)
    {
        Start(Index, TRUE, 0);
        if (WaitForSingleObject(Requests[Index].hEvent, 100) == WAIT_TIMEOUT)
        {
            *Last = Index;
            return TRUE;
        }
    }
    skip("%lu sends of %lu bytes do not fill the connection\n", Index, (ULONG)sizeof(Large));
    return FALSE;
}

static VOID
WithSends(VOID)
{
    ULONG Last;

    if (Connect("waiting sends", SD_SEND) && FillConnection(&Last))
    {
        CHECK(0, Result(shutdown(Socket, SD_SEND)));
        CHECK(WAIT_TIMEOUT, WaitForSingleObject(Requests[Last].hEvent, 50));
        CHECK(-WSAESHUTDOWN, Result(send(Socket, "x", 1, 0)));
        CheckPeer((Last + 1) * sizeof(Large), 0);
        ok(Ends(Last), "the last send still waits\n");
        CHECK_REQUEST(&Requests[Last], STATUS_SUCCESS, sizeof(Large));
        CHECK(TO_SEND, Poll(Socket, TO_SEND));
    }
    Disconnect();

    if (Connect("waiting sends and unread data", SD_RECEIVE))
    {
        PeerSends("ab", 0);
        if (FillConnection(&Last))
        {
            CHECK(0, Result(shutdown(Socket, SD_SEND)));
            CHECK(0, Result(shutdown(Socket, SD_RECEIVE)));
            ok(Ends(Last), "the last send still waits\n");
            CHECK_REQUEST(&Requests[Last], STATUS_LOCAL_DISCONNECT, 0);
            CheckAborted();
            CheckPeer(0, -WSAECONNRESET);
        }
    }
    Disconnect();
}

/* The last handle is gone: a graceful end if the program leaves nothing behind, otherwise a reset */
static VOID
Closed(
    _In_ CLOSING Way)
{
    ULONG Last;

    if (Connect("closed with nothing left", Way))
    {
        CHECK(5, Result(send(Socket, "reply", 5, 0)));
        Close(Way);
        CheckPeer(5, 0);
    }
    Disconnect();

    if (Connect("closed with unread data", Way))
    {
        PeerSends("ab", 0);
        Close(Way);
        CheckPeer(0, -WSAECONNRESET);
    }
    Disconnect();

    if (Connect("closed with unread data behind the own end", Way))
    {
        CHECK(5, Result(send(Socket, "reply", 5, 0)));
        PeerSends("ab", 0);
        CHECK(0, Result(shutdown(Socket, SD_SEND)));
        Sleep(50);
        Close(Way);
        CheckPeer(5, 0);
    }
    Disconnect();

    if (Connect("closed with waiting receives", Way))
    {
        Start(0, FALSE, MSG_WAITALL);
        PeerSends("ab", 0);
        Start(1, FALSE, 0);
        Start(2, FALSE, MSG_OOB);
        Close(Way);
        ok(Ends(0) && Ends(1) && Ends(2), "a receive still waits\n");
        CHECK_REQUEST(&Requests[0], STATUS_SUCCESS, 2);
        CHECK_REQUEST(&Requests[1], STATUS_CONNECTION_ABORTED, 0);
        CHECK_REQUEST(&Requests[2], STATUS_LOCAL_DISCONNECT, 0);
        CheckPeer(0, -WSAECONNRESET);
    }
    Disconnect();

    if (Connect("closed with a waiting receive behind the own end", Way))
    {
        Start(0, FALSE, 0);
        CHECK(0, Result(shutdown(Socket, SD_SEND)));
        Sleep(50);
        Close(Way);
        ok(Ends(0), "the receive still waits\n");
        CHECK_REQUEST(&Requests[0], STATUS_CANCELLED, 0);
        CheckPeer(0, 0);
    }
    Disconnect();

    if (Connect("closed with waiting sends", Way) && FillConnection(&Last))
    {
        Close(Way);
        ok(Ends(Last), "the last send still waits\n");
        CHECK_REQUEST(&Requests[Last], STATUS_LOCAL_DISCONNECT, 0);
        Sleep(50);
        CheckPeer(0, -WSAECONNRESET);
    }
    Disconnect();

    /* All of the data still arrives */
    if (Connect("closed with waiting sends in front of the own end", Way) && FillConnection(&Last))
    {
        CHECK(0, Result(shutdown(Socket, SD_SEND)));
        Close(Way);
        ok(Ends(Last), "the last send still waits\n");
        CHECK_REQUEST(&Requests[Last], STATUS_CANCELLED, 0);
        CheckPeer((Last + 1) * sizeof(Large), 0);
    }
    Disconnect();
}

/* Datagrams that have come stay, but only a direction that was not shut can be used */
static VOID
Datagrams(
    _In_ int How)
{
    struct sockaddr_in Names[2];
    SOCKET Sockets[2] = { socket(AF_INET, SOCK_DGRAM, 0), socket(AF_INET, SOCK_DGRAM, 0) };

    winetest_push_context("datagrams, %d", How);
    if (BindLoopback(Sockets[0], &Names[0]) && BindLoopback(Sockets[1], &Names[1]))
    {
        CHECK(0, Result(connect(Sockets[0], (struct sockaddr *)&Names[1], sizeof(Names[1]))));
        CHECK(2, Result(sendto(Sockets[1], "ab", 2, 0, (struct sockaddr *)&Names[0], sizeof(Names[0]))));
        CHECK(POLLRDNORM | TO_SEND, Poll(Sockets[0], POLLRDNORM | TO_SEND));
        CHECK(0, Result(shutdown(Sockets[0], How)));
        CHECK(0, Result(shutdown(Sockets[0], How)));
        Sleep(50);
        CHECK(POLLRDNORM | TO_SEND, Poll(Sockets[0], POLLRDNORM | TO_SEND));
        CHECK(How == SD_SEND ? 2 : -WSAESHUTDOWN, Result(recv(Sockets[0], Small[0], 8, 0)));
        CHECK(How == SD_RECEIVE ? 1 : -WSAESHUTDOWN, Result(send(Sockets[0], "x", 1, 0)));
    }
    closesocket(Sockets[0]);
    closesocket(Sockets[1]);
    winetest_pop_context();
}

START_TEST(SocketShutdown)
{
    WSADATA Data;
    CLOSING Way;
    int How;

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    for (How = SD_RECEIVE; How <= SD_BOTH; How++)
    {
        Quiet(How);
        Datagrams(How);
        if (How != SD_SEND)
            WithData(How);
    }
    WithSends();
    for (Way = ByCloseSocket; Way < Ways; Way++)
        Closed(Way);
    WSACleanup();
}
