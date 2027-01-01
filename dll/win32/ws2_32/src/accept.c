/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waiting for connections, and the sockets that come out of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

INT
WSAAPI
listen(
    _In_ SOCKET s,
    _In_ INT backlog)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPListen(s, backlog, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

/* The provider makes the new socket overlapped or not after the open type of the thread: the listener decides */
static PWSSOCKET
BeginInheritingCall(
    _In_ SOCKET Handle,
    _Out_ PWSTHREAD *Thread,
    _Out_ PDWORD OpenType,
    _Out_ PINT Error)
{
    PWSPROCESS Process;
    PWSSOCKET Socket;

    *Error = WsApiProlog(&Process, Thread);
    if (*Error != NO_ERROR)
        return NULL;

    Socket = WsSockBeginCall(Handle, Error);
    if (Socket)
    {
        *OpenType = (*Thread)->OpenType;
        (*Thread)->OpenType = Socket->Overlapped ? 0 : SO_SYNCHRONOUS_NONALERT;
    }
    return Socket;
}

static VOID
KeepNewSocket(
    _In_ SOCKET NewHandle,
    _In_ SOCKET Handle)
{
    if (NewHandle != INVALID_SOCKET && NewHandle != Handle)
        WsSockAddApiReference(NewHandle);
}

SOCKET
WSAAPI
WSAAccept(
    _In_ SOCKET s,
    _Out_writes_bytes_to_opt_(*addrlen, *addrlen) struct sockaddr *addr,
    _Inout_opt_ LPINT addrlen,
    _In_opt_ LPCONDITIONPROC lpfnCondition,
    _In_opt_ DWORD_PTR dwCallbackData)
{
    SOCKET NewHandle = INVALID_SOCKET;
    PWSTHREAD Thread;
    DWORD OpenType;
    INT Error;
    PWSSOCKET Socket = BeginInheritingCall(s, &Thread, &OpenType, &Error);

    if (Socket)
    {
        NewHandle = Socket->Provider->Service.lpWSPAccept(s, addr, addrlen, lpfnCondition, dwCallbackData, &Error);
        Thread->OpenType = OpenType;
        KeepNewSocket(NewHandle, s);
    }
    WsSockEndCall(Socket, NewHandle == INVALID_SOCKET, Error);
    return NewHandle;
}

SOCKET
WSAAPI
accept(
    _In_ SOCKET s,
    _Out_writes_bytes_to_opt_(*addrlen, *addrlen) struct sockaddr *addr,
    _Inout_opt_ INT *addrlen)
{
    return WSAAccept(s, addr, addrlen, NULL, 0);
}

SOCKET
WSAAPI
WSAJoinLeaf(
    _In_ SOCKET s,
    _In_reads_bytes_(namelen) const struct sockaddr *name,
    _In_ INT namelen,
    _In_opt_ LPWSABUF lpCallerData,
    _Out_opt_ LPWSABUF lpCalleeData,
    _In_opt_ LPQOS lpSQOS,
    _In_opt_ LPQOS lpGQOS,
    _In_ DWORD dwFlags)
{
    SOCKET NewHandle = INVALID_SOCKET;
    PWSTHREAD Thread;
    DWORD OpenType;
    INT Error;
    PWSSOCKET Socket = BeginInheritingCall(s, &Thread, &OpenType, &Error);

    if (Socket)
    {
        NewHandle = Socket->Provider->Service.lpWSPJoinLeaf(s, name, namelen, lpCallerData, lpCalleeData, lpSQOS, lpGQOS,
                                                            dwFlags, &Error);
        Thread->OpenType = OpenType;
        KeepNewSocket(NewHandle, s);
    }
    WsSockEndCall(Socket, NewHandle == INVALID_SOCKET, Error);
    return NewHandle;
}
