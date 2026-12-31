/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The options of a socket: their values, their lengths and what the driver has to accept first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include "bindcheck.h"

/* The level that the provider and its helpers use between them */
#define INTERNAL_LEVEL 0xFFFE
#define RECEIVE_BUFFER_LIMIT 0x2000

static BOOLEAN
IsValidOption(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ INT Level,
    _In_ INT Name)
{
    if (Level != SOL_SOCKET)
        return Level != INTERNAL_LEVEL;
    switch (Name)
    {
        case SO_LINGER:
        case SO_DONTLINGER:
        case SO_ACCEPTCONN:
        case SO_KEEPALIVE:
            return !MsafdIsConnectionless(Socket);
        case SO_BROADCAST:
            return MsafdIsConnectionless(Socket);
    }
    return TRUE;
}

static BOOLEAN
GetFlag(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ INT Name,
    _Out_ PDWORD Value)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;

    switch (Name)
    {
        case SO_ACCEPTCONN:
            *Value = Shared->Listening;
            return TRUE;
        case SO_BROADCAST:
            *Value = Shared->Broadcast;
            return TRUE;
        case SO_CONDITIONAL_ACCEPT:
            *Value = Shared->UseDelayedAcceptance;
            return TRUE;
        case SO_DEBUG:
            *Value = Shared->Debug;
            return TRUE;
        case SO_DONTLINGER:
            *Value = !Shared->LingerData.l_onoff;
            return TRUE;
        case SO_EXCLUSIVEADDRUSE:
            *Value = Shared->ExclusiveAddressUse;
            return TRUE;
        case SO_OOBINLINE:
            *Value = Shared->OobInline;
            return TRUE;
        case SO_REUSEADDR:
            *Value = Shared->ReuseAddresses;
            return TRUE;
    }
    return FALSE;
}

/* The answer of the driver is not stored: a connect that starts or ends meanwhile would not replace it */
static DWORD
GetLastSocketError(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    INT Error;

    if (Shared->NonBlockingConnect && Shared->State != SocketConnected && MsafdGetConnectResult(Call, Socket, &Error))
        return Error;
    return Shared->SocketLastError;
}

static BOOLEAN
GetNumber(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ INT Name,
    _Out_ PDWORD Value)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;

    switch (Name)
    {
        case SO_CONNECT_TIME:
            *Value = Shared->State == SocketConnected ? MsafdSecondsSince1970() - Shared->ConnectTime : MAXDWORD;
            return TRUE;
        case SO_ERROR:
            *Value = GetLastSocketError(Call, Socket);
            return TRUE;
        case SO_LINGER:
            RtlCopyMemory(Value, &Shared->LingerData, sizeof(*Value));
            return TRUE;
        case SO_RCVBUF:
            *Value = Shared->SizeOfRecvBuffer;
            return TRUE;
        case SO_RCVTIMEO:
            *Value = Shared->RecvTimeout;
            return TRUE;
        case SO_SNDBUF:
            *Value = Shared->SizeOfSendBuffer;
            return TRUE;
        case SO_SNDTIMEO:
            *Value = Shared->SendTimeout;
            return TRUE;
        case SO_TYPE:
            *Value = Shared->SocketType;
            return TRUE;
    }
    return FALSE;
}

static INT
ReturnValue(
    _Out_ PVOID Buffer,
    _Inout_ PINT Room,
    _In_reads_bytes_(Length) const VOID *Value,
    _In_ INT Length)
{
    INT Error;

    if (*Room < Length)
        return WSAEFAULT;
    Error = MsafdCopy(Buffer, Value, Length);
    if (Error == NO_ERROR)
        *Room = Length;
    return Error;
}

/* The addresses follow the structure that points to them */
static INT
GetState(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Out_ PVOID Buffer,
    _Inout_ PINT Room)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    INT Size = Shared->AddressFamily == AF_INET ? sizeof(SOCKADDR_IN) : sizeof(SOCKADDR_IN6), Length, Error;
    PUCHAR LocalRoom = (PUCHAR)Buffer + sizeof(CSADDR_INFO), PeerRoom = LocalRoom + Size;
    SOCKADDR_STORAGE Local = { 0 }, Peer = { 0 };
    CSADDR_INFO State = { { 0 } };

    if (Shared->AddressFamily != AF_INET && Shared->AddressFamily != AF_INET6)
        return WSAEAFNOSUPPORT;
    if (*Room < (INT)sizeof(State) + 2 * Size)
        return WSAEFAULT;

    State.iSocketType = Shared->SocketType;
    State.iProtocol = Shared->Protocol;
    if (Shared->State != SocketOpen && MsafdQueryName(Call, Socket, FALSE, &Local, &Length) == NO_ERROR)
    {
        State.LocalAddr.lpSockaddr = (LPSOCKADDR)LocalRoom;
        State.LocalAddr.iSockaddrLength = Length;
    }
    if (MsafdDriverConnected(Call, Socket) && MsafdQueryName(Call, Socket, TRUE, &Peer, &Length) == NO_ERROR)
    {
        State.RemoteAddr.lpSockaddr = (LPSOCKADDR)PeerRoom;
        State.RemoteAddr.iSockaddrLength = Length;
    }
    Error = MsafdCopy(Buffer, &State, sizeof(State));
    if (Error == NO_ERROR)
        Error = MsafdCopy(LocalRoom, &Local, Size);
    return Error == NO_ERROR ? MsafdCopy(PeerRoom, &Peer, Size) : Error;
}

static INT
GetFromHelper(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ INT Level,
    _In_ INT Name,
    _Out_ PVOID Buffer,
    _Inout_ PINT Room)
{
    UCHAR Byte;
    INT Error;

    /* The helper writes without a guard */
    if (MsafdCopy(&Byte, Buffer, sizeof(Byte)) != NO_ERROR || MsafdCopy(Buffer, &Byte, sizeof(Byte)) != NO_ERROR)
        return WSAEFAULT;
    Error = Socket->HelperData->WSHGetSocketInformation(Socket->HelperContext, Socket->Handle, Socket->TdiAddressHandle,
                                                        Socket->TdiConnectionHandle, Level, Name, Buffer, Room);
    if (Error != NO_ERROR && Error != WSAEFAULT)
        *Room = 0;
    return Error;
}

static INT
GetOption(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ INT Level,
    _In_ INT Name,
    _Out_ PVOID Buffer,
    _Inout_ PINT Room)
{
    DWORD Value;
    INT Error;

    if (!IsValidOption(Socket, Level, Name))
        return WSAENOPROTOOPT;
    if (Level != SOL_SOCKET)
        return GetFromHelper(Socket, Level, Name, Buffer, Room);
    if (GetFlag(Socket, Name, &Value))
    {
        if (*Room >= (INT)sizeof(Value))
            return ReturnValue(Buffer, Room, &Value, sizeof(Value));
        Error = MsafdCopy(Buffer, &Value, *Room);
        *Room = 1;
        return Error;
    }
    if (GetNumber(Call, Socket, Name, &Value))
        return ReturnValue(Buffer, Room, &Value, sizeof(Value));

    switch (Name)
    {
        case SO_PROTOCOL_INFOW:
            return ReturnValue(Buffer, Room, &Socket->ProtocolInfo, sizeof(Socket->ProtocolInfo));
        case SO_RANDOMIZE_PORT:
            return ReturnValue(Buffer, Room, &Socket->RandomizePort, sizeof(BOOLEAN));
        case SO_BSP_STATE:
            return GetState(Call, Socket, Buffer, Room);
        case SO_DONTROUTE:
        case SO_KEEPALIVE:
        case SO_MAX_MSG_SIZE:
            return GetFromHelper(Socket, Level, Name, Buffer, Room);
        case SO_GROUP_ID:
        case SO_GROUP_PRIORITY:
            /* TODO: socket groups */
            return WSAENOPROTOOPT;
    }
    *Room = 0;
    return WSAEINVAL;
}

INT
WSPAPI
WSPGetSockOpt(
    _In_ SOCKET Handle,
    _In_ INT Level,
    _In_ INT OptionName,
    _Out_writes_bytes_(*OptionLength) CHAR FAR *OptionValue,
    _Inout_ LPINT OptionLength,
    _Out_ LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    MSAFD_CALL Call;
    INT Error, Room, CopyError;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (!OptionValue || !OptionLength || MsafdCopy(&Room, OptionLength, sizeof(Room)) != NO_ERROR || Room < 1)
        return MsafdReturn(WSAEFAULT, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    Error = GetOption(&Call, Socket, Level, OptionName, OptionValue, &Room);
    MsafdEndCall(&Call);
    CopyError = MsafdCopy(OptionLength, &Room, sizeof(Room));
    return MsafdReturn(Error == NO_ERROR ? CopyError : Error, lpErrno);
}

static INT
SetBufferSize(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Name,
    _In_ ULONG Size)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    ULONG DriverSize = Size;
    INT Error;

    if (Name == SO_SNDBUF)
    {
        Error = MsafdSetInformation(Call, Socket, AFD_INFO_SEND_WINDOW_SIZE, Size);
        if (Error == NO_ERROR)
            Shared->SizeOfSendBuffer = Size;
        return Error;
    }

    /* FIXME: the driver takes no larger buffer for the other types, the application is not told */
    if (Shared->SocketType != SOCK_STREAM && Shared->SocketType != SOCK_DGRAM)
        DriverSize = min(Size, RECEIVE_BUFFER_LIMIT);
    Error = MsafdSetInformation(Call, Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, DriverSize);
    if (Error == NO_ERROR)
        Shared->SizeOfRecvBuffer = Size;
    return Error;
}

/* ConnectEx ended in the driver, which knows whether there is a connection */
static INT
UpdateConnectContext(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket)
{
    if (Socket->SharedData->State == SocketConnected)
    {
        if (Socket->TdiConnectionHandle)
            return NO_ERROR;
        return MsafdRefreshTdiHandles(Call, Socket);
    }
    if (Socket->SharedData->State != SocketBound || !MsafdDriverConnected(Call, Socket))
        return WSAENOTCONN;
    return MsafdFinishConnect(Call, Socket, SocketConnected);
}

static INT
UpdateAcceptContext(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ const VOID *Value,
    _In_ INT Length)
{
    PSOCKET_INFORMATION Listener;
    SOCKET Handle;
    INT Error;

    if (Length < (INT)sizeof(Handle) || MsafdCopy(&Handle, Value, sizeof(Handle)) != NO_ERROR)
        return WSAEFAULT;
    Listener = MsafdReferenceSocket(Handle);
    if (!Listener)
        return WSAENOTSOCK;
    if (!Listener->SharedData->Listening)
        Error = WSAENOTSOCK;
    else if (!MsafdDriverConnected(Call, Socket))
        Error = WSAENOTCONN;
    else
        Error = MsafdFinishAccept(Call, Listener, Socket);
    SockDereferenceSocket(Listener);
    return Error;
}

static INT
SetNumber(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Name,
    _In_ DWORD Value)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;

    switch (Name)
    {
        case SO_ERROR:
            Shared->SocketLastError = Value;
            return NO_ERROR;
        case SO_LINGER:
            RtlCopyMemory(&Shared->LingerData, &Value, sizeof(Shared->LingerData));
            return NO_ERROR;
        case SO_RCVTIMEO:
            Shared->RecvTimeout = Value;
            return NO_ERROR;
        case SO_SNDTIMEO:
            Shared->SendTimeout = Value;
            return NO_ERROR;
    }
    return SetBufferSize(Call, Socket, Name, Value);
}

static INT
SetFlag(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Name,
    _In_ BOOL Enable)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    INT Error;

    switch (Name)
    {
        case SO_BROADCAST:
            Shared->Broadcast = Enable;
            return NO_ERROR;
        case SO_CONDITIONAL_ACCEPT:
            if (Shared->Listening)
                return WSAEINVAL;
            Shared->UseDelayedAcceptance = Enable;
            return NO_ERROR;
        case SO_DEBUG:
            Shared->Debug = Enable;
            return NO_ERROR;
        case SO_DONTLINGER:
            Shared->LingerData.l_onoff = !Enable;
            return NO_ERROR;
        case SO_OOBINLINE:
            Error = MsafdSetInformation(Call, Socket, AFD_INFO_INLINING_MODE, Enable);
            if (Error == NO_ERROR)
                Shared->OobInline = Enable;
            return Error;
        case SO_RANDOMIZE_PORT:
            Socket->RandomizePort = Enable;
            return NO_ERROR;
        case SO_EXCLUSIVEADDRUSE:
        case SO_REUSEADDR:
            return MsafdSetShareOption(Socket, Name, (const CHAR *)&Enable, sizeof(Enable));
    }
    /* FIXME: an unknown option is refused by the protocol, here it is accepted without effect */
    return NO_ERROR;
}

static INT
SetOption(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ INT Level,
    _In_ INT Name,
    _In_ const VOID *Buffer,
    _In_ INT Length)
{
    DWORD Value = 0;

    if (!IsValidOption(Socket, Level, Name))
        return WSAENOPROTOOPT;
    /* A negative length counts as a large one. The helper reads without a guard */
    if (MsafdCopy(&Value, Buffer, (ULONG)Length >= sizeof(Value) ? sizeof(Value) : 1) != NO_ERROR)
        return WSAEFAULT;
    if (Level != SOL_SOCKET || Name == SO_KEEPALIVE || Name == SO_DONTROUTE)
        return Socket->HelperData->WSHSetSocketInformation(Socket->HelperContext, Socket->Handle, Socket->TdiAddressHandle,
                                                           Socket->TdiConnectionHandle, Level, Name, (PCHAR)Buffer, Length);
    if (Name == SO_UPDATE_ACCEPT_CONTEXT)
        return UpdateAcceptContext(Call, Socket, Buffer, Length);

    switch (Name)
    {
        case SO_ERROR:
        case SO_LINGER:
        case SO_RCVBUF:
        case SO_RCVTIMEO:
        case SO_SNDBUF:
        case SO_SNDTIMEO:
            return (ULONG)Length < sizeof(Value) ? WSAEFAULT : SetNumber(Call, Socket, Name, Value);
    }
    if (Name == SO_RANDOMIZE_PORT && !Length)
        return WSAEFAULT;
    return SetFlag(Call, Socket, Name, Value != 0);
}

INT
WSPAPI
WSPSetSockOpt(
    _In_ SOCKET s,
    _In_ INT level,
    _In_ INT optname,
    _In_reads_bytes_opt_(optlen) CONST CHAR FAR *optval,
    _In_ INT optlen,
    _Out_ LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(s);
    BOOLEAN UpdateConnect = level == SOL_SOCKET && optname == SO_UPDATE_CONNECT_CONTEXT;
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (!optval && !UpdateConnect)
        return MsafdReturn(WSAEFAULT, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return MsafdReturn(Error, lpErrno);

    if (UpdateConnect)
        Error = UpdateConnectContext(&Call, Socket);
    else
        Error = SetOption(&Call, Socket, level, optname, optval, optlen);
    MsafdEndCall(&Call);
    return MsafdReturn(Error, lpErrno);
}
