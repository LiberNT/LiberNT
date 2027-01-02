/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Winsock status translation and shutdown completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <msafd.h>
#include "error.h"

extern CRITICAL_SECTION SocketListLock;

INT
MsafdCompletionError(_In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_SUCCESS:
        case STATUS_RECEIVE_EXPEDITED:
        case STATUS_RECEIVE_PARTIAL:
        case STATUS_RECEIVE_PARTIAL_EXPEDITED:
        case STATUS_TIMEOUT:
            return NO_ERROR;
        case STATUS_PENDING:
            return WSA_IO_PENDING;
        case STATUS_ACCESS_DENIED:
            return WSAEACCES;
        case STATUS_ACCESS_VIOLATION:
        case STATUS_BUFFER_TOO_SMALL:
            return WSAEFAULT;
        case STATUS_ADDRESS_ALREADY_EXISTS:
            return WSAEADDRINUSE;
        case STATUS_BUFFER_OVERFLOW:
        case STATUS_INVALID_BUFFER_SIZE:
            return WSAEMSGSIZE;
        case STATUS_CANCELLED:
            return WSA_OPERATION_ABORTED;
        case STATUS_CONNECTION_ABORTED:
        case STATUS_LOCAL_DISCONNECT:
            return WSAECONNABORTED;
        case STATUS_CONNECTION_ACTIVE:
            return WSAEISCONN;
        case STATUS_CONNECTION_REFUSED:
        case STATUS_REMOTE_NOT_LISTENING:
            return WSAECONNREFUSED;
        case STATUS_CONNECTION_RESET:
        case STATUS_PORT_UNREACHABLE:
        case STATUS_REMOTE_DISCONNECT:
            return WSAECONNRESET;
        case STATUS_GRACEFUL_DISCONNECT:
            return WSAEDISCON;
        case STATUS_HOST_DOWN:
            return WSAEHOSTDOWN;
        case STATUS_HOST_UNREACHABLE:
            return WSAEHOSTUNREACH;
        case STATUS_INSUFFICIENT_RESOURCES:
        case STATUS_NO_MEMORY:
            return WSAENOBUFS;
        case STATUS_INVALID_ADDRESS:
            return WSAEADDRNOTAVAIL;
        case STATUS_INVALID_CONNECTION:
            return WSAENOTCONN;
        case STATUS_INVALID_HANDLE:
        case STATUS_OBJECT_TYPE_MISMATCH:
            return WSAENOTSOCK;
        case STATUS_IO_TIMEOUT:
            return WSAETIMEDOUT;
        case STATUS_NETWORK_UNREACHABLE:
            return WSAENETUNREACH;
        case STATUS_NOT_IMPLEMENTED:
        case STATUS_NOT_SUPPORTED:
            return WSAEOPNOTSUPP;
        case STATUS_NO_SUCH_DEVICE:
        case STATUS_UNEXPECTED_NETWORK_ERROR:
            return WSAENETDOWN;
        case STATUS_PROTOCOL_NOT_SUPPORTED:
            return WSAEAFNOSUPPORT;
        case STATUS_ADDRESS_ALREADY_ASSOCIATED:
        case STATUS_CANT_WAIT:
        case STATUS_CONNECTION_INVALID:
        case STATUS_DATA_ERROR:
        case STATUS_DEVICE_BUSY:
        case STATUS_EA_LIST_INCONSISTENT:
        case STATUS_END_OF_FILE:
        case STATUS_FILE_CLOSED:
        case STATUS_INFO_LENGTH_MISMATCH:
        case STATUS_INVALID_DEVICE_REQUEST:
        case STATUS_INVALID_DEVICE_STATE:
        case STATUS_INVALID_EA_NAME:
        case STATUS_INVALID_INFO_CLASS:
        case STATUS_INVALID_PARAMETER:
        case STATUS_INVALID_USER_BUFFER:
        case STATUS_NONEXISTENT_EA_ENTRY:
        case STATUS_UNSUCCESSFUL:
            return WSAEINVAL;
        default:
            ERR("MSAFD: Unhandled NTSTATUS value: 0x%x\n", Status);
            return WSAENETDOWN;
    }
}

INT
TranslateNtStatusError(NTSTATUS Status)
{
    /* AFD uses these statuses to signal synchronous socket conditions. */
    switch (Status)
    {
        case STATUS_CANT_WAIT:
            return WSAEWOULDBLOCK;
        case STATUS_TIMEOUT:
            return WSAETIMEDOUT;
        case STATUS_CANCELLED:
            return WSAEINTR;
        case STATUS_FILE_CLOSED:
            return WSAECONNRESET;
        case STATUS_END_OF_FILE:
            return WSAESHUTDOWN;
        case STATUS_BUFFER_TOO_SMALL:
            return WSAEMSGSIZE;
        default:
            return MsafdCompletionError(Status);
    }
}

INT
MsafdRoutineError(_In_ NTSTATUS Status)
{
    return Status == STATUS_CANCELLED ? WSA_OPERATION_ABORTED : TranslateNtStatusError(Status);
}

ULONG
MsafdDisconnectType(_In_ INT How)
{
    switch (How)
    {
        case SD_RECEIVE:
            return AFD_DISCONNECT_RECV;
        case SD_SEND:
            return AFD_DISCONNECT_SEND;
        case SD_BOTH:
            return AFD_DISCONNECT_RECV | AFD_DISCONNECT_SEND;
        default:
            return 0;
    }
}

VOID
MsafdRecordShutdown(
    _Inout_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Type,
    _In_ NTSTATUS Status)
{
    if (Status != STATUS_SUCCESS)
        return;

    EnterCriticalSection(&SocketListLock);
    if (Type & AFD_DISCONNECT_RECV)
        Socket->SharedData->ReceiveShutdown = TRUE;
    if (Type & AFD_DISCONNECT_SEND)
        Socket->SharedData->SendShutdown = TRUE;
    Socket->SharedData->SocketLastError = NO_ERROR;
    LeaveCriticalSection(&SocketListLock);
}
