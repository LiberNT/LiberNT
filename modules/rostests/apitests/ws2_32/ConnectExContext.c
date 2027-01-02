/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check a ConnectEx and an AcceptEx socket before and after their context is updated
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "ws2_32.h"
#include <mswsock.h>
#include <strsafe.h>

static LPFN_CONNECTEX ConnectExFn;
static LPFN_ACCEPTEX AcceptExFn;
static SOCKADDR_IN Open, Closed;
static SOCKET Listener;

static SOCKET
BoundSocket(void)
{
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SOCKADDR_IN Any = {0};

    Any.sin_family = AF_INET;
    ok(!bind(Socket, (SOCKADDR *)&Any, sizeof(Any)), "bind failed with %d\n", WSAGetLastError());
    return Socket;
}

static BOOL
CheckConnectEx(SOCKET Socket, const SOCKADDR_IN *Address, int Expected)
{
    WSAOVERLAPPED Overlapped = {0};
    DWORD Bytes, Flags;
    int Error = NO_ERROR;

    Overlapped.hEvent = WSACreateEvent();
    if (Overlapped.hEvent == WSA_INVALID_EVENT)
    {
        ok(FALSE, "WSACreateEvent failed with %d\n", WSAGetLastError());
        return FALSE;
    }
    if (!ConnectExFn(Socket, (const SOCKADDR *)Address, sizeof(*Address), NULL, 0, NULL, &Overlapped))
        Error = WSAGetLastError();
    if (Error == WSA_IO_PENDING)
        Error = WSAGetOverlappedResult(Socket, &Overlapped, &Bytes, TRUE, &Flags) ? NO_ERROR : WSAGetLastError();
    ok(Error == Expected, "ConnectEx: error %d, expected %d\n", Error, Expected);
    WSACloseEvent(Overlapped.hEvent);
    return Error == Expected;
}

static void
CheckPeer(SOCKET Socket, int Expected, PCSTR When)
{
    SOCKADDR_IN Peer = {0};
    int Length = sizeof(Peer), Error;

    Error = getpeername(Socket, (SOCKADDR *)&Peer, &Length) ? WSAGetLastError() : NO_ERROR;
    ok(Error == Expected, "%s: getpeername error %d, expected %d\n", When, Error, Expected);
    if (Error == NO_ERROR)
        ok(Peer.sin_port == Open.sin_port && Peer.sin_addr.s_addr == Open.sin_addr.s_addr, "%s: wrong peer\n", When);
}

static BOOL
CheckShutdown(SOCKET Socket, int How, int Expected, PCSTR When)
{
    int Error = shutdown(Socket, How) ? WSAGetLastError() : NO_ERROR;

    ok(Error == Expected, "%s: shutdown(%d) error %d, expected %d\n", When, How, Error, Expected);
    return Error == Expected;
}

/* Fails if the accepted connection is not the one of Socket, so that no receive waits for data sent elsewhere */
static SOCKET
AcceptPeer(SOCKET Socket)
{
    SOCKADDR_IN Local = {0}, Remote = {0};
    int LocalLength = sizeof(Local), RemoteLength = sizeof(Remote);
    SOCKET Peer = accept(Listener, (SOCKADDR *)&Remote, &RemoteLength);
    BOOL Accepted;

    Accepted = Peer != INVALID_SOCKET && !getsockname(Socket, (SOCKADDR *)&Local, &LocalLength) && Local.sin_port == Remote.sin_port;
    ok(Accepted, "No connection from port %u: accepted port %u, error %d\n", ntohs(Local.sin_port), ntohs(Remote.sin_port), WSAGetLastError());
    if (Accepted)
        return Peer;
    closesocket(Peer);
    return INVALID_SOCKET;
}

static BOOL
StartAcceptEx(SOCKET Socket, PVOID Addresses, WSAOVERLAPPED *Overlapped)
{
    DWORD Bytes;
    BOOL Started;

    Overlapped->hEvent = WSACreateEvent();
    Started = Overlapped->hEvent != WSA_INVALID_EVENT &&
              !AcceptExFn(Listener, Socket, Addresses, 0, sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &Bytes, Overlapped) &&
              WSAGetLastError() == WSA_IO_PENDING;
    ok(Started, "AcceptEx error %d\n", WSAGetLastError());
    return Started;
}

static void
StopAcceptEx(WSAOVERLAPPED *Overlapped)
{
    BOOL Cancelled = CancelIo((HANDLE)Listener);
    DWORD Bytes, Flags;

    ok(Cancelled, "CancelIo failed with %lu\n", GetLastError());
    if (!Cancelled)
    {
        /* Closing the listener ends the operation too, and the remaining tests fail without a connection */
        closesocket(Listener);
        Listener = INVALID_SOCKET;
        WaitForSingleObject(Overlapped->hEvent, INFINITE);
        return;
    }
    ok(!WSAGetOverlappedResult(Listener, Overlapped, &Bytes, TRUE, &Flags) && WSAGetLastError() == WSA_OPERATION_ABORTED,
       "Cancelled AcceptEx error %d\n", WSAGetLastError());
}

static void
Update(SOCKET Socket)
{
    ok(!setsockopt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0),
       "SO_UPDATE_CONNECT_CONTEXT failed with %d\n", WSAGetLastError());
}

static void
CloseWithPeer(SOCKET Socket, BOOL Connected)
{
    SOCKET Peer;

    if (Connected)
    {
        Peer = AcceptPeer(Socket);
        closesocket(Peer);
    }
    closesocket(Socket);
}

static int
InheritedChild(SOCKET Socket)
{
    SOCKADDR_IN Peer;
    int Length = sizeof(Peer);
    WSADATA Data;

    if (WSAStartup(MAKEWORD(2, 2), &Data))
        return 1;
    if (getpeername(Socket, (SOCKADDR *)&Peer, &Length))
        return 2;
    return shutdown(Socket, SD_SEND) ? 3 : 0;
}

/* The child shuts down the send side of the socket it inherits */
static void
CheckInherited(SOCKET Socket, SOCKET Peer)
{
    CHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64], Byte;
    STARTUPINFOA StartupInfo = {sizeof(StartupInfo)};
    PROCESS_INFORMATION Process;
    DWORD ExitCode = MAXDWORD;

    GetModuleFileNameA(NULL, Path, sizeof(Path));
    StringCbPrintfA(CommandLine, sizeof(CommandLine), "\"%s\" ConnectExContext child %Iu", Path, (ULONG_PTR)Socket);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &Process))
    {
        ok(FALSE, "CreateProcess failed with %lu\n", GetLastError());
        return;
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "The child returned %lu\n", ExitCode);
    if (ExitCode == 0)
        ok(recv(Peer, &Byte, 1, 0) == 0, "The peer saw no end of stream, error %d\n", WSAGetLastError());
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static void
CancelAcceptEx(SOCKET Socket)
{
    CHAR Addresses[2 * (sizeof(SOCKADDR_IN) + 16)];
    WSAOVERLAPPED Overlapped = {0};

    if (StartAcceptEx(Socket, Addresses, &Overlapped))
        StopAcceptEx(&Overlapped);
    WSACloseEvent(Overlapped.hEvent);
}

static void
TestInherited(BOOL AcceptFirst)
{
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP), Peer;
    SOCKADDR_IN Any = {0};

    if (AcceptFirst)
        CancelAcceptEx(Socket);
    Any.sin_family = AF_INET;
    ok(!bind(Socket, (SOCKADDR *)&Any, sizeof(Any)), "bind failed with %d\n", WSAGetLastError());
    if (!CheckConnectEx(Socket, &Open, NO_ERROR))
    {
        closesocket(Socket);
        return;
    }
    Peer = AcceptPeer(Socket);
    Update(Socket);
    CheckInherited(Socket, Peer);
    closesocket(Peer);
    closesocket(Socket);
}

static void
TestAcceptEx(void)
{
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP), Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHAR Addresses[2 * (sizeof(SOCKADDR_IN) + 16)], Byte = 0;
    WSAOVERLAPPED Overlapped = {0};
    SOCKADDR_IN Name = {0}, Peer = {0};
    int Length = sizeof(Name);
    DWORD Bytes, Flags;
    BOOL Sent, Matched;

    winetest_push_context("AcceptEx");
    if (!StartAcceptEx(Socket, Addresses, &Overlapped))
        goto Cleanup;
    CheckPeer(Socket, WSAENOTCONN, "waiting");
    if (connect(Client, (SOCKADDR *)&Open, sizeof(Open)))
    {
        ok(FALSE, "connect failed with %d\n", WSAGetLastError());
        StopAcceptEx(&Overlapped);
        goto Cleanup;
    }
    if (!WSAGetOverlappedResult(Listener, &Overlapped, &Bytes, TRUE, &Flags))
    {
        ok(FALSE, "AcceptEx failed with %d\n", WSAGetLastError());
        goto Cleanup;
    }

    CheckPeer(Socket, WSAENOTCONN, "before");
    CheckShutdown(Socket, SD_SEND, WSAENOTCONN, "before");
    Sent = send(Socket, "a", 1, 0) == 1;
    ok(Sent, "send failed with %d\n", WSAGetLastError());
    ok(!setsockopt(Socket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&Listener, sizeof(Listener)),
       "SO_UPDATE_ACCEPT_CONTEXT failed with %d\n", WSAGetLastError());
    ok(!getpeername(Socket, (SOCKADDR *)&Peer, &Length), "getpeername failed with %d\n", WSAGetLastError());
    ok(!getsockname(Client, (SOCKADDR *)&Name, &Length), "getsockname failed with %d\n", WSAGetLastError());
    Matched = Peer.sin_port == Name.sin_port && Peer.sin_addr.s_addr == Name.sin_addr.s_addr;
    ok(Matched, "Wrong peer\n");
    CheckShutdown(Socket, SD_RECEIVE, NO_ERROR, "updated");
    if (Sent && Matched)
    {
        ok(recv(Client, &Byte, 1, 0) == 1 && Byte == 'a', "The client received %d, error %d\n", Byte, WSAGetLastError());
        CheckInherited(Socket, Client);
    }

Cleanup:
    WSACloseEvent(Overlapped.hEvent);
    closesocket(Client);
    closesocket(Socket);
    winetest_pop_context();
}

static void
TestUpdate(int How, BOOL NonBlocking)
{
    u_long Mode = NonBlocking;
    SOCKET Socket = BoundSocket(), Peer;
    char Byte = 0;
    int Length = 0;
    BOOL Finished;

    winetest_push_context("how %d, nonblocking %d", How, NonBlocking);
    ok(!ioctlsocket(Socket, FIONBIO, &Mode), "FIONBIO failed with %d\n", WSAGetLastError());
    if (!CheckConnectEx(Socket, &Open, NO_ERROR))
    {
        closesocket(Socket);
        winetest_pop_context();
        return;
    }
    Peer = AcceptPeer(Socket);

    CheckPeer(Socket, WSAENOTCONN, "before");
    ok(getpeername(Socket, NULL, &Length) == SOCKET_ERROR && WSAGetLastError() == WSAENOTCONN,
       "getpeername without a buffer: error %d\n", WSAGetLastError());
    CheckShutdown(Socket, How, WSAENOTCONN, "before");
    CheckShutdown(Socket, SD_BOTH + 1, WSAENOTCONN, "before");
    ok(WSASendDisconnect(Socket, NULL) == SOCKET_ERROR && WSAGetLastError() == WSAENOTCONN,
       "WSASendDisconnect error %d\n", WSAGetLastError());
    ok(WSARecvDisconnect(Socket, NULL) == SOCKET_ERROR && WSAGetLastError() == WSAENOTCONN,
       "WSARecvDisconnect error %d\n", WSAGetLastError());
    CheckPeer(Socket, WSAENOTCONN, "after the failed shutdown");

    /* The failed shutdown has closed neither direction */
    Length = send(Socket, "c", 1, 0);
    ok(Length == 1, "send failed with %d\n", WSAGetLastError());
    if (Length == 1)
        ok(recv(Peer, &Byte, 1, 0) == 1 && Byte == 'c', "The peer received %d, error %d\n", Byte, WSAGetLastError());
    Mode = FALSE;
    ok(!ioctlsocket(Socket, FIONBIO, &Mode), "FIONBIO failed with %d\n", WSAGetLastError());
    Length = send(Peer, "p", 1, 0);
    ok(Length == 1, "Peer send failed with %d\n", WSAGetLastError());
    if (Length == 1)
        ok(recv(Socket, &Byte, 1, 0) == 1 && Byte == 'p', "Received %d, error %d\n", Byte, WSAGetLastError());

    Update(Socket);
    CheckPeer(Socket, NO_ERROR, "updated");
    CheckShutdown(Socket, SD_BOTH + 1, WSAEINVAL, "updated");
    Finished = CheckShutdown(Socket, How, NO_ERROR, "updated") && How != SD_RECEIVE;
    CheckPeer(Socket, NO_ERROR, "after shutdown");
    if (Finished)
        ok(recv(Peer, &Byte, 1, 0) == 0, "The peer saw no end of stream, error %d\n", WSAGetLastError());
    closesocket(Peer);
    closesocket(Socket);
    winetest_pop_context();
}

static void
TestRefused(void)
{
    SOCKET Socket = BoundSocket();
    u_long NonBlocking = TRUE;
    BOOL Connected;

    CheckConnectEx(Socket, &Closed, WSAECONNREFUSED);
    CheckPeer(Socket, WSAENOTCONN, "refused");
    CheckShutdown(Socket, SD_SEND, WSAENOTCONN, "refused");
    Connected = CheckConnectEx(Socket, &Open, NO_ERROR);
    CheckPeer(Socket, WSAENOTCONN, "ConnectEx after a refusal");
    CheckConnectEx(Socket, &Open, WSAEISCONN);
    CheckPeer(Socket, WSAENOTCONN, "second ConnectEx");
    ok(connect(Socket, (SOCKADDR *)&Open, sizeof(Open)) == SOCKET_ERROR, "connect after ConnectEx succeeded\n");
    ok(!ioctlsocket(Socket, FIONBIO, &NonBlocking), "FIONBIO failed with %d\n", WSAGetLastError());
    ok(connect(Socket, (SOCKADDR *)&Open, sizeof(Open)) == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK,
       "Nonblocking connect after ConnectEx: error %d\n", WSAGetLastError());
    CheckPeer(Socket, WSAENOTCONN, "connect after ConnectEx");
    Update(Socket);
    CheckPeer(Socket, NO_ERROR, "updated after a refusal");
    CloseWithPeer(Socket, Connected);

    Socket = BoundSocket();
    CheckConnectEx(Socket, &Closed, WSAECONNREFUSED);
    Connected = !connect(Socket, (SOCKADDR *)&Open, sizeof(Open));
    ok(Connected, "connect failed with %d\n", WSAGetLastError());
    CheckPeer(Socket, NO_ERROR, "connect after a refused ConnectEx");
    CheckShutdown(Socket, SD_SEND, NO_ERROR, "connect after a refused ConnectEx");
    CloseWithPeer(Socket, Connected);
}

static void
TestEvent(BOOL Extended, BOOL RefuseFirst)
{
    WSAOVERLAPPED Overlapped = {0};
    WSANETWORKEVENTS Events = {0};
    WSAEVENT Event = WSACreateEvent();
    SOCKET Socket = BoundSocket();
    int Expected = Extended ? WSAENOTCONN : NO_ERROR;
    DWORD Bytes, Flags;
    BOOL Connected = FALSE, Started;

    winetest_push_context("%s, refused before %d", Extended ? "ConnectEx" : "connect", RefuseFirst);
    Overlapped.hEvent = WSACreateEvent();
    Started = Overlapped.hEvent != WSA_INVALID_EVENT && !WSAEventSelect(Socket, Event, FD_CONNECT);
    ok(Started, "WSAEventSelect failed with %d\n", WSAGetLastError());
    if (!Started)
        goto Cleanup;
    if (RefuseFirst)
    {
        Started = connect(Socket, (SOCKADDR *)&Closed, sizeof(Closed)) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
        ok(Started, "connect error %d\n", WSAGetLastError());
        if (!Started)
            goto Cleanup;
        ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "The event was not signaled\n");
        ok(!WSAEnumNetworkEvents(Socket, Event, &Events), "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
        ok(Events.iErrorCode[FD_CONNECT_BIT] == WSAECONNREFUSED, "FD_CONNECT error %d\n", Events.iErrorCode[FD_CONNECT_BIT]);
    }
    if (Extended)
        Started = ConnectExFn(Socket, (SOCKADDR *)&Open, sizeof(Open), NULL, 0, NULL, &Overlapped) || WSAGetLastError() == WSA_IO_PENDING;
    else
        Started = connect(Socket, (SOCKADDR *)&Open, sizeof(Open)) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
    ok(Started, "%s error %d\n", Extended ? "ConnectEx" : "connect", WSAGetLastError());
    if (!Started)
        goto Cleanup;
    if (Extended)
    {
        /* Windows 11 does not signal FD_CONNECT when ConnectEx fails */
        Started = WSAGetOverlappedResult(Socket, &Overlapped, &Bytes, TRUE, &Flags);
        ok(Started, "ConnectEx failed with %d\n", WSAGetLastError());
        if (!Started)
            goto Cleanup;
    }
    ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "The event was not signaled\n");
    ok(!WSAEnumNetworkEvents(Socket, Event, &Events), "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
    Connected = (Events.lNetworkEvents & FD_CONNECT) && Events.iErrorCode[FD_CONNECT_BIT] == NO_ERROR;
    ok(Connected, "Events 0x%lx, FD_CONNECT error %d\n", Events.lNetworkEvents, Events.iErrorCode[FD_CONNECT_BIT]);
    if (!Extended)
        CheckConnectEx(Socket, &Open, WSAEISCONN);
    CheckPeer(Socket, Expected, "signaled");
    CheckShutdown(Socket, SD_SEND, Expected, "signaled");
    if (Extended)
    {
        Update(Socket);
        CheckPeer(Socket, NO_ERROR, "updated");
        CheckShutdown(Socket, SD_SEND, NO_ERROR, "updated");
    }

Cleanup:
    CloseWithPeer(Socket, Connected);
    WSACloseEvent(Overlapped.hEvent);
    WSACloseEvent(Event);
    winetest_pop_context();
}

START_TEST(ConnectExContext)
{
    GUID Guid = WSAID_CONNECTEX, AcceptGuid = WSAID_ACCEPTEX;
    int Length = sizeof(Open), How, ArgumentCount;
    char **Arguments;
    SOCKET Unused;
    WSADATA Data;
    DWORD Bytes;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 4 && !strcmp(Arguments[2], "child"))
        ExitProcess(InheritedChild((SOCKET)_strtoui64(Arguments[3], NULL, 10)));

    ok(!WSAStartup(MAKEWORD(2, 2), &Data), "WSAStartup failed\n");
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Unused = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Open.sin_family = AF_INET;
    Open.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Closed = Open;
    ok(!bind(Listener, (SOCKADDR *)&Open, sizeof(Open)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (SOCKADDR *)&Open, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    ok(!bind(Unused, (SOCKADDR *)&Closed, sizeof(Closed)), "bind failed with %d\n", WSAGetLastError());
    ok(!getsockname(Unused, (SOCKADDR *)&Closed, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(!WSAIoctl(Listener, SIO_GET_EXTENSION_FUNCTION_POINTER, &Guid, sizeof(Guid), &ConnectExFn, sizeof(ConnectExFn), &Bytes, NULL, NULL),
       "No ConnectEx, error %d\n", WSAGetLastError());
    ok(!WSAIoctl(Listener, SIO_GET_EXTENSION_FUNCTION_POINTER, &AcceptGuid, sizeof(AcceptGuid), &AcceptExFn, sizeof(AcceptExFn), &Bytes, NULL, NULL),
       "No AcceptEx, error %d\n", WSAGetLastError());

    if (ConnectExFn)
    {
        for (How = SD_RECEIVE; How <= SD_BOTH; How++)
        {
            TestUpdate(How, FALSE);
            TestUpdate(How, TRUE);
        }
        TestRefused();
        TestInherited(FALSE);
        if (AcceptExFn)
            TestInherited(TRUE);
        TestEvent(FALSE, FALSE);
        TestEvent(FALSE, TRUE);
        TestEvent(TRUE, FALSE);
        TestEvent(TRUE, TRUE);
    }
    if (AcceptExFn)
        TestAcceptEx();

    closesocket(Unused);
    closesocket(Listener);
    WSACleanup();
}
