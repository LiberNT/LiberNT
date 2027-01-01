/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connecting: blocking, nonblocking, through ConnectEx, datagram sockets, connect data, failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

static INT ConnectTo(SOCKET Socket, USHORT Family, ULONG Address, USHORT Port, INT Length, PINT Error)
{
    union { SOCKADDR_IN Name; SOCKADDR_STORAGE Room; UCHAR More[300]; } Name;

    memset(&Name, 0, sizeof(Name));
    Name.Name = Address4(Address, Port);
    Name.Name.sin_family = Family;
    return WSPConnect(Socket, (SOCKADDR *)&Name, Length, NULL, NULL, NULL, NULL, Error);
}

static SOCKET NonBlockingSocket(VOID)
{
    SOCKET Socket = BoundSocket();

    SharedOf(Socket)->NonBlocking = TRUE;
    return Socket;
}

static VOID Blocking(VOID)
{
    SOCKET Socket = NewSocket();
    PAFD_CONNECT_INFO Info;
    INT Error = 77;

    Sim.Pend = TRUE;
    HOST_CHECK(Connect(Socket, &Error) == 0 && Error == NO_ERROR);
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 1 && Count(IOCTL_AFD_CONNECT) == 1);
    Info = (PAFD_CONNECT_INFO)Find(IOCTL_AFD_CONNECT)->Input;
    HOST_CHECK(Info->RemoteAddress.TAAddressCount == 1 && Info->RemoteAddress.Address[0].AddressLength == 14);
    HOST_CHECK(Info->RemoteAddress.Address[0].AddressType == AF_INET);
    HOST_CHECK(!memcmp(Info->RemoteAddress.Address[0].Address, "\x12\x34\x7f\0\0\1", 6));
    HOST_CHECK(SharedOf(Socket)->State == SocketConnected && SharedOf(Socket)->ConnectTime == Sim.Now / 1000);
    HOST_CHECK(((PSOCK_SHARED_INFO)Sim.Context)->State == SocketConnected);
    HOST_CHECK(GetSocketStructure(Socket)->TdiConnectionHandle != NULL && Notes(WSH_NOTIFY_CONNECT) == 1);
    Close(Socket);
    NothingLeft();
}

static VOID Refused(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0;

    Refuse(IOCTL_AFD_CONNECT, STATUS_CONNECTION_REFUSED, 1);
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAECONNREFUSED);
    HOST_CHECK(SharedOf(Socket)->State == SocketBound && Notes(WSH_NOTIFY_CONNECT_ERROR) == 1);
    Refuse(IOCTL_AFD_CONNECT, STATUS_ADDRESS_ALREADY_ASSOCIATED, 1);
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEALREADY);
    HOST_CHECK(Connect(Socket, &Error) == 0);
    Refuse(IOCTL_AFD_CONNECT, STATUS_CONNECTION_ACTIVE, 1);
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEISCONN);
    HOST_CHECK(SharedOf(Socket)->State == SocketConnected);
    Close(Socket);
    Socket = NewSocket();
    Refuse(IOCTL_AFD_BIND, STATUS_ADDRESS_ALREADY_EXISTS, 1);
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEADDRINUSE && !Find(IOCTL_AFD_CONNECT));
    Close(Socket);
    NothingLeft();
}

static VOID BadAddresses(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0;

    HOST_CHECK(ConnectTo(0x4444, AF_INET, 1, 1, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    Error = 0;
    HOST_CHECK(ConnectTo(Socket, AF_INET, 1, 1, sizeof(SOCKADDR_IN) - 1, &Error) == SOCKET_ERROR);
    HOST_CHECK_MSG(Error == WSAEFAULT, "short name: error %d", Error);
    Error = 0;
    HOST_CHECK(ConnectTo(Socket, AF_INET6, 1, 1, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR);
    HOST_CHECK_MSG(Error == WSAEAFNOSUPPORT, "other family: error %d", Error);
    HOST_CHECK(!Find(IOCTL_AFD_CONNECT));
}

static VOID NullAddress(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0;

    HOST_CHECK(WSPConnect(Socket, NULL, sizeof(SOCKADDR_IN), NULL, NULL, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    HOST_CHECK(WSPConnect(Socket, (SOCKADDR *)1, sizeof(SOCKADDR_IN), NULL, NULL, NULL, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
}

static VOID LongAddresses(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0;

    HOST_CHECK(ConnectTo(Socket, AF_INET, 1, 1, sizeof(SOCKADDR_STORAGE), &Error) == 0);
    HOST_CHECK(((PAFD_CONNECT_INFO)Find(IOCTL_AFD_CONNECT)->Input)->RemoteAddress.Address[0].AddressLength == 14);
    Close(Socket);
    Socket = NewSocket();
    HOST_CHECK(ConnectTo(Socket, AF_INET, 1, 1, 300, &Error) == 0);
    Close(Socket);
    NothingLeft();
}

static VOID WithoutResources(VOID)
{
    SOCKET Socket;
    ULONG Left;
    INT Error, Result = 0;

    Socket = BoundSocket();
    RunOutOfEvents();
    Error = 0;
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAENOBUFS && !Find(IOCTL_AFD_CONNECT));
    Sim.FailEvents = FALSE;
    Close(Socket);
    for (Left = 1; Left < 9; Left++)
    {
        Socket = NewSocket();
        SharedOf(Socket)->NonBlocking = TRUE;
        Error = 0;
        Sim.AllocationsLeft = Left;
        Result = Connect(Socket, &Error);
        Sim.AllocationsLeft = 0;
        Close(Socket);
        if (!Result)
            break;
        HOST_CHECK(Error == WSAENOBUFS);
    }
    HOST_CHECK(!Result);
    NothingLeft();
}

static VOID NonBlockingEnds(NTSTATUS Status)
{
    SOCKET Socket = NonBlockingSocket();
    INT Error = 0, Value = -1, Length = sizeof(Value);

    StartNotifications();
    SharedOf(Socket)->AsyncEvents = FD_CONNECT | FD_WRITE;
    Sim.PendCode = IOCTL_AFD_CONNECT;
    Sim.LateStatus = Status;
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEWOULDBLOCK);
    HOST_CHECK(SharedOf(Socket)->State == SocketBound && Sim.Worker);
    HOST_CHECK((SharedOf(Socket)->AsyncDisabledEvents & (FD_CONNECT | FD_WRITE)) == (FD_CONNECT | FD_WRITE));
    Refuse(IOCTL_AFD_SELECT, STATUS_TIMEOUT, 9);
    RunWorker();
    HOST_CHECK(SharedOf(Socket)->State == (Status ? SocketBound : SocketConnected));
    HOST_CHECK(!(SharedOf(Socket)->AsyncDisabledEvents & (FD_CONNECT | FD_WRITE)));
    HOST_CHECK(Notes(Status ? WSH_NOTIFY_CONNECT_ERROR : WSH_NOTIFY_CONNECT) == 1);
    Refuse(0, 0, 0);
    Sim.PollEvents = Status ? AFD_EVENT_CONNECT_FAIL : AFD_EVENT_CONNECT;
    Sim.PollStatus = Status;
    HOST_CHECK(WSPGetSockOpt(Socket, SOL_SOCKET, SO_ERROR, (char *)&Value, &Length, &Error) == 0);
    HOST_CHECK(Value == (Status ? WSAECONNREFUSED : NO_ERROR));
    SharedOf(Socket)->AsyncEvents = 0;
    RunQueue();
    Close(Socket);
    NothingLeft();
}
static VOID NonBlockingSucceeds(VOID) { NonBlockingEnds(STATUS_SUCCESS); }
static VOID NonBlockingRefused(VOID) { NonBlockingEnds(STATUS_CONNECTION_REFUSED); }

static VOID NonBlockingAtOnce(VOID)
{
    SOCKET Socket = NonBlockingSocket();
    INT Error = 0;

    HOST_CHECK(Connect(Socket, &Error) == 0 && !Sim.Worker && SharedOf(Socket)->State == SocketConnected);
    Close(Socket);
    Socket = NonBlockingSocket();
    Refuse(IOCTL_AFD_CONNECT, STATUS_NETWORK_UNREACHABLE, 1);
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAENETUNREACH && !Sim.Worker);
    Close(Socket);
    /* No worker to be had: the call waits */
    Socket = NonBlockingSocket();
    Sim.QueueFails = TRUE;
    Sim.PendCode = IOCTL_AFD_CONNECT;
    HOST_CHECK(Connect(Socket, &Error) == 0 && SharedOf(Socket)->State == SocketConnected);
    Close(Socket);
    NothingLeft();
}

/* The socket is closed, and its handle belongs to another one, before the connect ends */
static VOID ClosedBeforeTheEnd(VOID)
{
    SOCKET Socket = NonBlockingSocket(), Next;
    INT Error = 0;

    Sim.PendCode = IOCTL_AFD_CONNECT;
    HOST_CHECK(Connect(Socket, &Error) == SOCKET_ERROR && Error == WSAEWOULDBLOCK);
    Close(Socket);
    Next = NewSocket();
    HOST_CHECK(Next == Socket);
    RunWorker();
    HOST_CHECK_MSG(SharedOf(Next)->State == SocketOpen, "state %u", SharedOf(Next)->State);
    HOST_CHECK(!Notes(WSH_NOTIFY_CONNECT));
    Close(Next);
    NothingLeft();
}

static VOID Datagram(VOID)
{
    SOCKET Socket = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    INT Error = 0;

    HOST_CHECK(Connect(Socket, &Error) == 0 && SharedOf(Socket)->State == SocketConnected);
    HOST_CHECK(Connect(Socket, &Error) == 0 && SharedOf(Socket)->State == SocketConnected);
    HOST_CHECK(ConnectTo(Socket, AF_UNSPEC, 0, 0, sizeof(SOCKADDR_IN), &Error) == 0 && SharedOf(Socket)->State == SocketBound);
    HOST_CHECK(Connect(Socket, &Error) == 0 && SharedOf(Socket)->State == SocketConnected);
    HOST_CHECK(ConnectTo(Socket, AF_INET, 0, 0, sizeof(SOCKADDR_IN), &Error) == 0 && SharedOf(Socket)->State == SocketBound);
    SharedOf(Socket)->NonBlocking = TRUE;
    HOST_CHECK(Connect(Socket, &Error) == 0 && SharedOf(Socket)->State == SocketConnected);
    HOST_CHECK(ConnectTo(Socket, AF_UNSPEC, 0, 0, sizeof(SOCKADDR_IN), &Error) == 0 && SharedOf(Socket)->State == SocketBound);
    Close(Socket);
    NothingLeft();
}

static VOID ConnectDataOf(NTSTATUS Status, BOOLEAN NonBlocking)
{
    SOCKADDR_IN Name = Address4(0x0100007F, PEER_PORT);
    CHAR Out[4] = "abc", In[32];
    WSABUF Caller = { 3, Out }, Callee = { sizeof(In), In }, Empty = { 0, NULL };
    SOCKET Socket = BoundSocket();
    INT Error = 0;

    SharedOf(Socket)->NonBlocking = NonBlocking;
    if (Status)
        Refuse(IOCTL_AFD_GET_CONNECT_DATA, Status, 1);
    HOST_CHECK(WSPConnect(Socket, (SOCKADDR *)&Name, sizeof(Name), &Caller, &Callee, NULL, NULL, &Error) == 0);
    HOST_CHECK(Find(IOCTL_AFD_SET_CONNECT_DATA) && !memcmp(Find(IOCTL_AFD_SET_CONNECT_DATA)->Input, "abc", 3));
    HOST_CHECK(Find(IOCTL_AFD_SET_CONNECT_DATA_SIZE) && *(PULONG)Find(IOCTL_AFD_SET_CONNECT_DATA_SIZE)->Input == sizeof(In));
    HOST_CHECK(Find(IOCTL_AFD_GET_CONNECT_DATA) != NULL);
    HOST_CHECK(SharedOf(Socket)->State == SocketConnected);
    HOST_CHECK(!Status || !Callee.len);
    Close(Socket);

    Socket = BoundSocket();
    Callee = Empty;
    HOST_CHECK(WSPConnect(Socket, (SOCKADDR *)&Name, sizeof(Name), &Empty, &Callee, NULL, NULL, &Error) == 0);
    HOST_CHECK(!Find(IOCTL_AFD_SET_CONNECT_DATA) && !Find(IOCTL_AFD_SET_CONNECT_DATA_SIZE));
    Close(Socket);
    NothingLeft();
}
static VOID ConnectData(VOID) { ConnectDataOf(STATUS_SUCCESS, FALSE); }
static VOID ConnectDataNonBlocking(VOID) { ConnectDataOf(STATUS_SUCCESS, TRUE); }
static VOID ConnectDataMissing(VOID) { ConnectDataOf(STATUS_INVALID_DEVICE_STATE, FALSE); }

static BOOL Extended(SOCKET Socket, INT Length, LPOVERLAPPED Overlapped)
{
    union { SOCKADDR_IN Name; UCHAR Room[300]; } Name;
    DWORD Sent = 0;

    memset(&Name, 0, sizeof(Name));
    Name.Name = Address4(0x0100007F, PEER_PORT);
    Sim.LastError = 0;
    return WSPConnectEx(Socket, (SOCKADDR *)&Name, Length, "hello", 5, &Sent, Overlapped);
}

static VOID ConnectEx(VOID)
{
    SOCKET Socket = BoundSocket();
    OVERLAPPED Overlapped = { 0 };
    PAFD_SUPER_CONNECT_INFO Info;
    CALL *Call;

    Sim.PendCode = IOCTL_AFD_SUPER_CONNECT;
    Overlapped.hEvent = NewHandle(EventHandle);
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSA_IO_PENDING);
    Call = Find(IOCTL_AFD_SUPER_CONNECT);
    Info = (PAFD_SUPER_CONNECT_INFO)Call->Input;
    HOST_CHECK(Info->RemoteAddress.Address[0].AddressLength == 14 && Info->RemoteAddress.Address[0].AddressType == AF_INET);
    HOST_CHECK(Call->Event == Overlapped.hEvent && Call->Iosb == (PIO_STATUS_BLOCK)&Overlapped && Call->OutputLength == 5);
    HOST_CHECK_MSG(Call->Context == &Overlapped, "context %p", Call->Context);
    NtClose(Overlapped.hEvent);
    memset(Sim.Waiting, 0, sizeof(Sim.Waiting));
    Overlapped.hEvent = (HANDLE)((ULONG_PTR)NewHandle(EventHandle) | 1);
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSA_IO_PENDING);
    HOST_CHECK(Find(IOCTL_AFD_SUPER_CONNECT)->Context == NULL);
    Overlapped.hEvent = NULL;
    Sim.PendCode = 0;
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == TRUE || Sim.LastError == WSA_IO_PENDING);
    HOST_CHECK(Find(IOCTL_AFD_SUPER_CONNECT)->Context == &Overlapped);
}

static VOID ConnectExErrors(VOID)
{
    SOCKET Socket = NewSocket();
    OVERLAPPED Overlapped = { 0 };
    BOOL Result;

    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), NULL) == FALSE && Sim.LastError == ERROR_INVALID_PARAMETER);
    HOST_CHECK(Extended(0x4444, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSAENOTSOCK);
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSAEINVAL);
    Close(Socket);
    Socket = BoundSocket();
    Refuse(IOCTL_AFD_SUPER_CONNECT, STATUS_NETWORK_UNREACHABLE, 1);
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSAENETUNREACH);
    Result = Extended(Socket, 1, &Overlapped);
    HOST_CHECK_MSG(Result == FALSE && Sim.LastError == WSAEFAULT, "one byte: %d, error %u", Result, Sim.LastError);
    Result = Extended(Socket, 300, &Overlapped);
    HOST_CHECK_MSG(Result == FALSE && Sim.LastError != NO_ERROR, "300 bytes: %d, error %u", Result, Sim.LastError);
    Close(Socket);
    Socket = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    SharedOf(Socket)->State = SocketBound;
    Refuse(IOCTL_AFD_SUPER_CONNECT, STATUS_INVALID_PARAMETER, 1);
    Result = Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped);
    HOST_CHECK_MSG(Result == FALSE && Sim.LastError == WSAEINVAL, "datagram: %d, error %u", Result, Sim.LastError);
    Close(Socket);
    NothingLeft();
}

static VOID ConnectExBadAddress(VOID)
{
    SOCKET Socket = BoundSocket();
    OVERLAPPED Overlapped = { 0 };
    DWORD Sent;

    HOST_CHECK(WSPConnectEx(Socket, NULL, sizeof(SOCKADDR_IN), NULL, 0, &Sent, &Overlapped) == FALSE && Sim.LastError == WSAEFAULT);
}

/* SO_UPDATE_CONNECT_CONTEXT makes a socket that ConnectEx connected a complete one */
static VOID UpdateContext(VOID)
{
    SOCKET Socket = BoundSocket();
    SOCKADDR_IN Name;
    INT Error = 0, Length = sizeof(Name), Result;
    DWORD Seconds = 0;

    StartNotifications();
    Sim.Connected = TRUE;
    SharedOf(Socket)->AsyncEvents = FD_CONNECT;
    SharedOf(Socket)->AsyncDisabledEvents = FD_CONNECT | FD_WRITE;
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0, &Error) == 0);
    HOST_CHECK(SharedOf(Socket)->State == SocketConnected && !(SharedOf(Socket)->AsyncDisabledEvents & (FD_CONNECT | FD_WRITE)));
    HOST_CHECK(GetSocketStructure(Socket)->TdiConnectionHandle != NULL && Notes(WSH_NOTIFY_CONNECT) == 1);
    HOST_CHECK(WSPGetPeerName(Socket, (SOCKADDR *)&Name, &Length, &Error) == 0);
    Sim.Now += 3000;
    Length = sizeof(Seconds);
    HOST_CHECK(WSPGetSockOpt(Socket, SOL_SOCKET, SO_CONNECT_TIME, (char *)&Seconds, &Length, &Error) == 0);
    HOST_CHECK_MSG(Seconds == 3, "connected for %u seconds", Seconds);
    SharedOf(Socket)->AsyncEvents = 0;
    RunQueue();
    Close(Socket);
    NothingLeft();

    Socket = BoundSocket();
    Sim.Connected = FALSE;
    Error = 0;
    Result = WSPSetSockOpt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0, &Error);
    HOST_CHECK_MSG(Result == SOCKET_ERROR && Error == WSAENOTCONN, "not connected: %d, error %d", Result, Error);
    Refuse(IOCTL_AFD_GET_CONTEXT, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0, &Error) == SOCKET_ERROR);
    Close(Socket);
    NothingLeft();
}

static VOID BeforeTheUpdate(VOID)
{
    SOCKET Socket = BoundSocket();
    OVERLAPPED Overlapped = { 0 };
    SOCKADDR_IN Name;
    INT Error = 0, Length = sizeof(Name);

    Refuse(IOCTL_AFD_SUPER_CONNECT, STATUS_NETWORK_UNREACHABLE, 1);
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSAENETUNREACH);
    HOST_CHECK(!SharedOf(Socket)->ContextUpdatePending);
    HOST_CHECK(Extended(Socket, sizeof(SOCKADDR_IN), &Overlapped) == FALSE && Sim.LastError == WSA_IO_PENDING);
    Sim.Connected = TRUE;
    HOST_CHECK(WSPGetPeerName(Socket, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAENOTCONN);
    Error = 0;
    HOST_CHECK(WSPShutdown(Socket, SD_SEND, &Error) == SOCKET_ERROR && Error == WSAENOTCONN && !Find(IOCTL_AFD_DISCONNECT));
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0, &Error) == 0);
    HOST_CHECK(!((PSOCK_SHARED_INFO)Sim.Context)->ContextUpdatePending);
    HOST_CHECK(WSPGetPeerName(Socket, (SOCKADDR *)&Name, &Length, &Error) == 0);
    HOST_CHECK(WSPShutdown(Socket, SD_SEND, &Error) == 0 && Find(IOCTL_AFD_DISCONNECT));
    Close(Socket);
    NothingLeft();
}

int main(void)
{
    RUN(Blocking);
    RUN(Refused);
    RUN(BadAddresses);
    RUN(NullAddress);
    RUN(LongAddresses);
    RUN(WithoutResources);
    RUN(NonBlockingSucceeds);
    RUN(NonBlockingRefused);
    RUN(NonBlockingAtOnce);
    RUN(ClosedBeforeTheEnd);
    RUN(Datagram);
    RUN(ConnectData);
    RUN(ConnectDataNonBlocking);
    RUN(ConnectDataMissing);
    RUN(ConnectEx);
    RUN(ConnectExErrors);
    RUN(ConnectExBadAddress);
    RUN(UpdateContext);
    RUN(BeforeTheUpdate);
    return HOST_CHECK_DONE();
}
