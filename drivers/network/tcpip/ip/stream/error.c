/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream error translation and terminal queue completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"

NTSTATUS
TCPTranslateError(INT8 Error)
{
    switch (Error)
    {
        case ERR_OK: return STATUS_SUCCESS;
        case ERR_MEM: return STATUS_INSUFFICIENT_RESOURCES;
        case ERR_BUF: return STATUS_BUFFER_TOO_SMALL;
        case ERR_TIMEOUT: return STATUS_IO_TIMEOUT;
        case ERR_RTE: return STATUS_NETWORK_UNREACHABLE;
        case ERR_WOULDBLOCK:
        case ERR_INPROGRESS: return STATUS_PENDING;
        case ERR_USE: return STATUS_ADDRESS_ALREADY_EXISTS;
        case ERR_ISCONN: return STATUS_CONNECTION_ACTIVE;
        case ERR_ALREADY: return STATUS_DEVICE_BUSY;
        case ERR_CONN: return STATUS_CONNECTION_INVALID;
        case ERR_RST: return STATUS_CONNECTION_RESET;
        case ERR_ABRT: return STATUS_CONNECTION_ABORTED;
        case ERR_CLSD: return STATUS_FILE_CLOSED;
        case ERR_IF: return STATUS_UNEXPECTED_NETWORK_ERROR;
        default: return STATUS_INVALID_PARAMETER;
    }
}

VOID
TCPFinEventHandler(PVOID Context, err_t Error)
{
    PCONNECTION_ENDPOINT Connection = Context;
    NTSTATUS Status, ConnectStatus;

    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return;
    LockObject(Connection);
    Status = TCPTranslateError(Error);
    if (Error == ERR_RST)
    {
        /* After its orderly close the peer has nothing left to reset: it refuses what this side still sent */
        if (Connection->ReceiveShutdown && Connection->ReceiveShutdownStatus == STATUS_SUCCESS)
            Status = Connection->ReceiveShutdownStatus = STATUS_CONNECTION_ABORTED;
        ASSERT(Connection->ResetStatus == STATUS_SUCCESS);
        Connection->ResetStatus = Status;
        StreamClearInput(Connection);
    }
    ConnectStatus = Status;
    if (Error == ERR_RST)
        ConnectStatus = STATUS_CONNECTION_REFUSED;
    else if (Error == ERR_ABRT && !Connection->ReceiveShutdown)
        ConnectStatus = STATUS_IO_TIMEOUT;
    Connection->SocketContext = NULL;
    Connection->SendShutdown = TRUE;
    if (!Connection->ReceiveShutdown)
    {
        Connection->ReceiveShutdown = TRUE;
        if (Error == ERR_CLSD)
            Connection->ReceiveShutdownStatus = STATUS_SUCCESS;
        else if (Error == ERR_ABRT)
            Connection->ReceiveShutdownStatus = STATUS_LOCAL_DISCONNECT;
        else
            Connection->ReceiveShutdownStatus = Status;
    }
    StreamFlush(&Connection->ConnectRequest, ConnectStatus);
    StreamFlush(&Connection->SendRequest, Status);
    StreamFlush(&Connection->ShutdownRequest, Error == ERR_CLSD ? STATUS_SUCCESS : Status);
    TCPRecvEventHandler(Connection);
    UnlockObject(Connection);
}
