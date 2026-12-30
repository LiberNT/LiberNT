/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The frame of every call that a socket's provider answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

PWSSOCKET
WsSockBeginCall(
    _In_ SOCKET Handle,
    _Out_ PINT Error)
{
    PWSSOCKET Socket;

    *Error = WsQuickProlog();
    if (*Error != NO_ERROR)
        return NULL;

    Socket = WsSockGetSocket(Handle);
    if (!Socket)
        *Error = WSAENOTSOCK;
    return Socket;
}

INT
WsSockEndCall(
    _In_opt_ PWSSOCKET Socket,
    _In_ BOOL Failed,
    _In_ INT Error)
{
    if (Socket)
        WsSockDereference(Socket);
    if (!Failed)
        Error = NO_ERROR;
    else if (Error == NO_ERROR)
        Error = WSASYSCALLFAILURE;
    SetLastError(Error);
    return Failed ? SOCKET_ERROR : NO_ERROR;
}
