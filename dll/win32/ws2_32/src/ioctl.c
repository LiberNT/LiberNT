/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/ioctl.c
 * PURPOSE:     Socket I/O Control Code support.
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

/* TODO: the codes 0x9800012D and 0x9800012E, which hand a socket to another process; the provider refuses them */
INT
WSAAPI
WSAIoctl(
    _In_ SOCKET s,
    _In_ DWORD dwIoControlCode,
    _In_reads_bytes_opt_(cbInBuffer) LPVOID lpvInBuffer,
    _In_ DWORD cbInBuffer,
    _Out_writes_bytes_to_opt_(cbOutBuffer, *lpcbBytesReturned) LPVOID lpvOutBuffer,
    _In_ DWORD cbOutBuffer,
    _Out_ LPDWORD lpcbBytesReturned,
    _Inout_opt_ LPWSAOVERLAPPED lpOverlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    INT Error, Result = SOCKET_ERROR;
    LPWSATHREADID ThreadId;
    PWSSOCKET Socket = WsSockBeginOverlappedCall(s, &ThreadId, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPIoctl(s, dwIoControlCode, lpvInBuffer, cbInBuffer, lpvOutBuffer, cbOutBuffer,
                                                      lpcbBytesReturned, lpOverlapped, lpCompletionRoutine, ThreadId, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
ioctlsocket(
    _In_ SOCKET s,
    _In_ LONG cmd,
    _Inout_ ULONG *argp)
{
    DWORD Returned;

    return WSAIoctl(s, cmd, argp, sizeof(*argp), argp, sizeof(*argp), &Returned, NULL, NULL);
}
