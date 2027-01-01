/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The local address of a socket and the address of its peer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

/* A bad name raises an exception in the provider that the caller gets to see */
INT
WSAAPI
bind(
    _In_ SOCKET s,
    _In_reads_bytes_(namelen) const struct sockaddr *name,
    _In_ INT namelen)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (!Socket)
        return WsSockEndCall(NULL, TRUE, Error);

    _SEH2_TRY
    {
        Result = Socket->Provider->Service.lpWSPBind(s, name, namelen, &Error);
    }
    _SEH2_FINALLY
    {
        WsSockDereference(Socket);
    }
    _SEH2_END;
    return WsSockEndCall(NULL, Result != NO_ERROR, Error);
}

INT
WSAAPI
getsockname(
    _In_ SOCKET s,
    _Out_writes_bytes_to_(*namelen, *namelen) struct sockaddr *name,
    _Inout_ INT *namelen)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPGetSockName(s, name, namelen, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
getpeername(
    _In_ SOCKET s,
    _Out_writes_bytes_to_(*namelen, *namelen) struct sockaddr *name,
    _Inout_ INT *namelen)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPGetPeerName(s, name, namelen, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
