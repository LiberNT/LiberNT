/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Event objects and the network events of a socket
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

WSAEVENT
WSAAPI
WSACreateEvent(VOID)
{
    return CreateEventW(NULL, TRUE, FALSE, NULL);
}

/* A handle that is not open raises an exception in a process with a debugger */
BOOL
WSAAPI
WSACloseEvent(
    _In_ WSAEVENT hEvent)
{
    BOOL Closed;

    _SEH2_TRY
    {
        Closed = CloseHandle(hEvent);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Closed = FALSE;
    }
    _SEH2_END;
    if (!Closed)
        SetLastError(WSA_INVALID_HANDLE);
    return Closed;
}

BOOL
WSAAPI
WSASetEvent(
    _In_ WSAEVENT hEvent)
{
    return SetEvent(hEvent);
}

BOOL
WSAAPI
WSAResetEvent(
    _In_ WSAEVENT hEvent)
{
    return ResetEvent(hEvent);
}

DWORD
WSAAPI
WSAWaitForMultipleEvents(
    _In_ DWORD cEvents,
    _In_reads_(cEvents) const WSAEVENT *lphEvents,
    _In_ BOOL fWaitAll,
    _In_ DWORD dwTimeout,
    _In_ BOOL fAlertable)
{
    return WaitForMultipleObjectsEx(cEvents, lphEvents, fWaitAll, dwTimeout, fAlertable);
}

INT
WSAAPI
WSAEnumNetworkEvents(
    _In_ SOCKET s,
    _In_opt_ WSAEVENT hEventObject,
    _Out_ LPWSANETWORKEVENTS lpNetworkEvents)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPEnumNetworkEvents(s, hEventObject, lpNetworkEvents, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
