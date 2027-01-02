/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Accepting connections: addresses, the condition function, what the new socket takes over, failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

static struct { INT Result; ULONG Calls; SOCKADDR_IN Caller, Callee; ULONG CallerLength, CalleeLength, DataLength; UCHAR Data; } Condition;

static INT CALLBACK ConditionProc(LPWSABUF CallerId, LPWSABUF CallerData, LPQOS Sqos, LPQOS Gqos, LPWSABUF CalleeId, LPWSABUF CalleeData,
                                  GROUP *Group, DWORD_PTR Data)
{
    Condition.Calls++;
    HOST_CHECK(Data == 0x1234 && Group != NULL && CallerId && CalleeId);
    Condition.CallerLength = CallerId->len;
    Condition.CalleeLength = CalleeId->len;
    memcpy(&Condition.Caller, CallerId->buf, sizeof(Condition.Caller));
    memcpy(&Condition.Callee, CalleeId->buf, sizeof(Condition.Callee));
    Condition.DataLength = CallerData ? CallerData->len : 0;
    Condition.Data = CallerData ? CallerData->buf[0] : 0;
    return Condition.Result;
}

static SOCKET Accept(SOCKET Socket, BOOLEAN Conditional, PINT Error)
{
    return WSPAccept(Socket, NULL, NULL, Conditional ? ConditionProc : NULL, 0x1234, Error);
}

static VOID AcceptAddress(VOID)
{
    SOCKET Socket = ListeningSocket(), New;
    SOCKADDR_IN Name;
    INT Length = sizeof(Name), Error = 77;
    PAFD_ACCEPT_DATA Data;

    Sim.Pend = TRUE;
    New = WSPAccept(Socket, (SOCKADDR *)&Name, &Length, NULL, 0, &Error);
    HOST_CHECK(New != INVALID_SOCKET && New != Socket && Error == NO_ERROR);
    HOST_CHECK(Length == sizeof(Name) && Name.sin_family == AF_INET && Name.sin_port == 0x3412 && Name.sin_addr.s_addr == 0x0100007F);
    Data = (PAFD_ACCEPT_DATA)Find(IOCTL_AFD_ACCEPT)->Input;
    HOST_CHECK(Data->ListenHandle == (HANDLE)New && Data->SequenceNumber == 77);
    HOST_CHECK(SharedOf(New)->State == SocketConnected && !SharedOf(New)->Listening);
    HOST_CHECK(SharedOf(New)->ConnectTime == Sim.Now / 1000);
    HOST_CHECK(GetSocketStructure(New)->TdiConnectionHandle != NULL);
    HOST_CHECK(((PSOCK_SHARED_INFO)Sim.Context)->State == SocketConnected);
    Close(New);
    Close(Socket);
    NothingLeft();
}

static VOID AcceptErrors(VOID)
{
    SOCKET Socket;
    SOCKADDR_IN Name;
    INT Length = sizeof(Name) - 1, Error = 0;

    HOST_CHECK(Accept(0x4444, FALSE, &Error) == INVALID_SOCKET && Error == WSAENOTSOCK);
    Socket = BoundSocket();
    HOST_CHECK(Accept(Socket, FALSE, &Error) == INVALID_SOCKET && Error == WSAEINVAL);
    Close(Socket);
    Socket = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    HOST_CHECK(Accept(Socket, FALSE, &Error) == INVALID_SOCKET);
    HOST_CHECK_MSG(Error == WSAEOPNOTSUPP, "datagram: error %d", Error);
    Close(Socket);
    Socket = ListeningSocket();
    HOST_CHECK(WSPAccept(Socket, (SOCKADDR *)&Name, &Length, NULL, 0, &Error) == INVALID_SOCKET && Error == WSAEFAULT);
    HOST_CHECK(!Find(IOCTL_AFD_WAIT_FOR_LISTEN));
    Refuse(IOCTL_AFD_WAIT_FOR_LISTEN, STATUS_CANCELLED, 1);
    HOST_CHECK(Accept(Socket, FALSE, &Error) == INVALID_SOCKET && Error != NO_ERROR);
    Close(Socket);
    NothingLeft();
}

static VOID AcceptNonBlocking(VOID)
{
    SOCKET Socket = ListeningSocket(), New;
    INT Error = 0;

    SharedOf(Socket)->NonBlocking = TRUE;
    Sim.NothingToAccept = TRUE;
    HOST_CHECK(Accept(Socket, FALSE, &Error) == INVALID_SOCKET && Error == WSAEWOULDBLOCK);
    HOST_CHECK(!Find(IOCTL_AFD_WAIT_FOR_LISTEN));
    Sim.NothingToAccept = FALSE;
    New = Accept(Socket, FALSE, &Error);
    HOST_CHECK(New != INVALID_SOCKET && SharedOf(New)->NonBlocking);
    Close(New);
    Close(Socket);
    NothingLeft();
}

static VOID ConditionResults(VOID)
{
    static const struct { INT Result, Error; BOOLEAN Reject; } Cases[] =
        { { CF_REJECT, WSAECONNREFUSED, TRUE }, { CF_DEFER, WSATRY_AGAIN, FALSE } };
    SOCKET Socket = ListeningSocket(), New;
    PAFD_DEFER_ACCEPT_DATA Defer;
    INT Error = 0;
    ULONG i;

    Condition.Result = CF_ACCEPT;
    New = Accept(Socket, TRUE, &Error);
    HOST_CHECK(New != INVALID_SOCKET && Condition.Calls == 1 && !Find(IOCTL_AFD_DEFER_ACCEPT));
    HOST_CHECK(Condition.CallerLength == sizeof(SOCKADDR_IN) && Condition.CalleeLength == sizeof(SOCKADDR_IN));
    HOST_CHECK(Condition.Caller.sin_family == AF_INET && Condition.Caller.sin_port == 0x3412);
    HOST_CHECK_MSG(Condition.Callee.sin_family == AF_INET && Condition.Callee.sin_port == 0x3412, "callee family %u, port %#x",
                   Condition.Callee.sin_family, Condition.Callee.sin_port);
    Close(New);
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        Condition.Result = Cases[i].Result;
        Error = 0;
        HOST_CHECK(Accept(Socket, TRUE, &Error) == INVALID_SOCKET && Error == Cases[i].Error);
        Defer = (PAFD_DEFER_ACCEPT_DATA)Find(IOCTL_AFD_DEFER_ACCEPT)->Input;
        HOST_CHECK(Defer->SequenceNumber == 77 && Defer->RejectConnection == Cases[i].Reject);
    }
    HOST_CHECK(Open(EndpointHandle) == 1);
    Close(Socket);
    NothingLeft();
}

static VOID ConditionUnknownResult(VOID)
{
    SOCKET Socket = ListeningSocket();
    INT Error = 0;

    Condition.Result = 17;
    HOST_CHECK(Accept(Socket, TRUE, &Error) == INVALID_SOCKET);
    HOST_CHECK_MSG(Error == WSAEINVAL, "error %d", Error);
    HOST_CHECK(!Find(IOCTL_AFD_ACCEPT));
    Close(Socket);
    NothingLeft();
}

static VOID ConnectData(VOID)
{
    SOCKET Socket, New;
    INT Error = 0;

    TcpInfo.dwServiceFlags1 = XP1_CONNECT_DATA;
    Socket = ListeningSocket();
    Condition.Result = CF_ACCEPT;
    New = Accept(Socket, TRUE, &Error);
    HOST_CHECK(New != INVALID_SOCKET && Condition.DataLength == 24 && Condition.Data == 'd');
    HOST_CHECK(Count(IOCTL_AFD_GET_PENDING_CONNECT_DATA) == 2);
    Close(New);
    Close(Socket);
    NothingLeft();
}

/* Every step that can fail gives an error and leaves nothing behind */
static VOID AcceptFailures(VOID)
{
    static const ULONG Codes[] = { IOCTL_AFD_WAIT_FOR_LISTEN, IOCTL_AFD_GET_PENDING_CONNECT_DATA, IOCTL_AFD_ACCEPT };
    SOCKET Socket, New;
    INT Error;
    ULONG i, Left;

    TcpInfo.dwServiceFlags1 = XP1_CONNECT_DATA;
    Socket = ListeningSocket();
    Condition.Result = CF_ACCEPT;
    for (i = 0; i < ARRAYSIZE(Codes); i++)
    {
        Refuse(Codes[i], STATUS_INSUFFICIENT_RESOURCES, 1);
        Error = 0;
        HOST_CHECK(Accept(Socket, TRUE, &Error) == INVALID_SOCKET);
        HOST_CHECK_MSG(Error == WSAENOBUFS, "request %#x: error %d", Codes[i], Error);
        HOST_CHECK_MSG(Open(EndpointHandle) == 1 && Sim.Contexts == 1, "request %#x: %u sockets", Codes[i], Open(EndpointHandle));
    }
    Condition.Result = CF_REJECT;
    Refuse(IOCTL_AFD_DEFER_ACCEPT, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(Accept(Socket, TRUE, &Error) == INVALID_SOCKET && Error == WSAENOBUFS);
    Condition.Result = CF_ACCEPT;
    for (Left = 1; Left < 20; Left++)
    {
        Error = 0;
        Sim.AllocationsLeft = Left;
        New = Accept(Socket, TRUE, &Error);
        Sim.AllocationsLeft = 0;
        if (New != INVALID_SOCKET)
            break;
        HOST_CHECK_MSG(Error == WSAENOBUFS, "allocation %u: error %d", Left, Error);
    }
    HOST_CHECK(Left > 2 && Left < 20);
    Close(New);
    Close(Socket);
    NothingLeft();
}

static VOID AcceptWithoutEvent(VOID)
{
    SOCKET Socket = ListeningSocket();
    INT Error = 0;

    RunOutOfEvents();
    HOST_CHECK(Accept(Socket, FALSE, &Error) == INVALID_SOCKET && Error == WSAENOBUFS);
    HOST_CHECK(!Find(IOCTL_AFD_WAIT_FOR_LISTEN));
}

static VOID AcceptNotice(VOID)
{
    SOCKET Socket = ListeningSocket(), New;
    INT Error = 0;
    ULONG i;

    New = Accept(Socket, FALSE, &Error);
    HOST_CHECK(Notes(WSH_NOTIFY_ACCEPT) == 1);
    for (i = 0; i < Sim.NoteCount; i++)
        if (Sim.Notes[i] == WSH_NOTIFY_ACCEPT)
            HOST_CHECK(Sim.NotedHandles[i] == (HANDLE)New);
    Close(New);

    Sim.NoteResult = WSAEACCES;
    HOST_CHECK(Accept(Socket, FALSE, &Error) == INVALID_SOCKET && Error == WSAEACCES);
    Sim.NoteResult = 0;
    HOST_CHECK_MSG(Open(EndpointHandle) == 1, "%u sockets", Open(EndpointHandle));
    Close(Socket);
    NothingLeft();
}

/* The new socket has the properties of the listener */
static VOID Properties(VOID)
{
    static const struct linger Linger = { 1, 9 };
    static const DWORD Send = 300, Receive = 400, Yes = 1, Size = 0x3000;
    SOCKET Socket = NewSocket(), New;
    SOCKADDR_IN Name = Address4(0, 0x5000);
    PSOCK_SHARED_INFO Shared;
    INT Error = 0;

    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_LINGER, (const char *)&Linger, sizeof(Linger), &Error) == 0);
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_SNDTIMEO, (const char *)&Send, sizeof(Send), &Error) == 0);
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_RCVTIMEO, (const char *)&Receive, sizeof(Receive), &Error) == 0);
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_OOBINLINE, (const char *)&Yes, sizeof(Yes), &Error) == 0);
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_RCVBUF, (const char *)&Size, sizeof(Size), &Error) == 0);
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_REUSEADDR, (const char *)&Yes, sizeof(Yes), &Error) == 0);
    HOST_CHECK(WSPBind(Socket, (SOCKADDR *)&Name, sizeof(Name), &Error) == 0 && WSPListen(Socket, 1, &Error) == 0);
    New = Accept(Socket, FALSE, &Error);
    HOST_CHECK(New != INVALID_SOCKET);
    Shared = SharedOf(New);
    HOST_CHECK_MSG(Shared->LingerData.l_onoff == 1 && Shared->LingerData.l_linger == 9, "linger %u %u", Shared->LingerData.l_onoff,
                   Shared->LingerData.l_linger);
    HOST_CHECK_MSG(Shared->SendTimeout == 300 && Shared->RecvTimeout == 400, "timeouts %u %u", Shared->SendTimeout, Shared->RecvTimeout);
    HOST_CHECK(Shared->OobInline && Shared->ReuseAddresses);
    HOST_CHECK_MSG(Shared->SizeOfRecvBuffer == Size, "receive buffer %#x", Shared->SizeOfRecvBuffer);
    Close(New);
    Close(Socket);
    NothingLeft();
}

/* The messages or the event that were chosen for the listener are in force on the new socket */
static VOID Notifications(VOID)
{
    SOCKET Socket = ListeningSocket(), New;
    INT Error = 0;

    StartNotifications();
    SharedOf(Socket)->hWnd = (HWND)0x77;
    SharedOf(Socket)->wMsg = WM_USER;
    SharedOf(Socket)->AsyncEvents = FD_ACCEPT | FD_READ;
    SharedOf(Socket)->AsyncDisabledEvents = FD_ACCEPT;
    New = Accept(Socket, FALSE, &Error);
    HOST_CHECK(!(SharedOf(Socket)->AsyncDisabledEvents & FD_ACCEPT));
    HOST_CHECK_MSG(SharedOf(New)->AsyncEvents == (FD_ACCEPT | FD_READ) && SharedOf(New)->hWnd == (HWND)0x77
                   && SharedOf(New)->wMsg == WM_USER, "events %#x", SharedOf(New)->AsyncEvents);
    SharedOf(Socket)->AsyncEvents = 0;
    RunQueue();
    Close(New);
    GetSocketStructure(Socket)->EventObject = (HANDLE)0x88;
    GetSocketStructure(Socket)->NetworkEvents = FD_ACCEPT | FD_CLOSE;
    New = Accept(Socket, FALSE, &Error);
    HOST_CHECK_MSG(GetSocketStructure(New)->NetworkEvents == (FD_ACCEPT | FD_CLOSE)
                   && GetSocketStructure(New)->EventObject == (HANDLE)0x88, "events %#x", GetSocketStructure(New)->NetworkEvents);
    Close(New);
    Close(Socket);
}

int main(void)
{
    RUN(AcceptAddress);
    RUN(AcceptErrors);
    RUN(AcceptNonBlocking);
    RUN(ConditionResults);
    RUN(ConditionUnknownResult);
    RUN(ConnectData);
    RUN(AcceptFailures);
    RUN(AcceptWithoutEvent);
    RUN(AcceptNotice);
    RUN(Properties);
    RUN(Notifications);
    return HOST_CHECK_DONE();
}
