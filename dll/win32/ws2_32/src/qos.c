/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock 2 API
 * FILE:        dll/win32/ws2_32/src/qos.c
 * PURPOSE:     QoS Support
 * PROGRAMMER:  Alex Ionescu (alex@relsoft.net)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

/* The provider answers TRUE for success, and then the last error stays as the provider left it */
BOOL
WSAAPI
WSAGetQOSByName(
    _In_ SOCKET s,
    _Inout_ LPWSABUF lpQOSName,
    _Out_ LPQOS lpQOS)
{
    INT Error;
    BOOL Result = FALSE;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);

    if (Socket)
        Result = Socket->Provider->Service.lpWSPGetQOSByName(s, lpQOSName, lpQOS, &Error);
    if (!Result)
        WsSockEndCall(Socket, TRUE, Error);
    else
        WsSockDereference(Socket);
    return Result;
}
