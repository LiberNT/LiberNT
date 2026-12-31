/*
 * PROJECT:     LiberNT Winsock helper for TCP/IP
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the helper keeps for a socket, and what its files share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _WSHTCPIP_H_
#define _WSHTCPIP_H_

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#include <stdarg.h>

#include <windef.h>
#include <winbase.h>
#include <wsahelp.h>
#include <tdiinfo.h>
#include <tcpioctl.h>
#include <tdilib.h>
#include <ws2tcpip.h>
#include <rtlfuncs.h>
#include <mstcpip.h>

#define MAX_SOCKET_OPTIONS 56

typedef enum _SOCKET_STATE
{
    SocketStateCreated,
    SocketStateBound
} SOCKET_STATE;

/* What the transport gets when the socket is bound */
typedef struct _QUEUED_REQUEST
{
    PTCP_REQUEST_SET_INFORMATION_EX Info;
    struct _QUEUED_REQUEST *Next;
} QUEUED_REQUEST, *PQUEUED_REQUEST;

typedef struct _SOCKET_CONTEXT
{
    INT AddressFamily;
    INT SocketType;
    INT Protocol;
    DWORD AddrFileEntityType;
    DWORD AddrFileInstance;
    SOCKET_STATE SocketState;
    PQUEUED_REQUEST RequestQueue;
    HANDLE MembershipHandle;
    /* A socket for both families keeps the IP options of each apart: IPv4 first, then IPv6 */
    ULONG Values[2][MAX_SOCKET_OPTIONS];
    BOOLEAN FragmentRuleSet[2];
} SOCKET_CONTEXT, *PSOCKET_CONTEXT;

INT
WSHIoctl_GetInterfaceList(
    _Out_writes_bytes_(OutputBufferLength) LPVOID OutputBuffer,
    _In_ DWORD OutputBufferLength,
    _Out_ LPDWORD NumberOfBytesReturned,
    _Out_ LPBOOL NeedsCompletion);

#endif /* _WSHTCPIP_H_ */
