/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/select.c
 * PURPOSE:     Socket Select Support
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

INT
WSPAPI
__WSAFDIsSet(
    _In_ SOCKET s,
    _In_ fd_set *set)
{
    u_int Index;

    for (Index = 0; Index < set->fd_count; Index++)
    {
        if (set->fd_array[Index] == s)
            return TRUE;
    }
    return FALSE;
}

INT
WSPAPI
WPUFDIsSet(
    _In_ SOCKET s,
    _In_ fd_set *set)
{
    return __WSAFDIsSet(s, set);
}

/* The provider of the first socket answers for all of them */
static INT
FindFirstSocket(
    _In_opt_ const fd_set *ReadSet,
    _In_opt_ const fd_set *WriteSet,
    _In_opt_ const fd_set *ExceptSet,
    _Out_ SOCKET *Handle)
{
    const fd_set *Sets[] = { ReadSet, WriteSet, ExceptSet };
    INT Error = WSAEINVAL;
    ULONG Index;

    _SEH2_TRY
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Sets) && Error != NO_ERROR; Index++)
        {
            if (Sets[Index] && Sets[Index]->fd_count)
            {
                *Handle = Sets[Index]->fd_array[0];
                Error = NO_ERROR;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

INT
WSAAPI
select(
    _In_ INT nfds,
    _Inout_opt_ fd_set *readfds,
    _Inout_opt_ fd_set *writefds,
    _Inout_opt_ fd_set *exceptfds,
    _In_opt_ const struct timeval *timeout)
{
    INT Error = WsQuickProlog(), Count = SOCKET_ERROR;
    PWSSOCKET Socket = NULL;
    SOCKET Handle;

    if (Error == NO_ERROR)
        Error = FindFirstSocket(readfds, writefds, exceptfds, &Handle);
    if (Error == NO_ERROR)
        Socket = WsSockBeginCall(Handle, &Error);
    if (Socket)
        Count = Socket->Provider->Service.lpWSPSelect(nfds, readfds, writefds, exceptfds, (struct timeval *)timeout, &Error);
    return WsSockEndCall(Socket, Count == SOCKET_ERROR, Error) == NO_ERROR ? Count : SOCKET_ERROR;
}

INT
WSAAPI
WSAAsyncSelect(
    _In_ SOCKET s,
    _In_ HWND hWnd,
    _In_ u_int wMsg,
    _In_ LONG lEvent)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPAsyncSelect(s, hWnd, wMsg, lEvent, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
WSAEventSelect(
    _In_ SOCKET s,
    _In_opt_ WSAEVENT hEventObject,
    _In_ LONG lNetworkEvents)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPEventSelect(s, hEventObject, lNetworkEvents, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
