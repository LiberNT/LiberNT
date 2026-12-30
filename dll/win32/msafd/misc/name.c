/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The local and the remote name of a socket, and shutting down one or both directions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

#define SHUTDOWN_TIMEOUT (-1000000LL)

/* The path of a named socket ends with its terminator, an unnamed one has the full length */
static INT
UnixNameLength(
    _In_ const SOCKADDR_STORAGE *Name,
    _In_ INT Length)
{
    PCSTR Path = ((const SOCKADDR *)Name)->sa_data;
    INT End = 0, Room = Length - FIELD_OFFSET(SOCKADDR, sa_data);

    while (End < Room && Path[End])
        End++;
    return End && End < Room ? FIELD_OFFSET(SOCKADDR, sa_data) + End + 1 : Length;
}

INT
MsafdQueryName(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ BOOLEAN Peer,
    _Out_ PSOCKADDR_STORAGE Name,
    _Out_ PINT NameLength)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    union
    {
        TDI_ADDRESS_INFO Local;
        TRANSPORT_ADDRESS Remote;
        UCHAR Room[sizeof(TDI_ADDRESS_INFO) + sizeof(SOCKADDR_STORAGE)];
    } Answer;
    PTA_ADDRESS Address = Peer ? Answer.Remote.Address : Answer.Local.Address.Address;
    NTSTATUS Status;

    RtlZeroMemory(&Answer, sizeof(Answer));
    RtlZeroMemory(Name, sizeof(*Name));
    Status = MsafdCallDriver(Call, Socket->Handle, Peer ? IOCTL_AFD_GET_PEER_NAME : IOCTL_AFD_GET_SOCK_NAME, NULL, 0, &Answer,
                             sizeof(Answer), NULL);
    if (!NT_SUCCESS(Status))
        return TranslateNtStatusError(Status);

    Name->ss_family = Address->AddressType;
    RtlCopyMemory(((PSOCKADDR)Name)->sa_data, Address->Address,
                  min(Address->AddressLength, sizeof(*Name) - FIELD_OFFSET(SOCKADDR, sa_data)));
    *NameLength = min(Peer ? Shared->SizeOfRemoteAddress : Shared->SizeOfLocalAddress, (INT)sizeof(*Name));
    if (!Peer && Name->ss_family == AF_UNIX)
        *NameLength = UnixNameLength(Name, *NameLength);
    return NO_ERROR;
}

static INT
ReturnName(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ BOOLEAN Peer,
    _Out_ LPSOCKADDR Name,
    _Inout_ LPINT NameLength)
{
    SOCKADDR_STORAGE Copy;
    INT Room = 0, Length, Error;
    MSAFD_CALL Call;

    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return Error;
    if (Peer && !MsafdDriverConnected(&Call, Socket))
        Error = WSAENOTCONN;
    else if (MsafdCopy(&Room, NameLength, sizeof(Room)) != NO_ERROR || !Name)
        Error = WSAEFAULT;
    else
        Error = MsafdQueryName(&Call, Socket, Peer, &Copy, &Length);
    MsafdEndCall(&Call);
    if (Error != NO_ERROR)
        return Error;

    if (Room < Length)
        return WSAEFAULT;
    Error = MsafdCopy(Name, &Copy, Length);
    return Error == NO_ERROR ? MsafdCopy(NameLength, &Length, sizeof(Length)) : Error;
}

INT
WSPAPI
WSPGetSockName(
    SOCKET Handle,
    LPSOCKADDR Name,
    LPINT NameLength,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    INT Room;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (!Name || MsafdCopy(&Room, NameLength, sizeof(Room)) != NO_ERROR)
        return MsafdReturn(WSAEFAULT, lpErrno);
    if (Socket->SharedData->State == SocketOpen)
        return MsafdReturn(WSAEINVAL, lpErrno);
    return MsafdReturn(ReturnName(Socket, FALSE, Name, NameLength), lpErrno);
}

INT
WSPAPI
WSPGetPeerName(
    SOCKET Handle,
    LPSOCKADDR Name,
    LPINT NameLength,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);

    return MsafdReturn(Socket ? ReturnName(Socket, TRUE, Name, NameLength) : WSAENOTSOCK, lpErrno);
}

static INT
ShutdownSocket(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ INT How)
{
    static const DWORD Events[] = { WSH_NOTIFY_SHUTDOWN_RECEIVE, WSH_NOTIFY_SHUTDOWN_SEND, WSH_NOTIFY_SHUTDOWN_ALL };
    AFD_DISCONNECT_INFO Info;
    NTSTATUS Status;
    INT Error;

    if (!MsafdIsConnectionless(Socket) && !MsafdDriverConnected(Call, Socket))
        return WSAENOTCONN;
    Info.DisconnectType = MsafdDisconnectType(How);
    if (!Info.DisconnectType)
        return WSAEINVAL;

    /* A stream sends what it has accepted before it ends */
    Info.Timeout.QuadPart = How == SD_SEND && Socket->SharedData->SocketType == SOCK_STREAM ? 0 : SHUTDOWN_TIMEOUT;
    Status = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_DISCONNECT, &Info, sizeof(Info), NULL, 0, NULL);
    MsafdRecordShutdown(Socket, Info.DisconnectType, Status);
    Error = TranslateNtStatusError(Status);
    return Error == NO_ERROR ? MsafdNotifyHelper(Socket, Events[How]) : Error;
}

INT
WSPAPI
WSPShutdown(
    SOCKET Handle,
    INT HowTo,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    Error = MsafdBeginCall(&Call);
    if (Error == NO_ERROR)
    {
        Error = ShutdownSocket(&Call, Socket, HowTo);
        MsafdEndCall(&Call);
    }
    return MsafdReturn(Error, lpErrno);
}
