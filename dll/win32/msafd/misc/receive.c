/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receiving data, datagrams with their sender, and messages with their control data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

#define RECEIVE_FLAGS (MSG_OOB | MSG_PEEK | MSG_WAITALL | MSG_PUSH_IMMEDIATE | MSG_PARTIAL)

static ULONG
TdiReceiveFlags(
    _In_ DWORD Flags)
{
    ULONG TdiFlags = Flags & MSG_OOB ? TDI_RECEIVE_EXPEDITED : TDI_RECEIVE_NORMAL;

    if (Flags & MSG_PEEK)
        TdiFlags |= TDI_RECEIVE_PEEK;
    if (Flags & MSG_PARTIAL)
        TdiFlags |= TDI_RECEIVE_PARTIAL;
    return TdiFlags;
}

/* What the driver of Windows refuses: the flags of the application are cleared then, as after any receive */
static INT
CheckReceiveState(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ DWORD Flags)
{
    PSOCK_SHARED_INFO Shared = Socket->SharedData;

    if ((Flags & MSG_OOB) && Shared->OobInline)
        return WSAEINVAL;
    if (MsafdIsConnectionless(Socket) && Shared->State == SocketOpen)
        return WSAEINVAL;
    if (MsafdIsConnectionless(Socket) && (Flags & MSG_OOB))
        return WSAEOPNOTSUPP;
    if ((Flags & MSG_WAITALL)
        && (Shared->NonBlocking || (Shared->ServiceFlags1 & (XP1_CONNECTIONLESS | XP1_MESSAGE_ORIENTED))))
        return WSAEOPNOTSUPP;
    return NO_ERROR;
}

static INT
ReceiveRequest(
    _Inout_ PMSAFD_TRANSFER Transfer,
    _In_ LONG Event)
{
    INT Error;

    Transfer->Timeout = Transfer->Socket->SharedData->RecvTimeout;
    Error = MsafdTransfer(Transfer);
    SockReenableAsyncSelectEvent(Transfer->Socket, Event);
    return Error;
}

INT
WSPAPI
WSPRecv(
    SOCKET Handle,
    LPWSABUF Buffers,
    DWORD BufferCount,
    LPDWORD Received,
    LPDWORD Flags,
    LPWSAOVERLAPPED Overlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine,
    LPWSATHREADID Thread,
    LPINT lpErrno)
{
    static const DWORD NoFlags = 0;
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    AFD_RECV_INFO Request = { (PAFD_WSABUF)Buffers, BufferCount };
    MSAFD_TRANSFER Transfer = { Socket, IOCTL_AFD_RECV, &Request, sizeof(Request), 0, Received, Flags, Overlapped, Routine };
    DWORD Wanted;
    INT Error;

    UNREFERENCED_PARAMETER(Thread);
    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (MsafdCopy(&Wanted, Flags, sizeof(Wanted)) != NO_ERROR)
        return MsafdReturn(WSAEFAULT, lpErrno);
    if ((Wanted & ~RECEIVE_FLAGS) || ((Wanted & MSG_WAITALL) && Wanted != MSG_WAITALL))
        return MsafdReturn(WSAEOPNOTSUPP, lpErrno);
    Error = CheckReceiveState(Socket, Wanted);
    if (Error != NO_ERROR)
    {
        MsafdCopy(Flags, &NoFlags, sizeof(NoFlags));
        return MsafdReturn(Error, lpErrno);
    }

    Request.AfdFlags = MsafdTransferFlags(Socket, Overlapped, Routine) | (Wanted & MSG_WAITALL ? AFD_WAITALL : 0);
    Request.TdiFlags = TdiReceiveFlags(Wanted);
    return MsafdReturn(ReceiveRequest(&Transfer, Wanted & MSG_OOB ? FD_OOB : FD_READ), lpErrno);
}

INT
WSPAPI
WSPRecvFrom(
    SOCKET Handle,
    LPWSABUF Buffers,
    DWORD BufferCount,
    LPDWORD Received,
    LPDWORD Flags,
    LPSOCKADDR Name,
    LPINT NameLength,
    LPWSAOVERLAPPED Overlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine,
    LPWSATHREADID Thread,
    LPINT lpErrno)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    AFD_RECV_INFO_UDP Request = { (PAFD_WSABUF)Buffers, BufferCount };
    MSAFD_TRANSFER Transfer = { Socket, IOCTL_AFD_RECV_DATAGRAM, &Request, sizeof(Request), 0, Received, Flags, Overlapped, Routine };
    DWORD Wanted;
    INT Room;

    if (!Socket)
        return MsafdReturn(WSAENOTSOCK, lpErrno);
    if (Socket->SharedData->State == SocketOpen)
        return MsafdReturn(WSAEINVAL, lpErrno);
    if (!MsafdIsConnectionless(Socket) || (!Name && !NameLength))
        return WSPRecv(Handle, Buffers, BufferCount, Received, Flags, Overlapped, Routine, Thread, lpErrno);
    if (Socket->SharedData->ReceiveShutdown)
        return MsafdReturn(WSAESHUTDOWN, lpErrno);
    if (!Name || MsafdCopy(&Room, NameLength, sizeof(Room)) != NO_ERROR || MsafdCopy(&Wanted, Flags, sizeof(Wanted)) != NO_ERROR)
        return MsafdReturn(WSAEFAULT, lpErrno);
    if (Wanted & ~(MSG_PEEK | MSG_PARTIAL))
        return MsafdReturn(WSAEOPNOTSUPP, lpErrno);
    if (Room < Socket->HelperData->MinWSAddressLength)
        return MsafdReturn(WSAEFAULT, lpErrno);

    Request.AfdFlags = MsafdTransferFlags(Socket, Overlapped, Routine);
    Request.TdiFlags = TdiReceiveFlags(Wanted);
    Request.Address = Name;
    Request.AddressLength = NameLength;
    return MsafdReturn(ReceiveRequest(&Transfer, FD_READ), lpErrno);
}

static INT
ReceiveMessage(
    _In_ SOCKET Handle,
    _Inout_ LPWSAMSG Message,
    _Out_opt_ LPDWORD Received,
    _Inout_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    PSOCKET_INFORMATION Socket = GetSocketStructure(Handle);
    AFD_RECV_MSG_INFO Request = { { NULL } };
    MSAFD_TRANSFER Transfer = { Socket, IOCTL_AFD_RECV_DATAGRAM, &Request, sizeof(Request), 0, Received, NULL, Overlapped, Routine };
    WSAMSG Copy;

    if (!Socket)
        return WSAENOTSOCK;
    if (MsafdCopy(&Copy, Message, sizeof(Copy)) != NO_ERROR)
        return WSAEFAULT;
    if (!MsafdIsConnectionless(Socket) || Socket->SharedData->State == SocketOpen)
        return WSAEINVAL;
    if (!Copy.name != !Copy.namelen || !Copy.Control.buf != !Copy.Control.len)
        return WSAEFAULT;
    if (Copy.dwFlags & ~MSG_PEEK)
        return WSAEOPNOTSUPP;

    Request.Datagram.BufferArray = (PAFD_WSABUF)Copy.lpBuffers;
    Request.Datagram.BufferCount = Copy.dwBufferCount;
    Request.Datagram.AfdFlags = MsafdTransferFlags(Socket, Overlapped, Routine);
    Request.Datagram.TdiFlags = TdiReceiveFlags(Copy.dwFlags);
    Request.Datagram.Address = Copy.name;
    Request.Datagram.AddressLength = Copy.name ? &Message->namelen : NULL;
    Request.ControlBuffer = Copy.Control.buf;
    Request.ControlLength = &Message->Control.len;
    Request.MsgFlags = &Message->dwFlags;
    return ReceiveRequest(&Transfer, FD_READ);
}

INT
PASCAL
WSPRecvMsg(
    SOCKET Handle,
    LPWSAMSG Message,
    LPDWORD Received,
    LPWSAOVERLAPPED Overlapped,
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    return MsafdReturnLastError(ReceiveMessage(Handle, Message, Received, Overlapped, Routine));
}
