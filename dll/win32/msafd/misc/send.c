/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sending data, datagrams to an address, and messages with their control data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include <pseh/pseh2.h>

typedef union _SEND_ADDRESS
{
    TRANSPORT_ADDRESS Address;
    UCHAR Room[sizeof(TRANSPORT_ADDRESS) + sizeof(SOCKADDR_STORAGE)];
} SEND_ADDRESS, *PSEND_ADDRESS;

static ULONGLONG
BufferLength(
    _In_reads_(Count) const WSABUF *Buffers,
    _In_ DWORD Count)
{
    ULONGLONG Length = 0;
    DWORD Index;

    _SEH2_TRY
    {
        for (Index = 0; Index < Count; Index++)
            Length += Buffers[Index].len;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Length = 0;
    }
    _SEH2_END;
    return Length;
}

/* The application hears of room to send again only after a call that found too little of it */
static INT
SendRequest(
    _Inout_ PMSAFD_TRANSFER Transfer,
    _In_reads_(BufferCount) const WSABUF *Buffers,
    _In_ DWORD BufferCount)
{
    INT Error;

    Transfer->Timeout = Transfer->Socket->SharedData->SendTimeout;
    Error = MsafdTransfer(Transfer);
    if (Error == WSAEWOULDBLOCK || (Transfer->Moved && Transfer->Moved < BufferLength(Buffers, BufferCount)))
        SockReenableAsyncSelectEvent(Transfer->Socket, FD_WRITE);
    return Error;
}

INT
WSPAPI
WSPSend(
    SOCKET Handle,
    LPWSABUF Buffers,
    DWORD BufferCount,
    LPDWORD Sent,
    DWORD Flags,
    LPWSAOVERLAPPED Overlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine,
    LPWSATHREADID Thread,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    AFD_SEND_INFO Request = { (PAFD_WSABUF)Buffers, BufferCount };
    MSAFD_TRANSFER Transfer = { Socket, IOCTL_AFD_SEND, &Request, sizeof(Request), 0, Sent, NULL, Overlapped, Routine };

    UNREFERENCED_PARAMETER(Thread);
    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (Flags & ~(MSG_OOB | MSG_DONTROUTE | MSG_PARTIAL))
        return MsafdReturn(WSAEOPNOTSUPP, lpErrno);

    /* TODO: MSG_DONTROUTE is accepted, but the driver routes the data */
    Request.AfdFlags = MsafdTransferFlags(Socket, Overlapped, Routine);
    Request.TdiFlags = (Flags & MSG_OOB ? TDI_SEND_EXPEDITED : 0) | (Flags & MSG_PARTIAL ? TDI_SEND_PARTIAL : 0);
    return MsafdReturn(SendRequest(&Transfer, Buffers, BufferCount), lpErrno);
}

static INT
CheckReceiver(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const SOCKADDR *Name,
    _In_ INT NameLength,
    _Out_ PSEND_ADDRESS Address)
{
    SOCKADDR_STORAGE Copy;
    SOCKADDR_INFO Info;
    INT Error = MsafdCopyName(Socket, &Copy, Name, &NameLength);

    if (Error != NO_ERROR)
        return Error;
    if (Copy.ss_family != Socket->SharedData->AddressFamily)
        return WSAEAFNOSUPPORT;
    if (!Socket->SharedData->Broadcast)
    {
        Error = Socket->HelperData->WSHGetSockaddrType((PSOCKADDR)&Copy, NameLength, &Info);
        if (Error == NO_ERROR && Info.AddressInfo == SockaddrAddressInfoBroadcast)
            Error = WSAEACCES;
    }
    RtlZeroMemory(Address, sizeof(*Address));
    MsafdBuildAddress(&Address->Address, &Copy, NameLength);
    return Error;
}

static INT
BindBeforeSend(
    _Inout_ PSOCKET_INFORMATION Socket)
{
    MSAFD_CALL Call;
    INT Error;

    if (Socket->SharedData->State != SocketOpen)
        return NO_ERROR;
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return Error;
    EnterCriticalSection(&Socket->Lock);
    if (Socket->SharedData->State == SocketOpen && MsafdBindToWildcard(&Call, Socket) != NO_ERROR)
        Error = WSAEINVAL;
    LeaveCriticalSection(&Socket->Lock);
    MsafdEndCall(&Call);
    return Error;
}

/* A connected socket needs no name: the driver knows the peer */
static INT
SendDatagram(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ const WSAMSG *Message,
    _Out_opt_ LPDWORD Sent,
    _Inout_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    AFD_SEND_INFO_UDP Request;
    MSAFD_TRANSFER Transfer = { Socket, IOCTL_AFD_SEND_DATAGRAM, &Request, sizeof(Request), 0, Sent, NULL, Overlapped, Routine };
    SEND_ADDRESS Address;
    INT Error = Message->name ? CheckReceiver(Socket, Message->name, Message->namelen, &Address) : NO_ERROR;

    if (Error == NO_ERROR)
        Error = BindBeforeSend(Socket);
    if (Error != NO_ERROR)
        return Error;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.BufferArray = (PAFD_WSABUF)Message->lpBuffers;
    Request.BufferCount = Message->dwBufferCount;
    Request.AfdFlags = MsafdTransferFlags(Socket, Overlapped, Routine);
    if (Message->name)
    {
        Request.TdiConnection.RemoteAddress = &Address;
        Request.TdiConnection.RemoteAddressLength = Socket->HelperData->MaxTDIAddressLength;
    }
    Request.TdiConnection.Options = Message->Control.buf;
    Request.TdiConnection.OptionsLength = (LONG)Message->Control.len;
    return SendRequest(&Transfer, Message->lpBuffers, Message->dwBufferCount);
}

INT
WSPAPI
WSPSendTo(
    SOCKET Handle,
    LPWSABUF Buffers,
    DWORD BufferCount,
    LPDWORD Sent,
    DWORD Flags,
    const SOCKADDR *Name,
    INT NameLength,
    LPWSAOVERLAPPED Overlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine,
    LPWSATHREADID Thread,
    LPINT lpErrno)
{
    WSAMSG Message = { (LPSOCKADDR)Name, NameLength, Buffers, BufferCount };
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    BOOLEAN Connected;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    Connected = Socket->SharedData->State == SocketConnected;
    if (!MsafdIsConnectionless(Socket) || (Connected && (!Name || NameLength <= 0)))
        return WSPSend(Handle, Buffers, BufferCount, Sent, Flags, Overlapped, Routine, Thread, lpErrno);
    if (!Name)
        return MsafdReturn(WSAENOTCONN, lpErrno);
    if (Flags & ~MSG_DONTROUTE)
        return MsafdReturn(WSAEOPNOTSUPP, lpErrno);
    if (Socket->SharedData->SendShutdown)
        return MsafdReturn(WSAESHUTDOWN, lpErrno);
    return MsafdReturn(SendDatagram(Socket, &Message, Sent, Overlapped, Routine), lpErrno);
}

static INT
SendSocketMessage(
    _In_ SOCKET Handle,
    _In_ const WSAMSG *Message,
    _In_ DWORD Flags,
    _Out_opt_ LPDWORD Sent,
    _Inout_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    WSAMSG Copy;

    if (!Socket)
        return WSAENOTSOCK;
    if (MsafdCopy(&Copy, Message, sizeof(Copy)) != NO_ERROR)
        return WSAEFAULT;
    if (!MsafdIsConnectionless(Socket))
        return WSAEINVAL;
    if (!Copy.name != !Copy.namelen || !Copy.Control.buf != !Copy.Control.len)
        return WSAEFAULT;
    if (Flags & ~(MSG_OOB | MSG_DONTROUTE | MSG_PARTIAL))
        return WSAEOPNOTSUPP;
    if (!Copy.name && Socket->SharedData->State != SocketConnected)
        return WSAEINVAL;
    if (Copy.namelen > Socket->HelperData->MaxWSAddressLength)
        return WSAEFAULT;
    return SendDatagram(Socket, &Copy, Sent, Overlapped, Routine);
}

INT
PASCAL
WSPSendMsg(
    SOCKET Handle,
    LPWSAMSG Message,
    DWORD Flags,
    LPDWORD Sent,
    LPWSAOVERLAPPED Overlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    return MsafdReturnLastError(SendSocketMessage(Handle, Message, Flags, Sent, Overlapped, Routine));
}
