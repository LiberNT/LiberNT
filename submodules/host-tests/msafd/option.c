/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket options: which a socket has, how long their values are, and what a refusal leaves behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"

static INT Get(SOCKET Socket, INT Level, INT Name, PVOID Value, PINT Length)
{
    INT Error = NO_ERROR, Result = WSPGetSockOpt(Socket, Level, Name, Value, Length, &Error);

    HOST_CHECK(Result == (Error ? SOCKET_ERROR : 0));
    return Error;
}
static INT Set(SOCKET Socket, INT Level, INT Name, const VOID *Value, INT Length)
{
    INT Error = NO_ERROR, Result = WSPSetSockOpt(Socket, Level, Name, Value, Length, &Error);

    HOST_CHECK(Result == (Error ? SOCKET_ERROR : 0));
    return Error;
}
static INT SetValue(SOCKET Socket, INT Name, DWORD Value) { return Set(Socket, SOL_SOCKET, Name, &Value, sizeof(Value)); }
static DWORD Value(SOCKET Socket, INT Name)
{
    DWORD Result = 0xDEADBEEF;
    INT Length = sizeof(Result);

    HOST_CHECK(Get(Socket, SOL_SOCKET, Name, &Result, &Length) == NO_ERROR && Length == sizeof(Result));
    return Result;
}
static SOCKET Datagram(VOID) { return NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED); }

static VOID Handles(VOID)
{
    DWORD Data = 1;
    INT Length = sizeof(Data);

    HOST_CHECK(Get(0x7770, SOL_SOCKET, SO_TYPE, &Data, &Length) == WSAENOTSOCK);
    HOST_CHECK(Get(0x7770, SOL_SOCKET, SO_TYPE, NULL, NULL) == WSAENOTSOCK);
    HOST_CHECK(Set(0x7770, SOL_SOCKET, SO_SNDTIMEO, &Data, sizeof(Data)) == WSAENOTSOCK);
    HOST_CHECK(Set(0x7770, SOL_SOCKET, SO_SNDTIMEO, NULL, 0) == WSAENOTSOCK);
}

static VOID Pointers(VOID)
{
    SOCKET Socket = NewSocket();
    DWORD Data = 1;
    INT Length = sizeof(Data);

    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_TYPE, NULL, &Length) == WSAEFAULT);
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_TYPE, &Data, NULL) == WSAEFAULT);
    Length = 0;
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_REUSEADDR, &Data, &Length) == WSAEFAULT);
    HOST_CHECK(Set(Socket, SOL_SOCKET, SO_LINGER, NULL, sizeof(LINGER)) == WSAEFAULT);
    HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, SO_DONTLINGER, NULL, sizeof(BOOL)) == WSAEFAULT, "no value");
    HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, SO_SNDTIMEO, NULL, 0) == WSAEFAULT, "no value of no length");
    HOST_CHECK_MSG(Set(Socket, IPPROTO_IP, 4, NULL, 0) == WSAEFAULT, "no value for another level");
    Close(Socket);
    NothingLeft();
}
static VOID BadGetValue(VOID)
{
    SOCKET Socket = NewSocket();
    INT Length = 4;

    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_TYPE, (PVOID)0x10, &Length) == WSAEFAULT);
    HOST_CHECK(Get(Socket, IPPROTO_IP, 4, (PVOID)0x10, &Length) == WSAEFAULT && Length == 4);
    Close(Socket);
    NothingLeft();
}
static VOID BadGetLength(VOID)
{
    SOCKET Socket = NewSocket();
    DWORD Data;

    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_TYPE, &Data, (PINT)0x10) == WSAEFAULT);
    Close(Socket);
    NothingLeft();
}
static VOID BadSetValue(VOID)
{
    SOCKET Socket = NewSocket();

    HOST_CHECK(Set(Socket, SOL_SOCKET, SO_SNDTIMEO, (PVOID)0x10, 4) == WSAEFAULT);
    HOST_CHECK(Set(Socket, SOL_SOCKET, SO_DONTROUTE, (PVOID)0x10, 4) == WSAEFAULT);
    HOST_CHECK(Set(Socket, IPPROTO_IP, 4, (PVOID)0x10, 4) == WSAEFAULT);
    Close(Socket);
    NothingLeft();
}

/* A flag is one byte for a short buffer and four for a long one */
static VOID FlagLengths(VOID)
{
    static const INT Names[] = { SO_REUSEADDR, SO_OOBINLINE, SO_DONTLINGER, SO_DEBUG, SO_ACCEPTCONN, SO_EXCLUSIVEADDRUSE, SO_CONDITIONAL_ACCEPT };
    SOCKET Socket = NewSocket();
    UCHAR Data[8];
    INT Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        for (Length = 1; Length < 4; Length++)
        {
            INT Returned = Length;

            memset(Data, 0xCC, sizeof(Data));
            HOST_CHECK_MSG(Get(Socket, SOL_SOCKET, Names[i], Data, &Returned) == NO_ERROR, "option %#x in %d bytes", Names[i], Length);
            HOST_CHECK_MSG(Returned == 1 && Data[0] == (Names[i] == SO_DONTLINGER) && Data[Length] == 0xCC, "option %#x: %d of %d bytes",
                           Names[i], Returned, Length);
        }
        Length = 8;
        memset(Data, 0xCC, sizeof(Data));
        HOST_CHECK(Get(Socket, SOL_SOCKET, Names[i], Data, &Length) == NO_ERROR);
        HOST_CHECK(Length == 4 && *(PDWORD)Data == (Names[i] == SO_DONTLINGER));
    }
    Close(Socket);
    NothingLeft();
}

static VOID FlagValues(VOID)
{
    static const INT Names[] = { SO_REUSEADDR, SO_EXCLUSIVEADDRUSE, SO_OOBINLINE, SO_DONTLINGER, SO_DEBUG, SO_CONDITIONAL_ACCEPT };
    SOCKET Socket;
    UCHAR Byte;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Socket = NewSocket();
        HOST_CHECK(SetValue(Socket, Names[i], 1) == NO_ERROR);
        HOST_CHECK_MSG(Value(Socket, Names[i]) == 1, "option %#x is not set", Names[i]);
        HOST_CHECK(SetValue(Socket, Names[i], 0) == NO_ERROR && Value(Socket, Names[i]) == 0);
        HOST_CHECK(SetValue(Socket, Names[i], 0x100) == NO_ERROR);
        HOST_CHECK_MSG(Value(Socket, Names[i]) == 1, "option %#x is not set by 0x100", Names[i]);
        Byte = 0;
        HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, Names[i], &Byte, 1) == NO_ERROR, "option %#x from one byte", Names[i]);
        HOST_CHECK_MSG(Value(Socket, Names[i]) == 0, "option %#x is not cleared by one byte", Names[i]);
        Close(Socket);
    }
    NothingLeft();
}

static VOID Sharing(VOID)
{
    SOCKET Socket = NewSocket();

    HOST_CHECK(SetValue(Socket, SO_REUSEADDR, 1) == NO_ERROR);
    HOST_CHECK(SetValue(Socket, SO_EXCLUSIVEADDRUSE, 1) == WSAEINVAL && SetValue(Socket, SO_EXCLUSIVEADDRUSE, 0) == NO_ERROR);
    HOST_CHECK(SetValue(Socket, SO_REUSEADDR, 0) == NO_ERROR && SetValue(Socket, SO_EXCLUSIVEADDRUSE, 1) == NO_ERROR);
    HOST_CHECK(SetValue(Socket, SO_REUSEADDR, 1) == WSAEINVAL && Value(Socket, SO_REUSEADDR) == 0);
    Close(Socket);
    NothingLeft();
}

/* Options that belong to connections and those that belong to datagrams */
static VOID WrongKind(VOID)
{
    static const INT Stream[] = { SO_LINGER, SO_DONTLINGER, SO_ACCEPTCONN, SO_KEEPALIVE };
    SOCKET Socket = Datagram();
    DWORD Data;
    INT Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Stream); i++)
    {
        Length = sizeof(Data);
        HOST_CHECK_MSG(Get(Socket, SOL_SOCKET, Stream[i], &Data, &Length) == WSAENOPROTOOPT, "get %#x", Stream[i]);
        HOST_CHECK_MSG(SetValue(Socket, Stream[i], 0) == WSAENOPROTOOPT, "set %#x", Stream[i]);
    }
    HOST_CHECK(SetValue(Socket, SO_BROADCAST, 1) == NO_ERROR && Value(Socket, SO_BROADCAST) == 1);
    Close(Socket);
    Socket = NewSocket();
    Length = sizeof(Data);
    HOST_CHECK_MSG(Get(Socket, SOL_SOCKET, SO_BROADCAST, &Data, &Length) == WSAENOPROTOOPT, "get the broadcast flag of a stream");
    HOST_CHECK_MSG(SetValue(Socket, SO_BROADCAST, 1) == WSAENOPROTOOPT, "set the broadcast flag of a stream");
    Close(Socket);
    NothingLeft();
}

static VOID Numbers(VOID)
{
    static const INT Names[] = { SO_TYPE, SO_RCVBUF, SO_SNDBUF, SO_SNDTIMEO, SO_RCVTIMEO, SO_ERROR, SO_CONNECT_TIME, SO_LINGER };
    SOCKET Socket = NewSocket();
    DWORD Data[2] = { 0, 0xCCCCCCCC };
    INT Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Length = 3;
        HOST_CHECK(Get(Socket, SOL_SOCKET, Names[i], Data, &Length) == WSAEFAULT);
        Length = 8;
        HOST_CHECK(Get(Socket, SOL_SOCKET, Names[i], Data, &Length) == NO_ERROR && Length == 4 && Data[1] == 0xCCCCCCCC);
        if (Names[i] != SO_TYPE && Names[i] != SO_CONNECT_TIME)
            HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, Names[i], Data, 3) == WSAEFAULT, "set %#x from three bytes", Names[i]);
    }
    HOST_CHECK(Value(Socket, SO_TYPE) == SOCK_STREAM && Value(Socket, SO_CONNECT_TIME) == MAXDWORD);
    HOST_CHECK(Value(Socket, SO_SNDBUF) == 0x10000 && Value(Socket, SO_RCVBUF) == 0x10000);
    HOST_CHECK(SetValue(Socket, SO_SNDTIMEO, 700) == NO_ERROR && Value(Socket, SO_SNDTIMEO) == 700);
    HOST_CHECK(SetValue(Socket, SO_RCVTIMEO, 800) == NO_ERROR && Value(Socket, SO_RCVTIMEO) == 800);
    HOST_CHECK(SetValue(Socket, SO_ERROR, 1234) == NO_ERROR && Value(Socket, SO_ERROR) == 1234);
    HOST_CHECK(SetValue(Socket, SO_LINGER, 0x00070001) == NO_ERROR && Value(Socket, SO_LINGER) == 0x00070001);
    HOST_CHECK(Value(Socket, SO_DONTLINGER) == 0);
    Close(Socket);
    NothingLeft();
}

static VOID Buffers(VOID)
{
    SOCKET Socket = NewSocket();
    PAFD_INFO Info;

    HOST_CHECK(SetValue(Socket, SO_RCVBUF, 0x3000) == NO_ERROR && Value(Socket, SO_RCVBUF) == 0x3000);
    Info = Find(IOCTL_AFD_SET_INFO) ? (PAFD_INFO)Find(IOCTL_AFD_SET_INFO)->Input : NULL;
    HOST_CHECK(Info && Info->InformationClass == AFD_INFO_RECEIVE_WINDOW_SIZE && Info->Information.Ulong == 0x3000);
    HOST_CHECK(SetValue(Socket, SO_SNDBUF, 0) == NO_ERROR && Value(Socket, SO_SNDBUF) == 0);
    Info = Find(IOCTL_AFD_SET_INFO) ? (PAFD_INFO)Find(IOCTL_AFD_SET_INFO)->Input : NULL;
    HOST_CHECK(Info && Info->InformationClass == AFD_INFO_SEND_WINDOW_SIZE && Info->Information.Ulong == 0);
    Refuse(IOCTL_AFD_SET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(SetValue(Socket, SO_RCVBUF, 0x4000) == WSAENOBUFS && Value(Socket, SO_RCVBUF) == 0x3000);
    Refuse(IOCTL_AFD_SET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK_MSG(SetValue(Socket, SO_SNDBUF, 0x4000) == WSAENOBUFS && Value(Socket, SO_SNDBUF) == 0, "send buffer %#x",
                   Value(Socket, SO_SNDBUF));
    Refuse(IOCTL_AFD_SET_INFO, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK_MSG(SetValue(Socket, SO_OOBINLINE, 1) == WSAENOBUFS && Value(Socket, SO_OOBINLINE) == 0, "inline %u",
                   Value(Socket, SO_OOBINLINE));
    Close(Socket);
    NothingLeft();
}

/* The call fails with an error code when it cannot get an event */
static VOID WithoutEvent(VOID)
{
    SOCKET Socket = NewSocket();

    RunOutOfEvents();
    HOST_CHECK(SetValue(Socket, SO_RCVBUF, 0x3000) == WSAENOBUFS);
    HOST_CHECK_MSG(SetValue(Socket, SO_SNDBUF, 0x3000) == WSAENOBUFS, "send buffer without an event");
    HOST_CHECK_MSG(SetValue(Socket, SO_OOBINLINE, 1) == WSAENOBUFS, "inline without an event");
    Sim.FailEvents = FALSE;
    HOST_CHECK(Value(Socket, SO_SNDBUF) == 0x10000 && Value(Socket, SO_OOBINLINE) == 0);
    Close(Socket);
    NothingLeft();
}

static VOID ConditionalAccept(VOID)
{
    SOCKET Socket = ListeningSocket();

    HOST_CHECK_MSG(SetValue(Socket, SO_CONDITIONAL_ACCEPT, 1) == WSAEINVAL, "set on a listening socket");
    HOST_CHECK(Value(Socket, SO_ACCEPTCONN) == 1);
    Close(Socket);
    NothingLeft();
}

static VOID UnknownOptions(VOID)
{
    SOCKET Socket = NewSocket();
    DWORD Data = 5;
    INT Length = sizeof(Data);

    HOST_CHECK(Get(Socket, SOL_SOCKET, 0x4321, &Data, &Length) == WSAEINVAL && Length == 0);
    HOST_CHECK(SetValue(Socket, 0x4321, 1) == NO_ERROR);
    Length = sizeof(Data);
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_GROUP_ID, &Data, &Length) == WSAENOPROTOOPT);
    Length = sizeof(Data);
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_GROUP_PRIORITY, &Data, &Length) == WSAENOPROTOOPT);
    Length = sizeof(Data);
    HOST_CHECK_MSG(Get(Socket, 0xFFFE, 1, &Data, &Length) == WSAENOPROTOOPT, "get from the internal level");
    HOST_CHECK_MSG(Set(Socket, 0xFFFE, 1, &Data, 4) == WSAENOPROTOOPT, "set at the internal level");
    Close(Socket);
    NothingLeft();
}

static VOID FromHelper(VOID)
{
    static const INT Names[] = { SO_KEEPALIVE, SO_DONTROUTE, SO_MAX_MSG_SIZE };
    SOCKET Socket = NewSocket();
    DWORD Data;
    INT Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Length = sizeof(Data);
        HOST_CHECK(Get(Socket, SOL_SOCKET, Names[i], &Data, &Length) == NO_ERROR && Data == 0xFFFF0000u + Names[i]);
        if (Names[i] == SO_MAX_MSG_SIZE)
            continue;
        HOST_CHECK(SetValue(Socket, Names[i], 1) == NO_ERROR);
        HOST_CHECK(LastLevel == SOL_SOCKET && LastName == Names[i] && LastLength == 4);
    }
    Length = sizeof(Data);
    HOST_CHECK(Get(Socket, IPPROTO_IP, 4, &Data, &Length) == NO_ERROR && Data == 4);
    HOST_CHECK(Set(Socket, IPPROTO_TCP, TCP_NODELAY, &Data, 4) == NO_ERROR && LastLevel == IPPROTO_TCP && LastName == TCP_NODELAY);
    Sim.HelperResult = WSAENOPROTOOPT;
    Length = sizeof(Data);
    HOST_CHECK(Get(Socket, IPPROTO_IP, 99, &Data, &Length) == WSAENOPROTOOPT && Length == 0);
    HOST_CHECK(Set(Socket, IPPROTO_IP, 99, &Data, 4) == WSAENOPROTOOPT);
    Sim.HelperResult = WSAEFAULT;
    Length = 2;
    HOST_CHECK(Get(Socket, IPPROTO_IP, 4, &Data, &Length) == WSAEFAULT && Length == 2);
    Sim.HelperResult = 0;
    Close(Socket);
    NothingLeft();
}

static VOID ProtocolInfo(VOID)
{
    SOCKET Socket = NewSocket();
    WSAPROTOCOL_INFOW Info;
    INT Length = sizeof(Info) - 1;

    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_PROTOCOL_INFOW, &Info, &Length) == WSAEFAULT);
    Length = sizeof(Info) + 4;
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_PROTOCOL_INFOW, &Info, &Length) == NO_ERROR && Length == sizeof(Info));
    HOST_CHECK(Info.dwCatalogEntryId == 1001 && Info.iAddressFamily == AF_INET);
    Close(Socket);
    NothingLeft();
}

static VOID RandomPort(VOID)
{
    SOCKET Socket = NewSocket();
    BOOLEAN Flag = 7;
    INT Length = sizeof(Flag);

    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, &Flag, &Length) == NO_ERROR && Length == 1 && !Flag);
    Flag = 1;
    HOST_CHECK(Set(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, &Flag, 1) == NO_ERROR);
    Flag = 0;
    HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, &Flag, 0) == WSAEFAULT, "a port option of no length is taken");
    Flag = 7;
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, &Flag, &Length) == NO_ERROR && Flag == 1);
    Close(Socket);
    NothingLeft();
}

static VOID SocketState(VOID)
{
    SOCKET Socket = NewSocket();
    struct { CSADDR_INFO Info; SOCKADDR_IN Names[2]; } State;
    INT Length = sizeof(State);

    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_BSP_STATE, &State, &Length) == NO_ERROR && Length == sizeof(State));
    HOST_CHECK(!State.Info.LocalAddr.lpSockaddr && !State.Info.LocalAddr.iSockaddrLength && !State.Info.RemoteAddr.lpSockaddr);
    HOST_CHECK(State.Info.iSocketType == SOCK_STREAM && State.Info.iProtocol == IPPROTO_TCP);
    Close(Socket);
    Socket = ConnectedSocket();
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_BSP_STATE, &State, &Length) == NO_ERROR);
    HOST_CHECK(State.Info.LocalAddr.lpSockaddr == (SOCKADDR *)&State.Names[0] && State.Info.LocalAddr.iSockaddrLength == sizeof(SOCKADDR_IN));
    HOST_CHECK(State.Info.RemoteAddr.lpSockaddr == (SOCKADDR *)&State.Names[1] && State.Info.RemoteAddr.iSockaddrLength == sizeof(SOCKADDR_IN));
    HOST_CHECK(State.Names[1].sin_family == AF_INET && State.Names[1].sin_port == PEER_PORT);
    Length = sizeof(State) - 1;
    HOST_CHECK(Get(Socket, SOL_SOCKET, SO_BSP_STATE, &State, &Length) == WSAEFAULT);
    Close(Socket);
    NothingLeft();
}

/* SO_UPDATE_ACCEPT_CONTEXT makes a socket that AcceptEx connected a complete one with the properties of the listener */
static VOID AcceptContext(VOID)
{
    SOCKET Listener = ListeningSocket(), Socket = NewSocket(), Bad = 0x7770;
    SOCKADDR_IN Name;
    INT Length = sizeof(Name);

    HOST_CHECK(SetValue(Listener, SO_SNDTIMEO, 300) == NO_ERROR && SetValue(Listener, SO_LINGER, 0x00090001) == NO_ERROR);
    Sim.Connected = TRUE;
    HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, &Listener, 4) == WSAEFAULT, "a short handle");
    HOST_CHECK_MSG(Set(Socket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, &Bad, sizeof(Bad)) == WSAENOTSOCK, "no listener");
    HOST_CHECK(Set(Socket, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, &Listener, sizeof(Listener)) == NO_ERROR);
    HOST_CHECK(SharedOf(Socket)->State == SocketConnected && GetSocketStructure(Socket)->TdiConnectionHandle);
    HOST_CHECK_MSG(Value(Socket, SO_SNDTIMEO) == 300 && Value(Socket, SO_LINGER) == 0x00090001, "timeout %u, linger %#x",
                   Value(Socket, SO_SNDTIMEO), Value(Socket, SO_LINGER));
    HOST_CHECK(WSPGetPeerName(Socket, (SOCKADDR *)&Name, &Length, &Length) == 0);
    HOST_CHECK(GetSocketStructure(Listener)->RefCount == 1);
    Close(Socket);
    Close(Listener);
    NothingLeft();
}

int main(void)
{
    RUN(Handles);
    RUN(Pointers);
    RUN(BadGetValue);
    RUN(BadGetLength);
    RUN(BadSetValue);
    RUN(FlagLengths);
    RUN(FlagValues);
    RUN(Sharing);
    RUN(WrongKind);
    RUN(Numbers);
    RUN(Buffers);
    RUN(WithoutEvent);
    RUN(ConditionalAccept);
    RUN(UnknownOptions);
    RUN(FromHelper);
    RUN(ProtocolInfo);
    RUN(RandomPort);
    RUN(SocketState);
    RUN(AcceptContext);
    return HOST_CHECK_DONE();
}
