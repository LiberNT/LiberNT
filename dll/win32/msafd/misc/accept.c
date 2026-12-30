/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Accepting a connection, asking the condition function, and what the new socket takes over
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

#define CALLEE_DATA_SIZE 4096

typedef union _RECEIVED_CONNECTION
{
    AFD_RECEIVED_ACCEPT_DATA Data;
    UCHAR Room[sizeof(AFD_RECEIVED_ACCEPT_DATA) + sizeof(SOCKADDR_STORAGE)];
} RECEIVED_CONNECTION, *PRECEIVED_CONNECTION;

static INT
TakeConnection(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Listener,
    _Out_ PRECEIVED_CONNECTION Connection)
{
    struct timeval Now = { 0, 0 };
    struct fd_set Ready;
    NTSTATUS Status;
    INT Error = NO_ERROR, Count;

    RtlZeroMemory(Connection, sizeof(*Connection));
    if (Listener->SharedData->NonBlocking)
    {
        FD_ZERO(&Ready);
        FD_SET(Listener->Handle, &Ready);
        Count = WSPSelect(0, &Ready, NULL, NULL, &Now, &Error);
        if (Count == SOCKET_ERROR)
            return Error;
        if (!Count)
            return WSAEWOULDBLOCK;
    }

    Status = MsafdCallDriver(Call, Listener->Handle, IOCTL_AFD_WAIT_FOR_LISTEN, NULL, 0, Connection, sizeof(*Connection), NULL);
    return NT_SUCCESS(Status) ? NO_ERROR : TranslateNtStatusError(Status);
}

/* Data that came with the request of the peer; without any the buffer stays empty */
static INT
ReadCallerData(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Listener,
    _In_ ULONG SequenceNumber,
    _Out_ LPWSABUF Data)
{
    AFD_PENDING_ACCEPT_DATA Request = { SequenceNumber, 0, TRUE };
    ULONG_PTR Size = 0;
    NTSTATUS Status;

    Data->buf = NULL;
    Data->len = 0;
    if (!(Listener->SharedData->ServiceFlags1 & XP1_CONNECT_DATA))
        return NO_ERROR;
    Status = MsafdCallDriver(Call, Listener->Handle, IOCTL_AFD_GET_PENDING_CONNECT_DATA, &Request, sizeof(Request), &Request,
                             sizeof(Request), &Size);
    if (!NT_SUCCESS(Status))
        return TranslateNtStatusError(Status);
    if (!Size)
        return NO_ERROR;

    Data->buf = HeapAlloc(GlobalHeap, 0, Size);
    if (!Data->buf)
        return WSAENOBUFS;
    Data->len = (ULONG)Size;
    Request.ReturnSize = FALSE;
    Status = MsafdCallDriver(Call, Listener->Handle, IOCTL_AFD_GET_PENDING_CONNECT_DATA, &Request, sizeof(Request), Data->buf,
                             Data->len, NULL);
    return NT_SUCCESS(Status) ? NO_ERROR : TranslateNtStatusError(Status);
}

static INT
AskCondition(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Listener,
    _In_ PRECEIVED_CONNECTION Connection,
    _In_ const SOCKADDR_STORAGE *Peer,
    _In_ LPCONDITIONPROC Condition,
    _In_ DWORD_PTR CallbackData,
    _Out_ GROUP *Group)
{
    WSABUF CallerId = { Listener->SharedData->SizeOfRemoteAddress, (CHAR *)Peer }, CalleeId, CallerData, CalleeData = { 0 };
    AFD_DEFER_ACCEPT_DATA Defer = { Connection->Data.SequenceNumber };
    SOCKADDR_STORAGE Local;
    NTSTATUS Status;
    INT Error, Length = 0, Answer = CF_REJECT;

    Error = ReadCallerData(Call, Listener, Connection->Data.SequenceNumber, &CallerData);
    if (Error == NO_ERROR)
        Error = MsafdQueryName(Call, Listener, FALSE, &Local, &Length);
    if (Error == NO_ERROR && Listener->SharedData->UseDelayedAcceptance)
    {
        CalleeData.buf = HeapAlloc(GlobalHeap, 0, CALLEE_DATA_SIZE);
        CalleeData.len = CALLEE_DATA_SIZE;
        if (!CalleeData.buf)
            Error = WSAENOBUFS;
    }
    if (Error == NO_ERROR)
    {
        CalleeId.buf = (CHAR *)&Local;
        CalleeId.len = Length;
        /* TODO: quality of service of the caller, and sending the data that the function returns for it */
        Answer = Condition(&CallerId, CallerData.buf ? &CallerData : NULL, NULL, NULL, &CalleeId, CalleeData.buf ? &CalleeData : NULL,
                           Group, CallbackData);
    }
    HeapFree(GlobalHeap, 0, CallerData.buf);
    HeapFree(GlobalHeap, 0, CalleeData.buf);
    if (Error != NO_ERROR || Answer == CF_ACCEPT)
        return Error;
    if (Answer != CF_REJECT && Answer != CF_DEFER)
        return WSAEINVAL;

    Defer.RejectConnection = Answer == CF_REJECT;
    Status = MsafdCallDriver(Call, Listener->Handle, IOCTL_AFD_DEFER_ACCEPT, &Defer, sizeof(Defer), NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        return TranslateNtStatusError(Status);
    return Answer == CF_REJECT ? WSAECONNREFUSED : WSATRY_AGAIN;
}

/* What was set for the listener holds for the connections it accepts */
INT
MsafdFinishAccept(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Listener,
    _Inout_ PSOCKET_INFORMATION Socket)
{
    PSOCK_SHARED_INFO From = Listener->SharedData, To = Socket->SharedData;
    INT Error, Result = NO_ERROR;

    To->State = SocketConnected;
    To->ConnectTime = MsafdSecondsSince1970();
    To->LingerData = From->LingerData;
    To->SendTimeout = From->SendTimeout;
    To->RecvTimeout = From->RecvTimeout;
    To->Broadcast = From->Broadcast;
    To->Debug = From->Debug;
    To->OobInline = From->OobInline;
    To->ReuseAddresses = From->ReuseAddresses;
    To->NonBlocking = From->NonBlocking;

    Error = MsafdRefreshTdiHandles(Call, Socket);
    if (Error == NO_ERROR && To->NonBlocking)
        Error = MsafdSetInformation(Call, Socket, AFD_INFO_BLOCKING_MODE, TRUE);
    if (Error == NO_ERROR && To->OobInline)
        Error = MsafdSetInformation(Call, Socket, AFD_INFO_INLINING_MODE, TRUE);
    if (Error == NO_ERROR && To->SizeOfRecvBuffer != From->SizeOfRecvBuffer)
        Error = MsafdSetInformation(Call, Socket, AFD_INFO_RECEIVE_WINDOW_SIZE, From->SizeOfRecvBuffer);
    if (Error == NO_ERROR && To->SizeOfSendBuffer != From->SizeOfSendBuffer)
        Error = MsafdSetInformation(Call, Socket, AFD_INFO_SEND_WINDOW_SIZE, From->SizeOfSendBuffer);
    if (Error != NO_ERROR)
        return Error;
    To->SizeOfRecvBuffer = From->SizeOfRecvBuffer;
    To->SizeOfSendBuffer = From->SizeOfSendBuffer;

    if (From->AsyncEvents)
        Result = WSPAsyncSelect(Socket->Handle, From->hWnd, From->wMsg, From->AsyncEvents, &Error);
    else if (Listener->EventObject && Listener->NetworkEvents)
        Result = WSPEventSelect(Socket->Handle, Listener->EventObject, Listener->NetworkEvents, &Error);
    if (Result == SOCKET_ERROR)
        return Error == NO_ERROR ? WSAENOBUFS : Error;
    return MsafdStoreContext(Call, Socket);
}

static INT
AcceptConnection(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Listener,
    _Out_ PSOCKADDR_STORAGE Peer,
    _In_opt_ LPCONDITIONPROC Condition,
    _In_ DWORD_PTR CallbackData,
    _Out_ PSOCKET_INFORMATION *Accepted)
{
    PSOCK_SHARED_INFO Shared = Listener->SharedData;
    DWORD Flags = Shared->CreateFlags;
    RECEIVED_CONNECTION Connection;
    PSOCKET_INFORMATION Socket;
    AFD_ACCEPT_DATA Data = { 0 };
    PTA_ADDRESS Address;
    GROUP Group = 0;
    INT Error;

    Error = TakeConnection(Call, Listener, &Connection);
    if (Error != NO_ERROR)
        return Error;
    Address = Connection.Data.Address.Address;
    RtlZeroMemory(Peer, sizeof(*Peer));
    Peer->ss_family = Address->AddressType;
    RtlCopyMemory(((PSOCKADDR)Peer)->sa_data, Address->Address,
                  min(Address->AddressLength, sizeof(*Peer) - FIELD_OFFSET(SOCKADDR, sa_data)));

    if (Condition)
        Error = AskCondition(Call, Listener, &Connection, Peer, Condition, CallbackData, &Group);
    if (Error != NO_ERROR)
        return Error;

    if (Flags & WSA_FLAG_MULTIPOINT_C_ROOT)
        Flags = (Flags & ~WSA_FLAG_MULTIPOINT_C_ROOT) | WSA_FLAG_MULTIPOINT_C_LEAF;
    Error = MsafdCreateSocket(Call, Shared->AddressFamily, Shared->SocketType, Shared->Protocol, &Listener->ProtocolInfo, Group,
                              Flags, &Socket);
    if (Error != NO_ERROR)
        return Error;

    Data.SequenceNumber = Connection.Data.SequenceNumber;
    Data.ListenHandle = (HANDLE)Socket->Handle;
    Error = TranslateNtStatusError(MsafdCallDriver(Call, Listener->Handle, IOCTL_AFD_ACCEPT, &Data, sizeof(Data), NULL, 0, NULL));
    Shared->SocketLastError = Error;
    if (Error == NO_ERROR)
        Error = MsafdNotifyHelper(Socket, WSH_NOTIFY_ACCEPT);
    if (Error == NO_ERROR)
        Error = MsafdFinishAccept(Call, Listener, Socket);
    if (Error != NO_ERROR)
    {
        MsafdCloseSocket(Call, Socket);
        return Error;
    }
    *Accepted = Socket;
    return NO_ERROR;
}

_Must_inspect_result_
SOCKET
WSPAPI
WSPAccept(
    _In_ SOCKET Handle,
    _Out_writes_bytes_to_opt_(*SocketAddressLength, *SocketAddressLength) struct sockaddr FAR *SocketAddress,
    _Inout_opt_ LPINT SocketAddressLength,
    _In_opt_ LPCONDITIONPROC lpfnCondition,
    _In_opt_ DWORD_PTR dwCallbackData,
    _Out_ LPINT lpErrno)
{
    PSOCKET_INFORMATION Listener = GetSocketStructure(Handle), Socket = NULL;
    SOCKADDR_STORAGE Peer;
    MSAFD_CALL Call;
    SOCKET Accepted = INVALID_SOCKET;
    INT Error = NO_ERROR, Room = 0, Length;

    if (!Listener)
        Error = WSAENOTSOCK;
    else if (MsafdIsConnectionless(Listener))
        Error = WSAEOPNOTSUPP;
    else if (!Listener->SharedData->Listening)
        Error = WSAEINVAL;
    else if (SocketAddress && SocketAddressLength)
        Error = MsafdCopy(&Room, SocketAddressLength, sizeof(Room));
    if (Error == NO_ERROR && SocketAddress && SocketAddressLength && Room < Listener->SharedData->SizeOfRemoteAddress)
        Error = WSAEFAULT;
    if (Error == NO_ERROR)
        Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
    {
        MsafdReturn(Error, lpErrno);
        return INVALID_SOCKET;
    }

    Length = Listener->SharedData->SizeOfRemoteAddress;
    Error = AcceptConnection(&Call, Listener, &Peer, lpfnCondition, dwCallbackData, &Socket);
    if (Error == NO_ERROR)
    {
        Accepted = Socket->Handle;
        if (SocketAddress && SocketAddressLength)
            Error = MsafdCopy(SocketAddress, &Peer, Length);
        if (Error == NO_ERROR && SocketAddress && SocketAddressLength)
            Error = MsafdCopy(SocketAddressLength, &Length, sizeof(Length));
        if (Error == NO_ERROR)
            Error = MsafdAnnounceSocket(Socket);
        if (Error != NO_ERROR)
            MsafdCloseSocket(&Call, Socket);
    }
    MsafdEndCall(&Call);
    SockReenableAsyncSelectEvent(Listener, FD_ACCEPT);
    return MsafdReturn(Error, lpErrno) == NO_ERROR ? Accepted : INVALID_SOCKET;
}
