/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The frame of every call that a socket's provider answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

static PWSSOCKET
HoldSocket(
    _In_ SOCKET Handle,
    _Inout_ PINT Error)
{
    PWSSOCKET Socket;

    if (*Error != NO_ERROR)
        return NULL;

    Socket = WsSockGetSocket(Handle);
    if (!Socket)
        *Error = WSAENOTSOCK;
    return Socket;
}

PWSSOCKET
WsSockBeginCall(
    _In_ SOCKET Handle,
    _Out_ PINT Error)
{
    *Error = WsQuickProlog();
    return HoldSocket(Handle, Error);
}

PWSSOCKET
WsSockBeginOverlappedCall(
    _In_ SOCKET Handle,
    _Out_ LPWSATHREADID *ThreadId,
    _Out_ PINT Error)
{
    *Error = WsQuickPrologTid(ThreadId);
    return HoldSocket(Handle, Error);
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
