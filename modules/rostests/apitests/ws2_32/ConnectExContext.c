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

static void
CheckShutdown(SOCKET Socket, int How, int Expected, PCSTR When)
{
    int Error = shutdown(Socket, How) ? WSAGetLastError() : NO_ERROR;

    ok(Error == Expected, "%s: shutdown(%d) error %d, expected %d\n", When, How, Error, Expected);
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
        Peer = accept(Listener, NULL, NULL);
        ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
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
    DWORD Bytes, Flags;

    Overlapped.hEvent = WSACreateEvent();
    ok(!AcceptExFn(Listener, Socket, Addresses, 0, sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &Bytes, &Overlapped) &&
       WSAGetLastError() == WSA_IO_PENDING, "AcceptEx error %d\n", WSAGetLastError());
    ok(CancelIo((HANDLE)Listener), "CancelIo failed with %lu\n", GetLastError());
    ok(!WSAGetOverlappedResult(Listener, &Overlapped, &Bytes, TRUE, &Flags) && WSAGetLastError() == WSA_OPERATION_ABORTED,
       "Cancelled AcceptEx error %d\n", WSAGetLastError());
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
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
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
    SOCKADDR_IN Name, Peer = {0};
    int Length = sizeof(Name);
    DWORD Bytes, Flags;
    BOOL Sent;

    winetest_push_context("AcceptEx");
    Overlapped.hEvent = WSACreateEvent();
    ok(AcceptExFn(Listener, Socket, Addresses, 0, sizeof(SOCKADDR_IN) + 16, sizeof(SOCKADDR_IN) + 16, &Bytes, &Overlapped) ||
       WSAGetLastError() == WSA_IO_PENDING, "AcceptEx failed with %d\n", WSAGetLastError());
    CheckPeer(Socket, WSAENOTCONN, "waiting");
    if (connect(Client, (SOCKADDR *)&Open, sizeof(Open)))
    {
        ok(FALSE, "connect failed with %d\n", WSAGetLastError());
        CancelIo((HANDLE)Listener);
    }
    ok(WSAGetOverlappedResult(Listener, &Overlapped, &Bytes, TRUE, &Flags), "AcceptEx failed with %d\n", WSAGetLastError());

    CheckPeer(Socket, WSAENOTCONN, "before");
    CheckShutdown(Socket, SD_SEND, WSAENOTCONN, "before");
    Sent = send(Socket, "a", 1, 0) == 1;
    ok(Sent, "send failed with %d\n", WSAGetLastError());
    ok(!setsockopt(Socket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&Listener, sizeof(Listener)),
       "SO_UPDATE_ACCEPT_CONTEXT failed with %d\n", WSAGetLastError());
    ok(!getpeername(Socket, (SOCKADDR *)&Peer, &Length), "getpeername failed with %d\n", WSAGetLastError());
    ok(!getsockname(Client, (SOCKADDR *)&Name, &Length), "getsockname failed with %d\n", WSAGetLastError());
    ok(Peer.sin_port == Name.sin_port && Peer.sin_addr.s_addr == Name.sin_addr.s_addr, "Wrong peer\n");
    CheckShutdown(Socket, SD_RECEIVE, NO_ERROR, "updated");
    if (Sent && recv(Client, &Byte, 1, 0) == 1)
        CheckInherited(Socket, Client);
    ok(Byte == 'a', "The client received %d\n", Byte);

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

    winetest_push_context("how %d, nonblocking %d", How, NonBlocking);
    ok(!ioctlsocket(Socket, FIONBIO, &Mode), "FIONBIO failed with %d\n", WSAGetLastError());
    if (!CheckConnectEx(Socket, &Open, NO_ERROR))
    {
        closesocket(Socket);
        winetest_pop_context();
        return;
    }
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());

    CheckPeer(Socket, WSAENOTCONN, "before");
    ok(getpeername(Socket, NULL, &Length) == SOCKET_ERROR && WSAGetLastError() == WSAENOTCONN,
       "getpeername without a buffer: error %d\n", WSAGetLastError());
    CheckShutdown(Socket, How, WSAENOTCONN, "before");
    CheckShutdown(Socket, SD_BOTH + 1, WSAENOTCONN, "before");
    CheckPeer(Socket, WSAENOTCONN, "after the failed shutdown");

    /* The failed shutdown has closed neither direction */
    Length = send(Socket, "c", 1, 0);
    ok(Length == 1, "send failed with %d\n", WSAGetLastError());
    if (Length == 1)
        ok(recv(Peer, &Byte, 1, 0) == 1 && Byte == 'c', "The peer received %d, error %d\n", Byte, WSAGetLastError());
    Mode = FALSE;
    ok(!ioctlsocket(Socket, FIONBIO, &Mode), "FIONBIO failed with %d\n", WSAGetLastError());
    ok(send(Peer, "p", 1, 0) == 1, "Peer send failed with %d\n", WSAGetLastError());
    ok(recv(Socket, &Byte, 1, 0) == 1 && Byte == 'p', "Received %d, error %d\n", Byte, WSAGetLastError());

    Update(Socket);
    CheckPeer(Socket, NO_ERROR, "updated");
    CheckShutdown(Socket, SD_BOTH + 1, WSAEINVAL, "updated");
    CheckShutdown(Socket, How, NO_ERROR, "updated");
    CheckPeer(Socket, NO_ERROR, "after shutdown");
    if (How != SD_RECEIVE)
        ok(recv(Peer, &Byte, 1, 0) == 0, "The peer saw no end of stream, error %d\n", WSAGetLastError());
    closesocket(Peer);
    closesocket(Socket);
    winetest_pop_context();
}

static void
TestRefused(void)
{
    SOCKET Socket = BoundSocket();
    BOOL Connected;

    CheckConnectEx(Socket, &Closed, WSAECONNREFUSED);
    CheckPeer(Socket, WSAENOTCONN, "refused");
    CheckShutdown(Socket, SD_SEND, WSAENOTCONN, "refused");
    Connected = CheckConnectEx(Socket, &Open, NO_ERROR);
    CheckPeer(Socket, WSAENOTCONN, "ConnectEx after a refusal");
    CheckConnectEx(Socket, &Open, WSAEISCONN);
    CheckPeer(Socket, WSAENOTCONN, "second ConnectEx");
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
    BOOL Connected;

    winetest_push_context("%s, refused before %d", Extended ? "ConnectEx" : "connect", RefuseFirst);
    Overlapped.hEvent = WSACreateEvent();
    ok(!WSAEventSelect(Socket, Event, FD_CONNECT), "WSAEventSelect failed with %d\n", WSAGetLastError());
    if (RefuseFirst)
    {
        ok(connect(Socket, (SOCKADDR *)&Closed, sizeof(Closed)) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK,
           "connect error %d\n", WSAGetLastError());
        ok(WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0, "The event was not signaled\n");
        ok(!WSAEnumNetworkEvents(Socket, Event, &Events), "WSAEnumNetworkEvents failed with %d\n", WSAGetLastError());
        ok(Events.iErrorCode[FD_CONNECT_BIT] == WSAECONNREFUSED, "FD_CONNECT error %d\n", Events.iErrorCode[FD_CONNECT_BIT]);
    }
    if (Extended)
        ok(ConnectExFn(Socket, (SOCKADDR *)&Open, sizeof(Open), NULL, 0, NULL, &Overlapped) || WSAGetLastError() == WSA_IO_PENDING,
           "ConnectEx failed with %d\n", WSAGetLastError());
    else
        ok(connect(Socket, (SOCKADDR *)&Open, sizeof(Open)) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK,
           "connect error %d\n", WSAGetLastError());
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
        ok(WSAGetOverlappedResult(Socket, &Overlapped, &Bytes, TRUE, &Flags), "ConnectEx failed with %d\n", WSAGetLastError());
        Update(Socket);
        CheckPeer(Socket, NO_ERROR, "updated");
        CheckShutdown(Socket, SD_SEND, NO_ERROR, "updated");
    }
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
