/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creating, duplicating and closing sockets, and the start and end of the provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

static VOID Lifetime(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 1234;

    HOST_CHECK(Open(EndpointHandle) == 1 && Sim.Contexts == 1 && Sim.Upcalls == 1);
    HOST_CHECK(SharedOf(Socket)->State == SocketOpen);
    HOST_CHECK(SharedOf(Socket)->AddressFamily == AF_INET && SharedOf(Socket)->Protocol == IPPROTO_TCP);
    HOST_CHECK(WSPCloseSocket(Socket, &Error) == 0);
    HOST_CHECK(Notes(WSH_NOTIFY_CLOSE) == 1);
    HOST_CHECK(!GetSocketStructure(Socket));
    HOST_CHECK(WSPCloseSocket(Socket, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    HOST_CHECK(Sim.BadCloses == 0);
    NothingLeft();
}

static VOID TripletFromProtocol(VOID)
{
    SOCKET Socket = NewSocketOf(0, 0, 0, WSA_FLAG_OVERLAPPED);

    HOST_CHECK(SharedOf(Socket)->AddressFamily == AF_INET && SharedOf(Socket)->SocketType == SOCK_STREAM);
    Close(Socket);
    NothingLeft();
}

static VOID CreateFailures(VOID)
{
    INT Error = 0;

    Sim.FailHelper = TRUE;
    HOST_CHECK(WSPSocket(AF_INET, SOCK_STREAM, 0, &TcpInfo, 0, 0, &Error) == INVALID_SOCKET && Error == WSAEAFNOSUPPORT);
    NothingLeft();
    Sim.FailHelper = FALSE;
    Error = 0;
    Refuse(1, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(WSPSocket(AF_INET, SOCK_STREAM, 0, &TcpInfo, 0, 0, &Error) == INVALID_SOCKET && Error == WSAENOBUFS);
    NothingLeft();
}

static VOID CreateWithoutMemory(VOID)
{
    INT Error;
    SOCKET Socket;
    ULONG Left;

    /* The first call of the thread allocates more than the others */
    Close(NewSocket());
    for (Left = 1; Left < 12; Left++)
    {
        Sim.AllocationsLeft = Left;
        Error = 0;
        Socket = WSPSocket(AF_INET, SOCK_STREAM, 0, &TcpInfo, 0, 0, &Error);
        Sim.AllocationsLeft = 0;
        if (Socket != INVALID_SOCKET)
            break;
        HOST_CHECK_MSG(Error == WSAENOBUFS, "allocation %u: error %d", Left, Error);
        NothingLeft();
    }
    HOST_CHECK(Left > 1 && Left < 12);
    if (Socket != INVALID_SOCKET)
        Close(Socket);
    NothingLeft();
}

static VOID UpcallFails(VOID)
{
    INT Error = 0;

    Sim.FailUpcall = TRUE;
    HOST_CHECK(WSPSocket(AF_INET, SOCK_STREAM, 0, &TcpInfo, 0, 0, &Error) == INVALID_SOCKET && Error == WSAENOBUFS);
    NothingLeft();
}

static VOID Inheritance(VOID)
{
    SOCKET Socket = NewSocket();

    HOST_CHECK(Sim.OpenAttributes & OBJ_INHERIT);
    Close(Socket);
    Socket = NewSocketOf(AF_INET, SOCK_STREAM, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
    HOST_CHECK(!(Sim.OpenAttributes & OBJ_INHERIT));
    Close(Socket);
}

static VOID CloseWithoutEvent(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0, Result;

    RunOutOfEvents();
    Result = WSPCloseSocket(Socket, &Error);
    HOST_CHECK_MSG(Result == 0 || Error == WSAENOBUFS, "result %d, error %d", Result, Error);
    HOST_CHECK(Result == 0 || GetSocketStructure(Socket));
}

/* How the connection ends is the driver's decision, which knows whether data is left behind */
static VOID CloseConnected(VOID)
{
    SOCKET Socket = ConnectedSocket();

    Forget();
    Close(Socket);
    HOST_CHECK(!Find(IOCTL_AFD_DISCONNECT));
    HOST_CHECK(Sim.BadCloses == 0);
    NothingLeft();
}

static VOID Linger(VOID)
{
    static const struct linger Now = { 1, 0 }, Two = { 1, 2 };
    SOCKET Socket = ConnectedSocket();
    PAFD_DISCONNECT_INFO Info;
    INT Error = 0;

    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_LINGER, (const char *)&Now, sizeof(Now), &Error) == 0);
    Close(Socket);
    Info = Find(IOCTL_AFD_DISCONNECT) ? (PAFD_DISCONNECT_INFO)Find(IOCTL_AFD_DISCONNECT)->Input : NULL;
    HOST_CHECK(Info && Info->DisconnectType & AFD_DISCONNECT_ABORT);

    Socket = ConnectedSocket();
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_LINGER, (const char *)&Two, sizeof(Two), &Error) == 0);
    Sim.SendsInProgress = 1;
    Sim.SendsLeaveAfter = 600;
    Forget();
    Close(Socket);
    HOST_CHECK(!Find(IOCTL_AFD_DISCONNECT));
    HOST_CHECK_MSG(Sim.Slept >= 600 && Sim.Slept < 2000, "slept %u", Sim.Slept);

    Socket = ConnectedSocket();
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_LINGER, (const char *)&Two, sizeof(Two), &Error) == 0);
    Sim.SendsInProgress = 1;
    Sim.SendsLeaveAfter = 0;
    Sim.Slept = 0;
    Close(Socket);
    HOST_CHECK_MSG(Sim.Slept >= 1900 && Sim.Slept <= 2200, "slept %u", Sim.Slept);
    Info = Find(IOCTL_AFD_DISCONNECT) ? (PAFD_DISCONNECT_INFO)Find(IOCTL_AFD_DISCONNECT)->Input : NULL;
    HOST_CHECK(Info && Info->DisconnectType & AFD_DISCONNECT_ABORT);
    NothingLeft();
}

static VOID LingerNonBlocking(VOID)
{
    static const struct linger Two = { 1, 2 };
    SOCKET Socket = ConnectedSocket();
    INT Error = 0;

    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_LINGER, (const char *)&Two, sizeof(Two), &Error) == 0);
    SharedOf(Socket)->NonBlocking = TRUE;
    Sim.SendsInProgress = 1;
    HOST_CHECK(WSPCloseSocket(Socket, &Error) == SOCKET_ERROR && Error == WSAEWOULDBLOCK);
    HOST_CHECK(Notes(WSH_NOTIFY_CLOSE) == 0);
    HOST_CHECK(GetSocketStructure(Socket) && SharedOf(Socket)->State == SocketConnected);
    Sim.SendsInProgress = 0;
    Close(Socket);
    NothingLeft();
}

static VOID HelperRefusesClose(VOID)
{
    SOCKET Socket = NewSocket();

    Sim.NoteResult = WSAEFAULT;
    Close(Socket);
    Sim.NoteResult = NO_ERROR;
    NothingLeft();
}

static VOID CloseReference(VOID)
{
    SOCKET Socket = NewSocket();
    PSOCKET_INFORMATION Reference = SockFindAndReferenceSocket(Socket);

    HOST_CHECK(Reference != NULL);
    Close(Socket);
    HOST_CHECK(Reference && Reference->Handle == Socket);
    if (Reference)
        SockDereferenceSocket(Reference);
    NothingLeft();
}

static VOID Duplicate(VOID)
{
    SOCKET Socket = ConnectedSocket(), Copy;
    WSAPROTOCOL_INFOW Info;
    INT Error = 0;

    HOST_CHECK(WSPDuplicateSocket(Socket, 44, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    HOST_CHECK(WSPDuplicateSocket(Socket, 0, &Info, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    HOST_CHECK(WSPDuplicateSocket(0x4444, 44, &Info, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    memset(&Info, 0, sizeof(Info));
    HOST_CHECK(WSPDuplicateSocket(Socket, 44, &Info, &Error) == 0);
    HOST_CHECK(Open(EndpointHandle) == 2 && Open(ProcessHandle) == 0);
    HOST_CHECK(Info.iAddressFamily == AF_INET && Info.iSocketType == SOCK_STREAM);
    HOST_CHECK(Info.dwServiceFlags3 && Info.dwServiceFlags4);

    Copy = WSPSocket(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, &Info, 0, WSA_FLAG_OVERLAPPED, &Error);
    HOST_CHECK(Copy != INVALID_SOCKET && Copy != Socket);
    if (Copy == INVALID_SOCKET)
        return;
    HOST_CHECK(SharedOf(Copy)->State == SocketConnected);
    HOST_CHECK(GetSocketStructure(Socket)->LocalAddress == (PSOCKADDR)&SharedOf(Socket)->WSLocalAddress);
    HOST_CHECK(GetSocketStructure(Socket)->RemoteAddress == (PSOCKADDR)&SharedOf(Socket)->WSRemoteAddress);
    Forget();
    Close(Socket);
    HOST_CHECK(!Find(IOCTL_AFD_DISCONNECT));
    HOST_CHECK(SharedOf(Copy)->State == SocketConnected);
    Sim.Holders[IndexOf((HANDLE)Copy)] = 1;
    Close(Copy);
    HOST_CHECK(!Find(IOCTL_AFD_DISCONNECT));
    HOST_CHECK(Sim.BadCloses == 0);
    NothingLeft();
}

/* The other process sees what the socket became between the duplicate and its use */
static VOID DuplicateFollows(VOID)
{
    SOCKET Socket = NewSocket(), Copy;
    DWORD Timeout = 700, Value = 0;
    INT Length = sizeof(Value), Error = 0;
    WSAPROTOCOL_INFOW Info;

    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Timeout, sizeof(Timeout), &Error) == 0);
    HOST_CHECK(WSPDuplicateSocket(Socket, 44, &Info, &Error) == 0);
    HOST_CHECK(Connect(Socket, &Error) == 0);
    Copy = WSPSocket(0, 0, 0, &Info, 0, 0, &Error);
    HOST_CHECK(Copy != INVALID_SOCKET);
    if (Copy == INVALID_SOCKET)
        return;
    HOST_CHECK(SharedOf(Copy)->State == SocketConnected);
    HOST_CHECK(WSPGetSockOpt(Copy, SOL_SOCKET, SO_RCVTIMEO, (char *)&Value, &Length, &Error) == 0 && Value == Timeout);
}

/* A socket that another process created is known by its handle alone */
static VOID Inherited(VOID)
{
    SOCKET Socket = ConnectedSocket(), Handle;
    PSOCKET_INFORMATION Adopted;
    WSPPROC_TABLE Procedures;
    static const WSPUPCALLTABLE Table;
    WSPDATA Data;
    LONG Blocks;
    INT Error = 0;
    DWORD Bytes = 0, Flags = 0;
    ULONG Left;

    Handle = (SOCKET)NewHandle(EndpointHandle);
    Adopted = GetSocketStructure(Handle);
    HOST_CHECK(Adopted && Adopted->SharedData->State == SocketConnected && Adopted->HelperContext);
    HOST_CHECK(Adopted && Adopted->ProtocolInfo.iSocketType == SOCK_STREAM && Adopted->ProtocolInfo.dwCatalogEntryId == 1001);
    HOST_CHECK(Adopted && Adopted->TdiAddressHandle);
    Close(Handle);

    Sim.Transfers = TRUE;
    HOST_CHECK(WSPStartup(MAKEWORD(2, 2), &Data, &TcpInfo, Table, &Procedures) == 0);
    Handle = (SOCKET)NewHandle(EndpointHandle);
    HOST_CHECK(Procedures.lpWSPRecv(Handle, NULL, 0, &Bytes, &Flags, NULL, NULL, NULL, &Error) == 0);
    HOST_CHECK_MSG(ReferencesDuringCall == 2, "%d references", ReferencesDuringCall);
    Close(Handle);

    Blocks = Sim.Blocks;
    for (Left = 1; Left < 12; Left++)
    {
        Handle = (SOCKET)NewHandle(EndpointHandle);
        Sim.AllocationsLeft = Left;
        Adopted = GetSocketStructure(Handle);
        Sim.AllocationsLeft = 0;
        if (Adopted)
            break;
        HOST_CHECK_MSG(Sim.Blocks == Blocks && Sim.Contexts == 1, "allocation %u: %d blocks, %u contexts", Left, Sim.Blocks - Blocks,
                       Sim.Contexts);
        NtClose((HANDLE)Handle);
    }
    HOST_CHECK(Left > 1 && Left < 12);
    if (Adopted)
        Close(Handle);
    Close(Socket);
    NothingLeft();
}

static VOID DuplicateFails(VOID)
{
    SOCKET Socket = NewSocket();
    WSAPROTOCOL_INFOW Info;
    ULONG Left, Sockets;
    INT Error;

    Sockets = Open(EndpointHandle);
    for (Left = 1; Left < 2; Left++)
    {
        Sim.DuplicatesLeft = Left;
        Error = 0;
        HOST_CHECK(WSPDuplicateSocket(Socket, 44, &Info, &Error) == SOCKET_ERROR);
        HOST_CHECK_MSG(Error == WSAEMFILE, "duplicate %u: error %d", Left, Error);
        HOST_CHECK(Open(EndpointHandle) == Sockets && Open(ProcessHandle) == 0);
    }
    Sim.DuplicatesLeft = 0;
    Close(Socket);
    NothingLeft();
}

static VOID Startup(VOID)
{
    static const WSPUPCALLTABLE Table;
    WSPPROC_TABLE Procedures;
    WSPDATA Data;
    INT Error = 0;

    HOST_CHECK(WSPStartup(MAKEWORD(1, 1), &Data, &TcpInfo, Table, &Procedures) == WSAVERNOTSUPPORTED);
    memset(&Procedures, 0, sizeof(Procedures));
    HOST_CHECK(WSPStartup(MAKEWORD(2, 2), &Data, &TcpInfo, Table, &Procedures) == 0);
    HOST_CHECK(Data.wVersion == MAKEWORD(2, 2) && Data.wHighVersion == MAKEWORD(2, 2));
    HOST_CHECK(Procedures.lpWSPSocket && Procedures.lpWSPCloseSocket && Procedures.lpWSPIoctl && Procedures.lpWSPSelect
               && Procedures.lpWSPAccept && Procedures.lpWSPAddressToString && Procedures.lpWSPSendDisconnect);
    HOST_CHECK(WSPCleanup(&Error) == 0);
    HOST_CHECK(WSPCleanup(&Error) == 0);
    HOST_CHECK(WSPCleanup(&Error) == SOCKET_ERROR && Error == WSANOTINITIALISED);
}

static VOID LastCleanup(VOID)
{
    INT Error = 0;

    NewSocket();
    BoundSocket();
    ConnectedSocket();
    HOST_CHECK(WSPCleanup(&Error) == 0);
    NothingLeft();
}

static VOID WrappedCallKeepsSocket(VOID)
{
    static const WSPUPCALLTABLE Table;
    WSPPROC_TABLE Procedures;
    WSPDATA Data;
    SOCKET Socket = NewSocket();
    WSAOVERLAPPED Overlapped = { 0 };
    WSANETWORKEVENTS Events;
    INT Error = 0;
    DWORD Bytes = 0, Flags;

    HOST_CHECK(WSPStartup(MAKEWORD(2, 2), &Data, &TcpInfo, Table, &Procedures) == 0);
    HOST_CHECK(Procedures.lpWSPListen(0x4444, 5, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    Sim.Transfers = TRUE;
    Sim.Connected = TRUE;
    SharedOf(Socket)->State = SocketConnected;
    HOST_CHECK(Procedures.lpWSPSend(Socket, NULL, 0, &Bytes, 0, NULL, NULL, NULL, &Error) == 0 && ReferencesDuringCall == 2);
    HOST_CHECK(Procedures.lpWSPRecv(Socket, NULL, 0, &Bytes, &Bytes, NULL, NULL, NULL, &Error) == 0 && ReferencesDuringCall == 2);
    HOST_CHECK(Procedures.lpWSPRecvFrom(Socket, NULL, 0, &Bytes, &Bytes, NULL, NULL, NULL, NULL, NULL, &Error) == 0
               && ReferencesDuringCall == 2);
    HOST_CHECK(Procedures.lpWSPEnumNetworkEvents(Socket, NULL, &Events, &Error) == 0 && ReferencesDuringCall == 2);
    HOST_CHECK(Procedures.lpWSPGetOverlappedResult(Socket, &Overlapped, &Bytes, FALSE, &Flags, &Error) && ReferencesDuringCall == 2);
    HOST_CHECK(Procedures.lpWSPSendDisconnect(Socket, NULL, &Error) == 0 && ReferencesDuringCall == 2);
    HOST_CHECK(Procedures.lpWSPRecvDisconnect(Socket, NULL, &Error) == 0 && ReferencesDuringCall == 2);
    HOST_CHECK(GetSocketStructure(Socket)->RefCount == 1);
    HOST_CHECK(Procedures.lpWSPCloseSocket(Socket, &Error) == 0);
    HOST_CHECK(Procedures.lpWSPCloseSocket(Socket, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    NothingLeft();
}

int main(void)
{
    RUN(Lifetime);
    RUN(TripletFromProtocol);
    RUN(CreateFailures);
    RUN(CreateWithoutMemory);
    RUN(UpcallFails);
    RUN(Inheritance);
    RUN(CloseWithoutEvent);
    RUN(CloseConnected);
    RUN(Linger);
    RUN(LingerNonBlocking);
    RUN(HelperRefusesClose);
    RUN(CloseReference);
    RUN(Duplicate);
    RUN(DuplicateFollows);
    RUN(DuplicateFails);
    RUN(Inherited);
    RUN(Startup);
    RUN(LastCleanup);
    RUN(WrappedCallKeepsSocket);
    return HOST_CHECK_DONE();
}
