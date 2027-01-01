/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connecting a socket, and ending the connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

INT
WSAAPI
WSAConnect(
    _In_ SOCKET s,
    _In_reads_bytes_(namelen) const struct sockaddr *name,
    _In_ INT namelen,
    _In_opt_ LPWSABUF lpCallerData,
    _Out_opt_ LPWSABUF lpCalleeData,
    _In_opt_ LPQOS lpSQOS,
    _In_opt_ LPQOS lpGQOS)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPConnect(s, name, namelen, lpCallerData, lpCalleeData, lpSQOS, lpGQOS, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
connect(
    _In_ SOCKET s,
    _In_reads_bytes_(namelen) const struct sockaddr *name,
    _In_ INT namelen)
{
    INT Error, Result = WSAConnect(s, name, namelen, NULL, NULL, NULL, NULL);
    PWSPROCESS Process = WsGetProcess();

    if (Result == NO_ERROR)
        return NO_ERROR;

    /* An unreachable host may only need a dialled line; if the second attempt fails too, the first error counts */
    Error = GetLastError();
    if ((Error == WSAEHOSTUNREACH || Error == WSAENETUNREACH) && WSAttemptAutodialAddr(name, namelen)
        && WSAConnect(s, name, namelen, NULL, NULL, NULL, NULL) == NO_ERROR)
    {
        return NO_ERROR;
    }

    /* Version 1.1 has no error for a connection attempt that is still going on */
    if (Error == WSAEALREADY && Process && LOBYTE(Process->Version) == 1)
        Error = WSAEINVAL;
    SetLastError(Error);
    return SOCKET_ERROR;
}

INT
WSAAPI
shutdown(
    _In_ SOCKET s,
    _In_ INT how)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPShutdown(s, how, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
