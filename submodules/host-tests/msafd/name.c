/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Binding, listening, shutting down and asking for the names of a socket
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/msafd/provider.h"


static INT Bind4(SOCKET Socket, ULONG Address, USHORT Port, INT Length, PINT Error)
{
    union { SOCKADDR_IN Name; SOCKADDR_STORAGE Room; } Name;

    memset(&Name, 0, sizeof(Name));
    Name.Name = Address4(Address, Port);
    return WSPBind(Socket, (SOCKADDR *)&Name, Length, Error);
}

static VOID Bind(VOID)
{
    SOCKET Socket = NewSocket();
    PAFD_BIND_DATA Data;
    INT Error = 77;

    Sim.Pend = TRUE;
    HOST_CHECK(Bind4(Socket, 0x0100007F, 0x5000, sizeof(SOCKADDR_IN), &Error) == 0 && Error == NO_ERROR);
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 1);
    Data = (PAFD_BIND_DATA)Find(IOCTL_AFD_BIND)->Input;
    HOST_CHECK(Data->ShareType == AFD_SHARE_UNIQUE && Data->Address.TAAddressCount == 1);
    HOST_CHECK(Data->Address.Address[0].AddressLength == 14 && Data->Address.Address[0].AddressType == AF_INET);
    HOST_CHECK(!memcmp(Data->Address.Address[0].Address, "\x00\x50\x7f\x00\x00\x01", 6));
    HOST_CHECK(SharedOf(Socket)->State == SocketBound && Notes(WSH_NOTIFY_BIND) == 1);
    HOST_CHECK(((PSOCK_SHARED_INFO)Sim.Context)->State == SocketBound);
    HOST_CHECK(GetSocketStructure(Socket)->TdiAddressHandle != NULL);
    HOST_CHECK(Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    Close(Socket);
    NothingLeft();
}

static VOID BindErrors(VOID)
{
    SOCKET Socket = NewSocket();
    SOCKADDR_IN Name = Address4(0, 0);
    INT Error = 0;

    HOST_CHECK(Bind4(0x4444, 0, 0, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    HOST_CHECK(WSPBind(Socket, NULL, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Error = 0;
    HOST_CHECK(Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN) - 1, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Name.sin_family = AF_INET6;
    HOST_CHECK(WSPBind(Socket, (SOCKADDR *)&Name, sizeof(Name), &Error) == SOCKET_ERROR && Error == WSAEAFNOSUPPORT);
    HOST_CHECK(Bind4(Socket, INADDR_BROADCAST, 0, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAEADDRNOTAVAIL);
    Error = 0;
    Sim.HelperResult = WSAEINVAL;
    HOST_CHECK(Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    Sim.HelperResult = 0;
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 0 && SharedOf(Socket)->State == SocketOpen);
}

static VOID BindBadPointer(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0;

    volatile NTSTATUS Seen = STATUS_SUCCESS;

    _SEH2_TRY
    {
        WSPBind(Socket, (SOCKADDR *)1, sizeof(SOCKADDR_IN), &Error);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Seen = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK_MSG(Seen == STATUS_ACCESS_VIOLATION && Error == 0, "status %#x, error %d", (unsigned)Seen, Error);
    HOST_CHECK(Bind4(Socket, 0, 0x5000, sizeof(SOCKADDR_IN), &Error) == 0);
    Close(Socket);
    NothingLeft();
}

static VOID BindRefused(VOID)
{
    SOCKET Socket = NewSocket();
    INT Error = 0;

    Refuse(IOCTL_AFD_BIND, STATUS_ADDRESS_ALREADY_EXISTS, 1);
    HOST_CHECK(Bind4(Socket, 0, 0x5000, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAEADDRINUSE);
    HOST_CHECK(SharedOf(Socket)->State == SocketOpen);
    HOST_CHECK(Bind4(Socket, 0, 0x5000, sizeof(SOCKADDR_IN), &Error) == 0);
    Close(Socket);

    Socket = NewSocket();
    Sim.NoteResult = WSAEACCES;
    HOST_CHECK(Bind4(Socket, 0, 0x5000, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAEACCES);
    HOST_CHECK(SharedOf(Socket)->State == SocketOpen);
    Sim.NoteResult = 0;
    Close(Socket);
    NothingLeft();
}

static VOID BindLongAddress(VOID)
{
    SOCKET Socket = NewSocket();
    PAFD_BIND_DATA Data;
    INT Error = 0;

    HOST_CHECK(Bind4(Socket, 0x0100007F, 0x5000, sizeof(SOCKADDR_STORAGE), &Error) == 0);
    Data = (PAFD_BIND_DATA)Find(IOCTL_AFD_BIND)->Input;
    HOST_CHECK_MSG(Data->Address.Address[0].AddressLength == 14, "%u bytes", Data->Address.Address[0].AddressLength);
}

static VOID BindWithoutResources(VOID)
{
    SOCKET Socket = NewSocket();
    ULONG Left;
    INT Error, Result;

    RunOutOfEvents();
    Error = 0;
    HOST_CHECK(Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN), &Error) == SOCKET_ERROR && Error == WSAENOBUFS);
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 0 && SharedOf(Socket)->State == SocketOpen);
    Sim.FailEvents = FALSE;
    for (Left = 1; Left < 6; Left++)
    {
        Error = 0;
        Sim.AllocationsLeft = Left;
        Result = Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN), &Error);
        Sim.AllocationsLeft = 0;
        if (!Result)
            break;
        HOST_CHECK(Error == WSAENOBUFS);
    }
    HOST_CHECK(!Result);
    Close(Socket);
    NothingLeft();
}

static ULONG ShareTypeOf(INT Option, USHORT Port)
{
    SOCKET Socket = NewSocket();
    BOOL Yes = TRUE;
    INT Error = 0;
    ULONG Type;

    if (Option)
        HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, Option, (const char *)&Yes, sizeof(Yes), &Error) == 0);
    HOST_CHECK(Bind4(Socket, 0, Port, sizeof(SOCKADDR_IN), &Error) == 0);
    Type = ((PAFD_BIND_DATA)Find(IOCTL_AFD_BIND)->Input)->ShareType;
    Close(Socket);
    return Type;
}

static VOID ShareTypes(VOID)
{
    HOST_CHECK(ShareTypeOf(0, 0x5000) == AFD_SHARE_UNIQUE);
    HOST_CHECK(ShareTypeOf(0, 0) == AFD_SHARE_WILDCARD);
    HOST_CHECK(ShareTypeOf(SO_REUSEADDR, 0x5000) == AFD_SHARE_REUSE);
    HOST_CHECK(ShareTypeOf(SO_REUSEADDR, 0) == AFD_SHARE_REUSE);
    HOST_CHECK(ShareTypeOf(SO_EXCLUSIVEADDRUSE, 0x5000) == AFD_SHARE_EXCLUSIVE);
}

static VOID DualStackBind(VOID)
{
    static const IN6_ADDR Mapped = { { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 127, 0, 0, 1 } } };
    SOCKADDR_IN6 Name = { AF_INET6, 0x5000 };
    SOCKET Socket;
    PAFD_BIND_DATA Data;
    PTA_ADDRESS Second;
    ULONG Round;
    INT Error = 0;

    for (Round = 0; Round < 4; Round++)
    {
        Sim.V6Only = Round == 1;
        memset(&Name.sin6_addr, 0, sizeof(Name.sin6_addr));
        if (Round == 2)
            Name.sin6_addr = Mapped;
        if (Round == 3)
            Name.sin6_addr.s6_addr[15] = 1;
        Socket = NewSocketOf(AF_INET6, SOCK_STREAM, IPPROTO_TCP, WSA_FLAG_OVERLAPPED);
        HOST_CHECK(WSPBind(Socket, (SOCKADDR *)&Name, sizeof(Name), &Error) == 0);
        Data = (PAFD_BIND_DATA)Find(IOCTL_AFD_BIND)->Input;
        HOST_CHECK(Data->Address.TAAddressCount == (Round & 1 ? 1 : 2));
        HOST_CHECK(Data->Address.Address[0].AddressLength == 26 && Data->Address.Address[0].AddressType == AF_INET6);
        if (!(Round & 1))
        {
            Second = (PTA_ADDRESS)(Data->Address.Address[0].Address + 26);
            HOST_CHECK(Second->AddressLength == 14 && Second->AddressType == AF_INET);
            HOST_CHECK(!memcmp(Second->Address, "\x00\x50\0\0\0\0\0\0\0\0\0\0\0\0", 14));
            HOST_CHECK((PUCHAR)(Second->Address + 14) <= Find(IOCTL_AFD_BIND)->Input + Find(IOCTL_AFD_BIND)->InputLength);
        }
        Close(Socket);
    }
    NothingLeft();
}

static VOID RandomPort(VOID)
{
    BOOLEAN Yes = TRUE;
    SOCKET Socket;
    ULONG i, Port;
    INT Error = 0;

    Socket = NewSocket();
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, (const char *)&Yes, sizeof(Yes), &Error) == 0);
    Refuse(IOCTL_AFD_BIND, STATUS_SHARING_VIOLATION, 3);
    HOST_CHECK(Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN), &Error) == 0);
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 4);
    for (i = 0; i < Sim.CallCount; i++)
    {
        if (Sim.Calls[i].Code != IOCTL_AFD_BIND)
            continue;
        Port = ((PAFD_BIND_DATA)Sim.Calls[i].Input)->Address.Address[0].Address[0] * 256u
             + ((PAFD_BIND_DATA)Sim.Calls[i].Input)->Address.Address[0].Address[1];
        HOST_CHECK_MSG(Port >= 49152, "port %u", Port);
    }
    Close(Socket);

    Socket = NewSocket();
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, (const char *)&Yes, sizeof(Yes), &Error) == 0);
    Refuse(IOCTL_AFD_BIND, STATUS_ADDRESS_ALREADY_EXISTS, 16);
    HOST_CHECK(Bind4(Socket, 0, 0, sizeof(SOCKADDR_IN), &Error) == 0);
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 17);
    HOST_CHECK(!memcmp(((PAFD_BIND_DATA)Find(IOCTL_AFD_BIND)->Input)->Address.Address[0].Address, "\0\0", 2));
    Close(Socket);

    Socket = NewSocket();
    HOST_CHECK(WSPSetSockOpt(Socket, SOL_SOCKET, SO_RANDOMIZE_PORT, (const char *)&Yes, sizeof(Yes), &Error) == 0);
    HOST_CHECK(Bind4(Socket, 0, 0x5000, sizeof(SOCKADDR_IN), &Error) == 0);
    HOST_CHECK(Count(IOCTL_AFD_BIND) == 1);
    HOST_CHECK(!memcmp(((PAFD_BIND_DATA)Find(IOCTL_AFD_BIND)->Input)->Address.Address[0].Address, "\0\x50", 2));
    Close(Socket);
    NothingLeft();
}

static VOID Listen(VOID)
{
    SOCKET Socket = BoundSocket();
    PAFD_LISTEN_DATA Data;
    INT Error = 77;

    Sim.Pend = TRUE;
    HOST_CHECK(WSPListen(Socket, 9, &Error) == 0 && Error == NO_ERROR);
    Data = (PAFD_LISTEN_DATA)Find(IOCTL_AFD_START_LISTEN)->Input;
    HOST_CHECK(Data->Backlog == 9 && !Data->UseSAN);
    HOST_CHECK(SharedOf(Socket)->Listening && Notes(WSH_NOTIFY_LISTEN) == 1);
    HOST_CHECK(((PSOCK_SHARED_INFO)Sim.Context)->Listening);
    Error = 77;
    HOST_CHECK(WSPListen(Socket, 9, &Error) == 0 && Count(IOCTL_AFD_START_LISTEN) == 1);
    HOST_CHECK_MSG(Error == NO_ERROR, "error %d", Error);
    Close(Socket);
    NothingLeft();
}

static VOID ListenErrors(VOID)
{
    SOCKET Socket;
    INT Error = 0;

    HOST_CHECK(WSPListen(0x4444, 5, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    Socket = NewSocket();
    Refuse(IOCTL_AFD_START_LISTEN, STATUS_INVALID_PARAMETER, 1);
    HOST_CHECK(WSPListen(Socket, 5, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    Close(Socket);
    Socket = ConnectedSocket();
    Refuse(IOCTL_AFD_START_LISTEN, STATUS_INVALID_PARAMETER, 1);
    HOST_CHECK(WSPListen(Socket, 5, &Error) == SOCKET_ERROR);
    HOST_CHECK_MSG(Error == WSAEISCONN, "connected: error %d", Error);
    Close(Socket);
    Socket = NewSocketOf(AF_INET, SOCK_DGRAM, IPPROTO_UDP, WSA_FLAG_OVERLAPPED);
    HOST_CHECK(Bind4(Socket, 0, 0x5000, sizeof(SOCKADDR_IN), &Error) == 0);
    Refuse(IOCTL_AFD_START_LISTEN, STATUS_INVALID_PARAMETER, 1);
    HOST_CHECK(WSPListen(Socket, 5, &Error) == SOCKET_ERROR);
    HOST_CHECK_MSG(Error == WSAEOPNOTSUPP, "datagram: error %d", Error);
    Close(Socket);
    Socket = BoundSocket();
    Refuse(IOCTL_AFD_START_LISTEN, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(WSPListen(Socket, 5, &Error) == SOCKET_ERROR && Error == WSAENOBUFS && !SharedOf(Socket)->Listening);
    Sim.NoteResult = WSAEACCES;
    HOST_CHECK(WSPListen(Socket, 5, &Error) == SOCKET_ERROR && Error == WSAEACCES);
    HOST_CHECK(!SharedOf(Socket)->Listening);
    Sim.NoteResult = 0;
    Close(Socket);
    NothingLeft();

    Socket = BoundSocket();
    RunOutOfEvents();
    Error = 0;
    HOST_CHECK(WSPListen(Socket, 5, &Error) == SOCKET_ERROR && Error == WSAENOBUFS);
}

static VOID Shutdown(VOID)
{
    static const INT How[] = { SD_RECEIVE, SD_SEND, SD_BOTH };
    static const ULONG Types[] = { AFD_DISCONNECT_RECV, AFD_DISCONNECT_SEND, AFD_DISCONNECT_RECV | AFD_DISCONNECT_SEND };
    PAFD_DISCONNECT_INFO Info;
    SOCKET Socket;
    ULONG i;
    INT Error = 0;

    HOST_CHECK(WSPShutdown(0x4444, SD_SEND, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    for (i = 0; i < ARRAYSIZE(How); i++)
    {
        Socket = ConnectedSocket();
        Sim.Pend = TRUE;
        Error = 77;
        HOST_CHECK(WSPShutdown(Socket, How[i], &Error) == 0 && Error == NO_ERROR);
        Info = (PAFD_DISCONNECT_INFO)Find(IOCTL_AFD_DISCONNECT)->Input;
        HOST_CHECK(Info->DisconnectType == Types[i]);
        HOST_CHECK(Info->Timeout.QuadPart == (How[i] == SD_SEND ? 0 : -1000000LL));
        HOST_CHECK(SharedOf(Socket)->SendShutdown == (How[i] != SD_RECEIVE));
        HOST_CHECK(SharedOf(Socket)->ReceiveShutdown == (How[i] != SD_SEND));
        Sim.Pend = FALSE;
        Forget();
        Close(Socket);
        HOST_CHECK(Count(IOCTL_AFD_DISCONNECT) == (How[i] == SD_RECEIVE ? 1u : 0u));
    }
    NothingLeft();
}

static VOID ShutdownErrors(VOID)
{
    SOCKET Socket = ConnectedSocket();
    INT Error = 0;

    HOST_CHECK(WSPShutdown(Socket, 3, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    HOST_CHECK(WSPShutdown(Socket, -1, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    HOST_CHECK(!Find(IOCTL_AFD_DISCONNECT));
    Refuse(IOCTL_AFD_DISCONNECT, STATUS_CONNECTION_RESET, 1);
    HOST_CHECK(WSPShutdown(Socket, SD_SEND, &Error) == SOCKET_ERROR && Error == WSAECONNRESET);
    Close(Socket);

    Socket = BoundSocket();
    Refuse(IOCTL_AFD_DISCONNECT, STATUS_INVALID_CONNECTION, 2);
    HOST_CHECK(WSPShutdown(Socket, SD_SEND, &Error) == SOCKET_ERROR && Error == WSAENOTCONN);
    HOST_CHECK(WSPShutdown(Socket, 3, &Error) == SOCKET_ERROR);
    HOST_CHECK_MSG(Error == WSAENOTCONN, "error %d", Error);
    /* A nonblocking connect that has just ended: the driver knows first */
    Refuse(0, 0, 0);
    Sim.Connected = TRUE;
    HOST_CHECK(WSPShutdown(Socket, SD_SEND, &Error) == 0);
    Close(Socket);
    NothingLeft();

    Socket = ConnectedSocket();
    RunOutOfEvents();
    Error = 0;
    HOST_CHECK(WSPShutdown(Socket, SD_SEND, &Error) == SOCKET_ERROR && Error == WSAENOBUFS);
}

typedef INT (WSPAPI *NAME_CALL)(SOCKET, LPSOCKADDR, LPINT, LPINT);

static VOID Names(NAME_CALL Call, ULONG Code)
{
    SOCKET Socket = ConnectedSocket();
    SOCKADDR_IN Name;
    ULONG Left;
    INT Length, Error = 0, Result;

    HOST_CHECK(Call(0x4444, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    Sim.Pend = TRUE;
    Length = sizeof(Name);
    HOST_CHECK(Call(Socket, (SOCKADDR *)&Name, &Length, &Error) == 0);
    HOST_CHECK(Length == sizeof(Name) && Name.sin_family == AF_INET && Name.sin_port == 0x3412 && Name.sin_addr.s_addr == 0x0100007F);
    Sim.Pend = FALSE;
    memset(&Name, 0x11, sizeof(Name));
    Length = sizeof(Name) - 1;
    HOST_CHECK(Call(Socket, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    HOST_CHECK(Name.sin_family == 0x1111 && Length == sizeof(Name) - 1);
    Error = 0;
    Length = sizeof(Name);
    HOST_CHECK(Call(Socket, NULL, &Length, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Error = 0;
    HOST_CHECK(Call(Socket, (SOCKADDR *)&Name, NULL, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Refuse(Code, STATUS_INSUFFICIENT_RESOURCES, 1);
    HOST_CHECK(Call(Socket, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAENOBUFS);
    for (Left = 1; Left < 6; Left++)
    {
        Error = 0;
        Sim.AllocationsLeft = Left;
        Result = Call(Socket, (SOCKADDR *)&Name, &Length, &Error);
        Sim.AllocationsLeft = 0;
        if (!Result)
            break;
        HOST_CHECK(Error == WSAENOBUFS);
    }
    HOST_CHECK(!Result);
    Close(Socket);
    NothingLeft();

    Socket = ConnectedSocket();
    RunOutOfEvents();
    Error = 0;
    HOST_CHECK(Call(Socket, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAENOBUFS);
}
static VOID SockName(VOID) { Names(WSPGetSockName, IOCTL_AFD_GET_SOCK_NAME); }
static VOID PeerName(VOID) { Names(WSPGetPeerName, IOCTL_AFD_GET_PEER_NAME); }

static VOID BadNamePointers(NAME_CALL Call)
{
    SOCKET Socket = ConnectedSocket();
    INT Length = sizeof(SOCKADDR_IN), Error = 0;

    HOST_CHECK(Call(Socket, (SOCKADDR *)1, &Length, &Error) == SOCKET_ERROR && Error == WSAEFAULT);
    Close(Socket);
    NothingLeft();
}
static VOID BadSockNamePointer(VOID) { BadNamePointers(WSPGetSockName); }
static VOID BadPeerNamePointer(VOID) { BadNamePointers(WSPGetPeerName); }

static VOID NamesWithoutState(VOID)
{
    SOCKET Socket = NewSocket();
    SOCKADDR_IN Name;
    INT Length = sizeof(Name), Error = 0;

    HOST_CHECK(WSPGetSockName(Socket, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    HOST_CHECK(WSPGetPeerName(Socket, (SOCKADDR *)&Name, &Length, &Error) == SOCKET_ERROR && Error == WSAENOTCONN);
    Sim.Connected = TRUE;
    HOST_CHECK(WSPGetPeerName(Socket, (SOCKADDR *)&Name, &Length, &Error) == 0 && Name.sin_port == 0x3412);
    Close(Socket);
}

static VOID UnixNames(VOID)
{
    union { SOCKADDR Name; UCHAR Bytes[128]; } Name;
    SOCKET Socket = NewSocketOf(AF_UNIX, SOCK_STREAM, 0, WSA_FLAG_OVERLAPPED);
    UCHAR Path[108] = "c:\\s";
    INT Length = 110, Error = 0;

    memset(&Name, 0, sizeof(Name));
    Name.Name.sa_family = AF_UNIX;
    memcpy(Name.Name.sa_data, Path, 5);
    HOST_CHECK(WSPBind(Socket, &Name.Name, 110, &Error) == 0);
    SetAddress(AF_UNIX, Path, 108);
    HOST_CHECK(WSPGetSockName(Socket, &Name.Name, &Length, &Error) == 0);
    HOST_CHECK_MSG(Length == 7 && !strcmp((char *)Name.Bytes + 2, "c:\\s"), "%d bytes", Length);
    memset(Path, 0, sizeof(Path));
    SetAddress(AF_UNIX, Path, 108);
    Length = 110;
    HOST_CHECK(WSPGetSockName(Socket, &Name.Name, &Length, &Error) == 0 && Length == 110);
    Close(Socket);
    NothingLeft();
}

int main(void)
{
    RUN(Bind);
    RUN(BindErrors);
    RUN(BindBadPointer);
    RUN(BindRefused);
    RUN(BindLongAddress);
    RUN(BindWithoutResources);
    RUN(ShareTypes);
    RUN(DualStackBind);
    RUN(RandomPort);
    RUN(Listen);
    RUN(ListenErrors);
    RUN(Shutdown);
    RUN(ShutdownErrors);
    RUN(SockName);
    RUN(PeerName);
    RUN(BadSockNamePointer);
    RUN(BadPeerNamePointer);
    RUN(NamesWithoutState);
    RUN(UnixNames);
    return HOST_CHECK_DONE();
}
