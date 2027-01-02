/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connecting a socket, at once, in the background or through ConnectEx
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

/* A nonblocking connect lives on after the call: it holds the socket and has a wait event of its own */
typedef struct _PENDING_CONNECT
{
    struct _PENDING_CONNECT *Next;
    PSOCKET_INFORMATION Socket;
    MSAFD_CALL Call;
    IO_STATUS_BLOCK Iosb;
} PENDING_CONNECT, *PPENDING_CONNECT;

typedef union _CONNECT_REQUEST
{
    AFD_CONNECT_INFO Info;
    UCHAR Room[sizeof(AFD_CONNECT_INFO) + sizeof(SOCKADDR_STORAGE)];
} CONNECT_REQUEST, *PCONNECT_REQUEST;

DWORD
MsafdSecondsSince1970(VOID)
{
    LARGE_INTEGER Time;
    ULONG Seconds = 0;

    GetSystemTimeAsFileTime((LPFILETIME)&Time);
    RtlTimeToSecondsSince1970(&Time, &Seconds);
    return Seconds;
}

/* The driver knows of a refusal before the work item that waits for it */
BOOLEAN
MsafdGetConnectResult(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Out_ PINT Error)
{
    AFD_POLL_INFO Poll;

    *Error = NO_ERROR;
    RtlZeroMemory(&Poll, sizeof(Poll));
    Poll.HandleCount = 1;
    Poll.Handles[0].Handle = Socket->Handle;
    Poll.Handles[0].Events = AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL;
    if (MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_SELECT, &Poll, sizeof(Poll), &Poll, sizeof(Poll), NULL) != STATUS_SUCCESS
        || !Poll.HandleCount)
        return FALSE;
    if (Poll.Handles[0].Events & AFD_EVENT_CONNECT_FAIL)
        *Error = TranslateNtStatusError(Poll.Handles[0].Status);
    return (Poll.Handles[0].Events & (AFD_EVENT_CONNECT | AFD_EVENT_CONNECT_FAIL)) != 0;
}

/* The socket is connected whatever the helper answers */
INT
MsafdFinishConnect(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ SOCKET_STATE State)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    INT Error = NO_ERROR;

    EnterCriticalSection(&Socket->Lock);
    if (Shared->State != SocketClosed)
    {
        Shared->SocketLastError = NO_ERROR;
        Shared->State = State;
        Shared->ConnectTime = MsafdSecondsSince1970();
        MsafdRefreshTdiHandles(Call, Socket);
        MsafdNotifyHelper(Socket, WSH_NOTIFY_CONNECT);
        Error = MsafdStoreContext(Call, Socket);
        SockReenableAsyncSelectEvent(Socket, FD_CONNECT | FD_WRITE);
    }
    LeaveCriticalSection(&Socket->Lock);
    return Error;
}

static INT
EndConnect(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ SOCKET_STATE State,
    _In_ NTSTATUS Status)
{
    if (Status == STATUS_SUCCESS)
        return MsafdFinishConnect(Call, Socket, State);

    EnterCriticalSection(&Socket->Lock);
    if (Socket->SharedData->State != SocketClosed)
    {
        MsafdNotifyHelper(Socket, WSH_NOTIFY_CONNECT_ERROR);
        SockReenableAsyncSelectEvent(Socket, FD_CONNECT | FD_WRITE);
    }
    LeaveCriticalSection(&Socket->Lock);
    return Status == STATUS_ADDRESS_ALREADY_ASSOCIATED ? WSAEALREADY : TranslateNtStatusError(Status);
}

static VOID
AddPendingConnect(
    _Inout_ PPENDING_CONNECT Pending)
{
    PSOCKET_INFORMATION Socket = Pending->Socket;

    EnterCriticalSection(&Socket->Lock);
    Pending->Next = Socket->AsyncData;
    Socket->AsyncData = Pending;
    LeaveCriticalSection(&Socket->Lock);
}

/* The socket is locked */
static VOID
RemovePendingConnect(
    _In_ PPENDING_CONNECT Pending)
{
    PPENDING_CONNECT Other = Pending->Socket->AsyncData;

    if (Other == Pending)
    {
        Pending->Socket->AsyncData = Pending->Next;
        return;
    }
    while (Other->Next != Pending)
        Other = Other->Next;
    Other->Next = Pending->Next;
}

/* The result is stored before the first message about the connection */
static INT
EndPendingConnect(
    _In_ PPENDING_CONNECT Pending,
    _In_ NTSTATUS Status)
{
    PSOCKET_INFORMATION Socket = Pending->Socket;
    INT Error;

    EnterCriticalSection(&Socket->Lock);
    Error = EndConnect(&Pending->Call, Socket, SocketConnected, Status);
    RemovePendingConnect(Pending);
    MsafdResumeWindowEvents(Socket);
    LeaveCriticalSection(&Socket->Lock);

    MsafdEndCall(&Pending->Call);
    SockDereferenceSocket(Socket);
    HeapFree(GlobalHeap, 0, Pending);
    return Error;
}

static DWORD
WINAPI
ConnectWorker(
    _In_ PVOID Parameter)
{
    PPENDING_CONNECT Pending = Parameter;

    WaitForSingleObject(Pending->Call.Event, INFINITE);
    EndPendingConnect(Pending, Pending->Iosb.Status);
    return 0;
}

static INT
StartPendingConnect(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ PCONNECT_REQUEST Request,
    _In_ ULONG RequestSize)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    BOOLEAN UpdatePending = Shared->ContextUpdatePending;
    PPENDING_CONNECT Pending;
    NTSTATUS Status;
    INT Error;

    Pending = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, sizeof(*Pending));
    if (!Pending)
        return WSAENOBUFS;
    if (!NT_SUCCESS(NtCreateEvent(&Pending->Call.Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE)))
    {
        HeapFree(GlobalHeap, 0, Pending);
        return WSAENOBUFS;
    }
    InterlockedIncrement(&Socket->RefCount);
    Pending->Socket = Socket;
    AddPendingConnect(Pending);

    /* The driver forgets the last refusal with the new connect; SO_ERROR keeps it until that one has ended */
    if (Shared->NonBlockingConnect && Shared->State != SocketConnected && MsafdGetConnectResult(Call, Socket, &Error)
        && Error != NO_ERROR)
    {
        EnterCriticalSection(&Socket->Lock);
        if (Shared->State != SocketConnected)
            Shared->SocketLastError = Error;
        LeaveCriticalSection(&Socket->Lock);
    }

    Shared->NonBlockingConnect = TRUE;
    Shared->ContextUpdatePending = FALSE;
    Pending->Iosb.Status = STATUS_PENDING;
    Status = NtDeviceIoControlFile((HANDLE)Socket->Handle, Pending->Call.Event, NULL, NULL, &Pending->Iosb, IOCTL_AFD_CONNECT, Request,
                                   RequestSize, NULL, 0);
    if (!NT_SUCCESS(Status))
        Shared->ContextUpdatePending = UpdatePending;
    if (Status != STATUS_PENDING)
        return EndPendingConnect(Pending, Status);
    if (QueueUserWorkItem(ConnectWorker, Pending, WT_EXECUTELONGFUNCTION))
        return WSAEWOULDBLOCK;
    MsafdWaitForAlert(Pending->Call.Event);
    return EndPendingConnect(Pending, Pending->Iosb.Status);
}

/* A datagram socket loses its peer with a name of zeros behind any family, a stream has no such name */
static BOOLEAN
IsNullName(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const SOCKADDR_STORAGE *Name,
    _In_ INT Length)
{
    const UCHAR *Bytes = (const UCHAR *)Name;
    INT Index = sizeof(Name->ss_family);

    while (Index < Length && !Bytes[Index])
        Index++;
    return MsafdIsConnectionless(Socket) && Index == Length;
}

static INT
SendConnectData(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_opt_ const WSABUF *CallerData,
    _In_opt_ const WSABUF *CalleeData)
{
    WSABUF Caller = { 0 }, Callee = { 0 };
    INT Error = NO_ERROR;

    if (CallerData)
        Error = MsafdCopy(&Caller, CallerData, sizeof(Caller));
    if (Error == NO_ERROR && CalleeData)
        Error = MsafdCopy(&Callee, CalleeData, sizeof(Callee));
    if (Error == NO_ERROR && Caller.buf && Caller.len)
        Error = TranslateNtStatusError(MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_SET_CONNECT_DATA, Caller.buf, Caller.len, NULL,
                                                       0, NULL));
    if (Error == NO_ERROR && Callee.buf && Callee.len)
        Error = TranslateNtStatusError(MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_SET_CONNECT_DATA_SIZE, &Callee.len,
                                                       sizeof(Callee.len), NULL, 0, NULL));
    return Error;
}

/* The connection stands even if the peer has sent no data with it */
static VOID
ReceiveConnectData(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _Inout_ LPWSABUF CalleeData)
{
    WSABUF Callee;
    ULONG_PTR Received = 0;

    if (MsafdCopy(&Callee, CalleeData, sizeof(Callee)) != NO_ERROR || !Callee.buf || !Callee.len)
        return;
    if (NT_SUCCESS(MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_GET_CONNECT_DATA, NULL, 0, Callee.buf, Callee.len, &Received)))
    {
        Callee.len = (ULONG)min(Received, Callee.len);
    }
    else
    {
        Callee.len = 0;
        Callee.buf = NULL;
    }
    MsafdCopy(CalleeData, &Callee, sizeof(Callee));
}

ULONG
MsafdBuildAddress(
    _Out_ PTRANSPORT_ADDRESS Address,
    _In_ const SOCKADDR_STORAGE *Name,
    _In_ INT Length)
{
    Length -= sizeof(Name->ss_family);
    Address->TAAddressCount = 1;
    Address->Address[0].AddressLength = (USHORT)Length;
    Address->Address[0].AddressType = Name->ss_family;
    RtlCopyMemory(Address->Address[0].Address, ((const SOCKADDR *)Name)->sa_data, Length);
    return FIELD_OFFSET(TRANSPORT_ADDRESS, Address[0].Address) + Length;
}

/* The two messages of a connect are not posted for the state before it */
static VOID
HoldConnectEvents(
    _Inout_ PSOCKET_INFORMATION Socket)
{
    if (Socket->SharedData->AsyncEvents & FD_CONNECT)
        InterlockedOr(&Socket->SharedData->AsyncDisabledEvents, FD_CONNECT | FD_WRITE);
}

static INT
ConnectSocket(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket,
    _Inout_ PSOCKADDR_STORAGE Name,
    _In_ INT Length,
    _In_opt_ LPWSABUF CallerData,
    _Inout_opt_ LPWSABUF CalleeData)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;
    BOOLEAN Disconnect = IsNullName(Socket, Name, Length);
    CONNECT_REQUEST Request;
    ULONG Size;
    NTSTATUS Status;
    INT Error = NO_ERROR;

    if (Name->ss_family != Shared->AddressFamily && !(Disconnect && Shared->State == SocketConnected))
        return WSAEAFNOSUPPORT;
    if (Disconnect)
        Name->ss_family = AF_UNSPEC;

    EnterCriticalSection(&Socket->Lock);
    if (Shared->State == SocketOpen)
        Error = MsafdBindToWildcard(Call, Socket);
    LeaveCriticalSection(&Socket->Lock);
    if (Error == NO_ERROR)
        Error = SendConnectData(Call, Socket, CallerData, CalleeData);
    if (Error != NO_ERROR)
        return Error;

    RtlZeroMemory(&Request, sizeof(Request));
    Size = FIELD_OFFSET(AFD_CONNECT_INFO, RemoteAddress) + MsafdBuildAddress(&Request.Info.RemoteAddress, Name, Length);
    HoldConnectEvents(Socket);
    if (Shared->NonBlocking && !MsafdIsConnectionless(Socket))
    {
        Error = StartPendingConnect(Call, Socket, &Request, Size);
    }
    else
    {
        Status = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_CONNECT, &Request, Size, NULL, 0, NULL);
        if (Status != STATUS_ADDRESS_ALREADY_ASSOCIATED)
        {
            Shared->NonBlockingConnect = FALSE;
            Shared->SocketLastError = NO_ERROR;
        }
        Error = EndConnect(Call, Socket, Disconnect ? SocketBound : SocketConnected, Status);
    }
    if (Error == NO_ERROR && CalleeData)
        ReceiveConnectData(Call, Socket, CalleeData);
    return Error;
}

INT
WSPAPI
WSPConnect(
    _In_ SOCKET Handle,
    _In_reads_bytes_(SocketAddressLength) const SOCKADDR *SocketAddress,
    _In_ INT SocketAddressLength,
    _In_opt_ LPWSABUF lpCallerData,
    _Out_opt_ LPWSABUF lpCalleeData,
    _In_opt_ LPQOS lpSQOS,
    _In_opt_ LPQOS lpGQOS,
    _Out_ LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    SOCKADDR_STORAGE Name;
    MSAFD_CALL Call;
    INT Error;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (Socket->SharedData->State == SocketConnected && !MsafdIsConnectionless(Socket))
        return MsafdReturn(WSAEISCONN, lpErrno);
    if (Socket->SharedData->State == SocketClosed)
        return MsafdReturn(WSAEINVAL, lpErrno);
    Error = MsafdCopyName(Socket, &Name, SocketAddress, &SocketAddressLength);
    if (Error == NO_ERROR)
        Error = MsafdBeginCall(&Call);
    if (Error == NO_ERROR)
    {
        Error = ConnectSocket(&Call, Socket, &Name, SocketAddressLength, lpCallerData, lpCalleeData);
        MsafdEndCall(&Call);
    }
    return MsafdReturn(Error, lpErrno);
}

BOOL
WSPAPI
WSPConnectEx(
    SOCKET Handle,
    const struct sockaddr *SocketAddress,
    int SocketAddressLength,
    PVOID lpSendBuffer,
    DWORD dwSendDataLength,
    LPDWORD lpdwBytesSent,
    LPOVERLAPPED lpOverlapped)
{
    union
    {
        AFD_SUPER_CONNECT_INFO Info;
        UCHAR Room[sizeof(AFD_SUPER_CONNECT_INFO) + sizeof(SOCKADDR_STORAGE)];
    } Request;
    PSOCKET_INFORMATION Socket;
    PSOCK_SHARED_INFO Shared;
    SOCKADDR_STORAGE Name;
    BOOLEAN UpdatePending;
    NTSTATUS Status;
    ULONG Size;
    INT Error = NO_ERROR;

    if (!lpOverlapped || (!lpSendBuffer && dwSendDataLength))
        return MsafdRefuse(ERROR_INVALID_PARAMETER);
    Socket = GetSocketStructure(Handle);
    if (!Socket)
        return MsafdRefuse(WSAENOTSOCK);

    Shared = Socket->SharedData;
    Error = MsafdCopyName(Socket, &Name, SocketAddress, &SocketAddressLength);
    if (Error == NO_ERROR && (Shared->State == SocketOpen || MsafdIsConnectionless(Socket)))
        Error = WSAEINVAL;
    else if (Error == NO_ERROR && Shared->State == SocketConnected)
        Error = WSAEISCONN;
    if (Error != NO_ERROR)
        return MsafdRefuse(Error);

    RtlZeroMemory(&Request, sizeof(Request));
    Size = FIELD_OFFSET(AFD_SUPER_CONNECT_INFO, RemoteAddress)
           + MsafdBuildAddress(&Request.Info.RemoteAddress, &Name, SocketAddressLength);
    HoldConnectEvents(Socket);
    Shared->NonBlockingConnect = FALSE;
    UpdatePending = Shared->ContextUpdatePending;
    Shared->ContextUpdatePending = TRUE;

    Status = MsafdStartOverlapped(Handle, lpOverlapped, IOCTL_AFD_SUPER_CONNECT, &Request, Size, lpSendBuffer, dwSendDataLength);
    if (NT_SUCCESS(Status))
        return MsafdRefuse(WSA_IO_PENDING);
    Shared->ContextUpdatePending = UpdatePending;
    SockReenableAsyncSelectEvent(Socket, FD_CONNECT | FD_WRITE);
    return MsafdRefuse(TranslateNtStatusError(Status));
}
