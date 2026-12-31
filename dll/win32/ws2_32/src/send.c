/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/send.c
 * PURPOSE:     Socket Sending Support.
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"
#include <mswsock.h>

INT
WSAAPI
WSASend(
    _In_ SOCKET s,
    _In_reads_(dwBufferCount) LPWSABUF lpBuffers,
    _In_ DWORD dwBufferCount,
    _Out_opt_ LPDWORD lpNumberOfBytesSent,
    _In_ DWORD dwFlags,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    INT Error, Result = SOCKET_ERROR;
    LPWSATHREADID ThreadId;
    PWSSOCKET Socket = WsSockBeginOverlappedCall(s, &ThreadId, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPSend(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags, lpOverlapped,
                                                     lpCompletionRoutine, ThreadId, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
WSASendTo(
    _In_ SOCKET s,
    _In_reads_(dwBufferCount) LPWSABUF lpBuffers,
    _In_ DWORD dwBufferCount,
    _Out_opt_ LPDWORD lpNumberOfBytesSent,
    _In_ DWORD dwFlags,
    _In_reads_bytes_opt_(iToLen) const struct sockaddr *lpTo,
    _In_ INT iToLen,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    INT Error, Result = SOCKET_ERROR;
    LPWSATHREADID ThreadId;
    PWSSOCKET Socket = WsSockBeginOverlappedCall(s, &ThreadId, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPSendTo(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags, lpTo, iToLen,
                                                       lpOverlapped, lpCompletionRoutine, ThreadId, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
send(
    _In_ SOCKET s,
    _In_reads_bytes_(len) const CHAR *buf,
    _In_ INT len,
    _In_ INT flags)
{
    WSABUF Buffer = { len, (PCHAR)buf };
    DWORD Sent = 0;

    return WSASend(s, &Buffer, 1, &Sent, flags, NULL, NULL) == NO_ERROR ? (INT)Sent : SOCKET_ERROR;
}

INT
WSAAPI
sendto(
    _In_ SOCKET s,
    _In_reads_bytes_(len) const CHAR *buf,
    _In_ INT len,
    _In_ INT flags,
    _In_reads_bytes_opt_(tolen) const struct sockaddr *to,
    _In_ INT tolen)
{
    WSABUF Buffer = { len, (PCHAR)buf };
    DWORD Sent = 0;

    return WSASendTo(s, &Buffer, 1, &Sent, flags, to, tolen, NULL, NULL) == NO_ERROR ? (INT)Sent : SOCKET_ERROR;
}

INT
WSAAPI
WSASendDisconnect(
    _In_ SOCKET s,
    _In_opt_ LPWSABUF lpOutboundDisconnectData)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPSendDisconnect(s, lpOutboundDisconnectData, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

/* A message goes to the lowest provider: one above it may not know this code. Its answer is the error of the message */
INT
WSAAPI
WSASendMsg(
    _In_ SOCKET Handle,
    _In_ LPWSAMSG lpMsg,
    _In_ DWORD dwFlags,
    _Out_opt_ LPDWORD lpNumberOfBytesSent,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    WSASENDMSG Message = { lpMsg, dwFlags, lpNumberOfBytesSent, lpOverlapped, lpCompletionRoutine };
    INT Error = WsQuickProlog();
    DWORD Returned;
    SOCKET Base;

    if (Error == NO_ERROR && !Handle)
        Error = WSAEINVAL;
    if (Error == NO_ERROR &&
        (WSAIoctl(Handle, SIO_BSP_HANDLE, NULL, 0, &Base, sizeof(Base), &Returned, NULL, NULL) != NO_ERROR ||
         WSAIoctl(Base, SIO_EXT_SENDMSG, &Message, sizeof(Message), &Error, sizeof(Error), &Returned, NULL, NULL) != NO_ERROR))
        Error = GetLastError();
    return WsSockEndCall(NULL, Error != NO_ERROR, Error);
}
