/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Winsock errors across TCP connection state changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <mswsock.h>

static SOCKET
BoundSocket(SOCKADDR_IN *Address)
{
    SOCKET Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    int Length = sizeof(*Address);

    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return Socket;
    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(Socket, (SOCKADDR *)Address, Length) || getsockname(Socket, (SOCKADDR *)Address, &Length))
    {
        ok(FALSE, "Loopback bind failed with %d\n", WSAGetLastError());
        closesocket(Socket);
        return INVALID_SOCKET;
    }
    ok(Length == sizeof(*Address) && Address->sin_port, "Length %d, port %u\n", Length, ntohs(Address->sin_port));
    return Socket;
}

static void
CheckCompletions(SOCKET Socket)
{
    static const struct
    {
        NTSTATUS Status;
        int Error;
    } Cases[] = {
        { STATUS_ACCESS_DENIED, WSAEACCES },
        { STATUS_ACCESS_VIOLATION, WSAEFAULT },
        { STATUS_ADDRESS_ALREADY_ASSOCIATED, WSAEINVAL },
        { STATUS_ADDRESS_ALREADY_EXISTS, WSAEADDRINUSE },
        { STATUS_BUFFER_OVERFLOW, WSAEMSGSIZE },
        { STATUS_BUFFER_TOO_SMALL, WSAEFAULT },
        { STATUS_CANCELLED, WSA_OPERATION_ABORTED },
        { STATUS_CANT_WAIT, WSAEINVAL },
        { STATUS_CONNECTION_ABORTED, WSAECONNABORTED },
        { STATUS_CONNECTION_ACTIVE, WSAEISCONN },
        { STATUS_CONNECTION_INVALID, WSAEINVAL },
        { STATUS_CONNECTION_REFUSED, WSAECONNREFUSED },
        { STATUS_CONNECTION_RESET, WSAECONNRESET },
        { STATUS_DATA_ERROR, WSAEINVAL },
        { STATUS_DEVICE_BUSY, WSAEINVAL },
        { STATUS_EA_LIST_INCONSISTENT, WSAEINVAL },
        { STATUS_END_OF_FILE, WSAEINVAL },
        { STATUS_FILE_CLOSED, WSAEINVAL },
        { STATUS_GRACEFUL_DISCONNECT, WSAEDISCON },
        { STATUS_HOST_DOWN, WSAEHOSTDOWN },
        { STATUS_HOST_UNREACHABLE, WSAEHOSTUNREACH },
        { STATUS_INFO_LENGTH_MISMATCH, WSAEINVAL },
        { STATUS_INSUFFICIENT_RESOURCES, WSAENOBUFS },
        { STATUS_INVALID_ADDRESS, WSAEADDRNOTAVAIL },
        { STATUS_INVALID_BUFFER_SIZE, WSAEMSGSIZE },
        { STATUS_INVALID_CONNECTION, WSAENOTCONN },
        { STATUS_INVALID_DEVICE_REQUEST, WSAEINVAL },
        { STATUS_INVALID_DEVICE_STATE, WSAEINVAL },
        { STATUS_INVALID_EA_NAME, WSAEINVAL },
        { STATUS_INVALID_HANDLE, WSAENOTSOCK },
        { STATUS_INVALID_INFO_CLASS, WSAEINVAL },
        { STATUS_INVALID_PARAMETER, WSAEINVAL },
        { STATUS_INVALID_USER_BUFFER, WSAEINVAL },
        { STATUS_IO_TIMEOUT, WSAETIMEDOUT },
        { STATUS_LOCAL_DISCONNECT, WSAECONNABORTED },
        { STATUS_NETWORK_UNREACHABLE, WSAENETUNREACH },
        { STATUS_NONEXISTENT_EA_ENTRY, WSAEINVAL },
        { STATUS_NOT_IMPLEMENTED, WSAEOPNOTSUPP },
        { STATUS_NOT_SUPPORTED, WSAEOPNOTSUPP },
        { STATUS_NO_MEMORY, WSAENOBUFS },
        { STATUS_NO_SUCH_DEVICE, WSAENETDOWN },
        { STATUS_PENDING, WSA_IO_INCOMPLETE },
        { STATUS_PORT_UNREACHABLE, WSAECONNRESET },
        { STATUS_PROTOCOL_NOT_SUPPORTED, WSAEAFNOSUPPORT },
        { STATUS_REMOTE_DISCONNECT, WSAECONNRESET },
        { STATUS_REMOTE_NOT_LISTENING, WSAECONNREFUSED },
        { STATUS_UNEXPECTED_NETWORK_ERROR, WSAENETDOWN },
        { STATUS_UNSUCCESSFUL, WSAEINVAL }
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        WSAOVERLAPPED Overlapped = {0};
        DWORD Bytes = 0, Flags = 0;
        BOOL Result;
        int Error;

        /* Isolate provider translation from the status chosen by the transport. */
        Overlapped.Internal = (ULONG)Cases[i].Status;
        WSASetLastError(0xdead);
        Result = WSAGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags);
        Error = WSAGetLastError();
        ok(!Result && Error == Cases[i].Error, "Status %#lx returned %d, error %d, expected %d\n",
           Cases[i].Status, Result, Error, Cases[i].Error);
    }
}

static LPFN_CONNECTEX ConnectExFn;
static LPFN_DISCONNECTEX DisconnectExFn;
static LPFN_TRANSMITFILE TransmitFileFn;

static BOOL
GetExtension(SOCKET Socket, GUID Id, void *Function)
{
    DWORD Bytes;
    int Result = WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &Id, sizeof(Id), Function, sizeof(void *), &Bytes, NULL, NULL);

    ok(!Result && Bytes == sizeof(void *), "Extension %lx failed with %d\n", Id.Data1, WSAGetLastError());
    return !Result && Bytes == sizeof(void *);
}

static void
CheckResult(const char *Name, int Result, int Expected)
{
    int Error = Result == SOCKET_ERROR ? WSAGetLastError() : NO_ERROR;

    ok(Error == Expected && (Expected ? Result == SOCKET_ERROR : Result == 0),
       "%s returned %d, error %d, expected %d\n", Name, Result, Error, Expected);
}

static void
CheckInfo(SOCKET Socket, const SOCKADDR_IN *Address)
{
    SOCKADDR_IN Peer;
    ULONG Available = 0xdeadbeef;
    int Length = sizeof(Peer), Result;
    BOOL Enabled = TRUE;
    UCHAR Value = 0;

    Result = getpeername(Socket, (SOCKADDR *)&Peer, &Length);
    CheckResult("getpeername", Result, Address ? NO_ERROR : WSAENOTCONN);
    if (!Result && Address)
    {
        ok(Length == sizeof(Peer) && Peer.sin_family == AF_INET && Peer.sin_port == Address->sin_port &&
           Peer.sin_addr.s_addr == Address->sin_addr.s_addr, "Incorrect peer address\n");
    }
    CheckResult("TCP_NODELAY", setsockopt(Socket, IPPROTO_TCP, TCP_NODELAY, (char *)&Enabled, sizeof(Enabled)), NO_ERROR);
    Length = sizeof(Value);
    Result = getsockopt(Socket, IPPROTO_TCP, TCP_NODELAY, (char *)&Value, &Length);
    ok(!Result && Length == sizeof(Value) && Value == 1, "TCP_NODELAY readback %u, length %d, result %d\n", Value, Length, Result);
    Result = ioctlsocket(Socket, FIONREAD, &Available);
    ok(!Result && !Available, "FIONREAD returned %d, available %lu\n", Result, Available);
}

static void
CheckTransmit(SOCKET Socket, int Error)
{
    char Byte = 't';
    TRANSMIT_FILE_BUFFERS Buffers = {&Byte, 1, NULL, 0};

    CheckResult("TransmitFile", TransmitFileFn(Socket, NULL, 0, 0, NULL, &Buffers, 0) ? 0 : SOCKET_ERROR, Error);
}

static BOOL
CheckConnectEx(SOCKET Client, const SOCKADDR_IN *Address, int Error)
{
    WSAOVERLAPPED Overlapped = {0};
    DWORD Bytes = 0, Flags = 0;
    BOOL Result;

    Overlapped.hEvent = WSACreateEvent();
    ok(Overlapped.hEvent != WSA_INVALID_EVENT, "WSACreateEvent failed\n");
    if (Overlapped.hEvent == WSA_INVALID_EVENT)
        return FALSE;
    Result = ConnectExFn(Client, (const SOCKADDR *)Address, sizeof(*Address), NULL, 0, &Bytes, &Overlapped);
    if (!Result && WSAGetLastError() == WSA_IO_PENDING)
    {
        /* A bound non-listener cannot connect, regardless of when the refusal arrives. */
        if (Error == WSAECONNREFUSED)
            CheckResult("shutdown before waiting for refusal", shutdown(Client, SD_SEND), WSAENOTCONN);
        Result = WSAGetOverlappedResult(Client, &Overlapped, &Bytes, TRUE, &Flags);
    }
    CheckResult("ConnectEx", Result ? 0 : SOCKET_ERROR, Error);
    WSACloseEvent(Overlapped.hEvent);
    return Result;
}

static void
CheckUnconnected(SOCKET Client, SOCKET Listener, const SOCKADDR_IN *Address, int How)
{
    char Byte;
    SOCKET Peer;
    int Error = -1, Length = sizeof(Error), Result;

    CheckInfo(Client, NULL);
    CheckResult("send", send(Client, "s", 1, 0), WSAENOTCONN);
    CheckResult("recv", recv(Client, &Byte, 1, 0), WSAENOTCONN);
    CheckTransmit(Client, WSAENOTCONN);
    CheckResult("DisconnectEx", DisconnectExFn(Client, NULL, 0, 0) ? 0 : SOCKET_ERROR, WSAENOTCONN);
    CheckResult("shutdown", shutdown(Client, How), WSAENOTCONN);
    Result = getsockopt(Client, SOL_SOCKET, SO_ERROR, (char *)&Error, &Length);
    ok(!Result && Length == sizeof(Error) && !Error, "SO_ERROR returned %d, length %d, error %d\n", Result, Length, Error);
    CheckResult("send after failed shutdown", send(Client, "s", 1, 0), WSAENOTCONN);
    CheckResult("recv after failed shutdown", recv(Client, &Byte, 1, 0), WSAENOTCONN);

    if (CheckConnectEx(Client, Address, NO_ERROR))
    {
        Result = setsockopt(Client, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0);
        ok(!Result, "SO_UPDATE_CONNECT_CONTEXT failed with %d\n", WSAGetLastError());
        Peer = accept(Listener, NULL, NULL);
        ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
        if (Peer != INVALID_SOCKET)
        {
            Result = send(Client, "s", 1, 0);
            ok(Result == 1, "send after retry returned %d, error %d\n", Result, WSAGetLastError());
            if (Result == 1)
                ok(recv(Peer, &Byte, 1, 0) == 1 && Byte == 's', "Retry lost sent data\n");
            Result = send(Peer, "r", 1, 0);
            ok(Result == 1, "Peer send returned %d, error %d\n", Result, WSAGetLastError());
            if (Result == 1)
                ok(recv(Client, &Byte, 1, 0) == 1 && Byte == 'r', "Retry lost received data\n");
            closesocket(Peer);
        }
    }
}

enum CloseState
{
    PeerReset,
    PeerFin,
    PeerClose,
    LocalSend,
    LocalBoth
};

static void
CheckConnected(SOCKET Client, SOCKET Peer, const SOCKADDR_IN *Address, enum CloseState State)
{
    struct linger Linger = {1, 0};
    char Byte;
    int Result;
    ULONG Nonblocking = 1;

    if (State == PeerReset || State == PeerClose)
    {
        if (State == PeerReset)
            CheckResult("SO_LINGER", setsockopt(Peer, SOL_SOCKET, SO_LINGER, (char *)&Linger, sizeof(Linger)), NO_ERROR);
        CheckResult("peer close", closesocket(Peer), NO_ERROR);
        Peer = INVALID_SOCKET;
    }
    else if (State == PeerFin)
        CheckResult("peer shutdown", shutdown(Peer, SD_SEND), NO_ERROR);
    else
        CheckResult("local shutdown", shutdown(Client, State == LocalSend ? SD_SEND : SD_BOTH), NO_ERROR);

    if (State <= PeerClose)
        CheckResult("terminal recv", recv(Client, &Byte, 1, 0), State == PeerReset ? WSAECONNRESET : NO_ERROR);
    CheckInfo(Client, Address);
    if (State == LocalSend)
        CheckResult("nonblocking", ioctlsocket(Client, FIONBIO, &Nonblocking), NO_ERROR);
    Result = recv(Client, &Byte, 1, 0);
    CheckResult("recv", Result, State == PeerReset ? WSAECONNRESET : State == LocalSend ? WSAEWOULDBLOCK :
                State == LocalBoth ? WSAESHUTDOWN : NO_ERROR);
    if (State == PeerFin)
    {
        Result = send(Client, "s", 1, 0);
        ok(Result == 1, "send after FIN returned %d\n", Result);
        if (Result == 1)
            ok(recv(Peer, &Byte, 1, 0) == 1 && Byte == 's', "Peer lost data after FIN\n");
        CheckTransmit(Client, NO_ERROR);
    }
    else if (State != PeerClose)
    {
        CheckResult("send", send(Client, "s", 1, 0), State == PeerReset ? WSAECONNRESET : WSAESHUTDOWN);
        CheckTransmit(Client, State == PeerReset ? WSAECONNRESET : WSAEINVAL);
    }

    CheckConnectEx(Client, Address, WSAEISCONN);
    CheckResult("shutdown", shutdown(Client, SD_SEND), NO_ERROR);
    CheckResult("repeated shutdown", shutdown(Client, SD_SEND), NO_ERROR);
    if (State == PeerReset)
    {
        CheckResult("send after reset and shutdown", send(Client, "s", 1, 0), WSAECONNRESET);
        CheckResult("recv after reset and shutdown", recv(Client, &Byte, 1, 0), WSAECONNRESET);
        CheckResult("shutdown both after reset", shutdown(Client, SD_BOTH), NO_ERROR);
        CheckResult("recv after reset and SD_BOTH", recv(Client, &Byte, 1, 0), WSAESHUTDOWN);
        CheckResult("send after reset and SD_BOTH", send(Client, "s", 1, 0), WSAECONNRESET);
    }
    if (Peer != INVALID_SOCKET)
    {
        if (State == PeerFin)
            ok(recv(Peer, &Byte, 1, 0) == 1 && Byte == 't', "Peer lost TransmitFile data\n");
        CheckResult("peer EOF", recv(Peer, &Byte, 1, 0), NO_ERROR);
        closesocket(Peer);
    }
    CheckResult("DisconnectEx", DisconnectExFn(Client, NULL, 0, 0) ? 0 : SOCKET_ERROR, NO_ERROR);
}

static void
CheckInvalidShutdown(SOCKET Listener, const SOCKADDR_IN *Address)
{
    SOCKADDR_IN Local;
    SOCKET Peer, Client = BoundSocket(&Local);
    char Byte;
    int Result;

    if (Client == INVALID_SOCKET)
        return;
    Result = connect(Client, (const SOCKADDR *)Address, sizeof(*Address));
    CheckResult("connect for invalid shutdown", Result, NO_ERROR);
    if (!Result)
    {
        Peer = accept(Listener, NULL, NULL);
        ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
        if (Peer != INVALID_SOCKET)
        {
            CheckResult("invalid shutdown", shutdown(Client, SD_BOTH + 1), WSAEINVAL);
            Result = send(Client, "s", 1, 0);
            ok(Result == 1, "send after invalid shutdown returned %d, error %d\n", Result, WSAGetLastError());
            if (Result == 1)
                ok(recv(Peer, &Byte, 1, 0) == 1 && Byte == 's', "Invalid shutdown lost data\n");
            closesocket(Peer);
        }
    }
    closesocket(Client);
}

static void
CheckStates(SOCKET Listener, const SOCKADDR_IN *Address, const SOCKADDR_IN *Refused)
{
    SOCKADDR_IN Local, Invalid = *Address;
    SOCKET Client, Peer;
    int Result, How;
    enum CloseState State;

    CheckInvalidShutdown(Listener, Address);
    Invalid.sin_port = 0;
    for (How = SD_RECEIVE; How <= SD_BOTH; ++How)
    {
        Client = BoundSocket(&Local);
        if (Client == INVALID_SOCKET)
            return;
        winetest_push_context("port zero, shutdown %d", How);
        Result = connect(Client, (const SOCKADDR *)&Invalid, sizeof(Invalid));
        CheckResult("connect", Result, WSAEADDRNOTAVAIL);
        if (Result == SOCKET_ERROR)
            CheckUnconnected(Client, Listener, Address, How);
        winetest_pop_context();
        closesocket(Client);
    }

    Client = BoundSocket(&Local);
    if (Client == INVALID_SOCKET)
        return;
    winetest_push_context("bound");
    CheckUnconnected(Client, Listener, Address, SD_BOTH);
    winetest_pop_context();
    closesocket(Client);

    Client = BoundSocket(&Local);
    if (Client == INVALID_SOCKET)
        return;
    winetest_push_context("refused");
    Result = connect(Client, (const SOCKADDR *)Refused, sizeof(*Refused));
    CheckResult("connect", Result, WSAECONNREFUSED);
    if (Result == SOCKET_ERROR)
        CheckUnconnected(Client, Listener, Address, SD_SEND);
    winetest_pop_context();
    closesocket(Client);

    Client = BoundSocket(&Local);
    if (Client == INVALID_SOCKET)
        return;
    CheckConnectEx(Client, Refused, WSAECONNREFUSED);
    closesocket(Client);

    for (State = PeerReset; State <= LocalBoth; ++State)
    {
        Client = BoundSocket(&Local);
        if (Client == INVALID_SOCKET)
            return;
        winetest_push_context("close state %d", State);
        Result = connect(Client, (const SOCKADDR *)Address, sizeof(*Address));
        CheckResult("connect", Result, NO_ERROR);
        if (!Result)
        {
            Peer = accept(Listener, NULL, NULL);
            ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
            if (Peer != INVALID_SOCKET)
                CheckConnected(Client, Peer, Address, State);
        }
        winetest_pop_context();
        closesocket(Client);
    }
}

START_TEST(ConnectionErrors)
{
    GUID ConnectId = WSAID_CONNECTEX, DisconnectId = WSAID_DISCONNECTEX, TransmitId = WSAID_TRANSMITFILE;
    SOCKADDR_IN Address, Refused;
    SOCKET Listener, Bound;
    WSADATA Data;
    int Result = WSAStartup(MAKEWORD(2, 2), &Data);

    ok(!Result, "WSAStartup returned %d\n", Result);
    if (Result)
        return;
    Listener = BoundSocket(&Address);
    Bound = BoundSocket(&Refused);
    if (Listener != INVALID_SOCKET && Bound != INVALID_SOCKET)
    {
        CheckCompletions(Bound);
        Result = listen(Listener, SOMAXCONN);
        CheckResult("listen", Result, NO_ERROR);
        if (!Result && GetExtension(Listener, ConnectId, (void *)&ConnectExFn) && GetExtension(Listener, DisconnectId, (void *)&DisconnectExFn) &&
            GetExtension(Listener, TransmitId, (void *)&TransmitFileFn))
            CheckStates(Listener, &Address, &Refused);
    }
    if (Bound != INVALID_SOCKET)
        closesocket(Bound);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}
