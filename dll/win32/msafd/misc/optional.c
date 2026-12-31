/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls that a provider need not support: cancelling, quality of service and multipoint sessions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"

INT
WSPAPI
WSPCancelBlockingCall(
    _Out_ LPINT lpErrno)
{
    /* TODO: the call that blocks the thread is not cancelled */
    UNREFERENCED_PARAMETER(lpErrno);
    return 0;
}

BOOL
WSPAPI
WSPGetQOSByName(
    _In_ SOCKET s,
    _Inout_ LPWSABUF lpQOSName,
    _Out_ LPQOS lpQOS,
    _Out_ LPINT lpErrno)
{
    DWORD Returned;

    /* TODO: SIO_GET_QOS is left to the protocol helper, and none supports it */
    UNREFERENCED_PARAMETER(lpQOSName);
    return WSPIoctl(s, SIO_GET_QOS, NULL, 0, lpQOS, sizeof(*lpQOS), &Returned, NULL, NULL, NULL, lpErrno) == NO_ERROR;
}

SOCKET
WSPAPI
WSPJoinLeaf(
    _In_ SOCKET s,
    _In_ CONST SOCKADDR *name,
    _In_ INT namelen,
    _In_ LPWSABUF lpCallerData,
    _Out_ LPWSABUF lpCalleeData,
    _In_ LPQOS lpSQOS,
    _In_ LPQOS lpGQOS,
    _In_ DWORD dwFlags,
    _Out_ LPINT lpErrno)
{
    UNREFERENCED_PARAMETER(name);
    UNREFERENCED_PARAMETER(namelen);
    UNREFERENCED_PARAMETER(lpCallerData);
    UNREFERENCED_PARAMETER(lpCalleeData);
    UNREFERENCED_PARAMETER(lpSQOS);
    UNREFERENCED_PARAMETER(lpGQOS);
    UNREFERENCED_PARAMETER(dwFlags);

    /* TODO: a protocol helper that can join a leaf is not asked */
    *lpErrno = GetSocketStructure(s) ? WSAEINVAL : WSAENOTSOCK;
    return INVALID_SOCKET;
}
