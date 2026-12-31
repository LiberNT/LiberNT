/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/recv.c
 * PURPOSE:     Socket Receive Support
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

INT
WSAAPI
WSARecv(
    _In_ SOCKET s,
    _In_reads_(dwBufferCount) LPWSABUF lpBuffers,
    _In_ DWORD dwBufferCount,
    _Out_opt_ LPDWORD lpNumberOfBytesRecvd,
    _Inout_ LPDWORD lpFlags,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    INT Error, Result = SOCKET_ERROR;
    LPWSATHREADID ThreadId;
    PWSSOCKET Socket = WsSockBeginOverlappedCall(s, &ThreadId, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPRecv(s, lpBuffers, dwBufferCount, lpNumberOfBytesRecvd, lpFlags, lpOverlapped,
                                                     lpCompletionRoutine, ThreadId, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
WSARecvFrom(
    _In_ SOCKET s,
    _In_reads_(dwBufferCount) LPWSABUF lpBuffers,
    _In_ DWORD dwBufferCount,
    _Out_opt_ LPDWORD lpNumberOfBytesRecvd,
    _Inout_ LPDWORD lpFlags,
    _Out_writes_bytes_to_opt_(*lpFromlen, *lpFromlen) struct sockaddr *lpFrom,
    _Inout_opt_ LPINT lpFromlen,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    INT Error, Result = SOCKET_ERROR;
    LPWSATHREADID ThreadId;
    PWSSOCKET Socket = WsSockBeginOverlappedCall(s, &ThreadId, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPRecvFrom(s, lpBuffers, dwBufferCount, lpNumberOfBytesRecvd, lpFlags, lpFrom,
                                                         lpFromlen, lpOverlapped, lpCompletionRoutine, ThreadId, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

/* The caller does not get the flags back, so a message with more to come is an error */
static INT
ReturnReceived(
    _In_ INT Result,
    _In_ DWORD Flags,
    _In_ DWORD Received)
{
    if (Result == NO_ERROR && !(Flags & MSG_PARTIAL))
        return (INT)Received;
    if (Result == NO_ERROR)
        SetLastError(WSAEMSGSIZE);
    return SOCKET_ERROR;
}

INT
WSAAPI
recv(
    _In_ SOCKET s,
    _Out_writes_bytes_to_(len, return) CHAR *buf,
    _In_ INT len,
    _In_ INT flags)
{
    WSABUF Buffer = { len, buf };
    DWORD Received = 0, Flags = flags;
    INT Result = WSARecv(s, &Buffer, 1, &Received, &Flags, NULL, NULL);

    return ReturnReceived(Result, Flags, Received);
}

INT
WSAAPI
recvfrom(
    _In_ SOCKET s,
    _Out_writes_bytes_to_(len, return) CHAR *buf,
    _In_ INT len,
    _In_ INT flags,
    _Out_writes_bytes_to_opt_(*fromlen, *fromlen) struct sockaddr *from,
    _Inout_opt_ INT *fromlen)
{
    WSABUF Buffer = { len, buf };
    DWORD Received = 0, Flags = flags;
    INT Result = WSARecvFrom(s, &Buffer, 1, &Received, &Flags, from, fromlen, NULL, NULL);

    return ReturnReceived(Result, Flags, Received);
}

INT
WSAAPI
WSARecvDisconnect(
    _In_ SOCKET s,
    _Out_opt_ LPWSABUF lpInboundDisconnectData)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPRecvDisconnect(s, lpInboundDisconnectData, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
