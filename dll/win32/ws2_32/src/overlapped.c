/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The result of an overlapped call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

BOOL
WSAAPI
WSAGetOverlappedResult(
    _In_ SOCKET s,
    _In_ LPWSAOVERLAPPED lpOverlapped,
    _Out_ LPDWORD lpcbTransfer,
    _In_ BOOL fWait,
    _Out_ LPDWORD lpdwFlags)
{
    PWSSOCKET Socket;
    BOOL Done = FALSE;
    INT Error;

    Socket = WsSockBeginCall(s, &Error);
    if (Socket)
        Done = Socket->Provider->Service.lpWSPGetOverlappedResult(s, lpOverlapped, lpcbTransfer, fWait, lpdwFlags, &Error);
    return WsSockEndCall(Socket, !Done, Error) == NO_ERROR;
}
