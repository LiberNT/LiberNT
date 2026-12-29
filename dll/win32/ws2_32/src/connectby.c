/*
 * PROJECT:     LiberNT WinSock 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connects a socket to the first address of a list or host name that accepts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ws2_32.h>

#include <ws2tcpip.h>
#include <mswsock.h>

#define NDEBUG
#include <debug.h>

typedef struct _WS_CONNECT_TARGET
{
    INT Family;
    INT SocketType;
    BOOL V6Only;
} WS_CONNECT_TARGET, *PWS_CONNECT_TARGET;

static
INT
WsQueryConnectTarget(IN SOCKET s,
                     OUT PWS_CONNECT_TARGET Target)
{
    WSAPROTOCOL_INFOW ProtocolInfo;
    INT Length = sizeof(ProtocolInfo);

    if (getsockopt(s, SOL_SOCKET, SO_PROTOCOL_INFOW, (PCHAR)&ProtocolInfo, &Length) == SOCKET_ERROR)
        return GetLastError();

    Target->Family = ProtocolInfo.iAddressFamily;
    Target->SocketType = ProtocolInfo.iSocketType;
    Target->V6Only = FALSE;
    if (Target->Family != AF_INET6)
        return ERROR_SUCCESS;

    Length = sizeof(Target->V6Only);
    if (getsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (PCHAR)&Target->V6Only, &Length) == SOCKET_ERROR)
        return GetLastError();

    return ERROR_SUCCESS;
}

static
ULONGLONG
WsTimeoutMilliseconds(IN const struct timeval *timeout)
{
    if (!timeout || timeout->tv_sec < 0 || timeout->tv_usec < 0)
        return 0;

    return (ULONGLONG)timeout->tv_sec * 1000 + timeout->tv_usec / 1000;
}

static
INT
WsConnectOne(IN SOCKET s,
             IN LPFN_CONNECTEX ConnectExRoutine,
             IN HANDLE Event,
             IN const SOCKADDR *Address,
             IN INT AddressLength)
{
    WSAOVERLAPPED Overlapped;
    DWORD Transferred, Flags;
    INT ErrorCode;

    RtlZeroMemory(&Overlapped, sizeof(Overlapped));

    /* The low bit keeps the request away from a completion port the caller associated with the socket */
    Overlapped.hEvent = (HANDLE)((ULONG_PTR)Event | 1);

    if (ConnectExRoutine(s, Address, AddressLength, NULL, 0, NULL, &Overlapped))
        return ERROR_SUCCESS;

    ErrorCode = GetLastError();
    if (ErrorCode != WSA_IO_PENDING)
        return ErrorCode;

    while (WaitForSingleObjectEx(Event, INFINITE, TRUE) == WAIT_IO_COMPLETION);

    if (!WSAGetOverlappedResult(s, &Overlapped, &Transferred, FALSE, &Flags))
        return GetLastError();

    return ERROR_SUCCESS;
}

static
INT
WsReturnAddress(IN const SOCKADDR_STORAGE *Source,
                IN DWORD SourceLength,
                OUT LPSOCKADDR Address,
                IN OUT LPDWORD AddressLength)
{
    if (!Address || !AddressLength)
        return ERROR_SUCCESS;

    if (*AddressLength < SourceLength)
        return WSAEFAULT;

    RtlCopyMemory(Address, Source, SourceLength);
    *AddressLength = SourceLength;
    return ERROR_SUCCESS;
}

static
INT
WsConnectAddrInfo(IN SOCKET s,
                  IN const WS_CONNECT_TARGET *Target,
                  IN PADDRINFOW AddrInfo,
                  IN OUT LPDWORD LocalAddressLength,
                  OUT LPSOCKADDR LocalAddress,
                  IN OUT LPDWORD RemoteAddressLength,
                  OUT LPSOCKADDR RemoteAddress,
                  IN const struct timeval *timeout)
{
    GUID ConnectExGuid = WSAID_CONNECTEX;
    LPFN_CONNECTEX ConnectExRoutine;
    SOCKADDR_STORAGE Local, Remote;
    PSOCKADDR_IN Remote4 = (PSOCKADDR_IN)&Remote;
    PSOCKADDR_IN6 Remote6 = (PSOCKADDR_IN6)&Remote;
    INT AddressLength = (Target->Family == AF_INET6) ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN);
    INT LocalLength = sizeof(Local);
    ULONGLONG Timeout = WsTimeoutMilliseconds(timeout), Start;
    BOOLEAN CallerBound, Attempted = FALSE;
    INT ErrorCode = WSAEADDRNOTAVAIL, Result;
    DWORD Returned;
    HANDLE Event;

    if (Target->SocketType != SOCK_STREAM)
        return WSAEINVAL;

    if (WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &ConnectExGuid, sizeof(ConnectExGuid),
                 &ConnectExRoutine, sizeof(ConnectExRoutine), &Returned, NULL, NULL) == SOCKET_ERROR)
    {
        return GetLastError();
    }

    CallerBound = (getsockname(s, (LPSOCKADDR)&Local, &LocalLength) == 0);
    if (!CallerBound)
    {
        RtlZeroMemory(&Local, sizeof(Local));
        Local.ss_family = (ADDRESS_FAMILY)Target->Family;
        if (bind(s, (LPSOCKADDR)&Local, AddressLength) == SOCKET_ERROR)
            return GetLastError();
    }

    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Event)
        return WSAENOBUFS;

    Start = GetTickCount64();
    for (; AddrInfo; AddrInfo = AddrInfo->ai_next)
    {
        RtlZeroMemory(&Remote, sizeof(Remote));
        if (AddrInfo->ai_family == Target->Family)
        {
            RtlCopyMemory(&Remote, AddrInfo->ai_addr, AddressLength);
        }
        else
        {
            ASSERT(Target->Family == AF_INET6);
            ASSERT(!Target->V6Only);
            ASSERT(AddrInfo->ai_family == AF_INET);
            Remote6->sin6_family = AF_INET6;
            Remote6->sin6_port = ((PSOCKADDR_IN)AddrInfo->ai_addr)->sin_port;
            Remote6->sin6_addr.u.Word[5] = 0xFFFF;
            RtlCopyMemory(&Remote6->sin6_addr.u.Byte[12],
                          &((PSOCKADDR_IN)AddrInfo->ai_addr)->sin_addr,
                          sizeof(IN_ADDR));
        }

        if (Target->Family == AF_INET ? Remote4->sin_addr.s_addr == INADDR_ANY
                                      : IN6_IS_ADDR_UNSPECIFIED(&Remote6->sin6_addr))
        {
            continue;
        }

        if (Attempted && Timeout && GetTickCount64() - Start >= Timeout)
        {
            ErrorCode = WSAETIMEDOUT;
            break;
        }

        Result = WsConnectOne(s, ConnectExRoutine, Event, (LPSOCKADDR)&Remote, AddressLength);
        if (Result == ERROR_SUCCESS)
        {
            ErrorCode = ERROR_SUCCESS;
            break;
        }

        /* Windows 11 drops a destination without a route before it tries any */
        if (Result == WSAENETUNREACH)
            continue;

        Attempted = TRUE;
        ErrorCode = Result;
        /* A closed socket handle may already belong to someone else */
        if (ErrorCode == WSAEISCONN || ErrorCode == WSAENOTSOCK || ErrorCode == WSA_OPERATION_ABORTED)
            break;
    }

    CloseHandle(Event);
    if (ErrorCode != ERROR_SUCCESS)
        return ErrorCode;

    ErrorCode = WsReturnAddress(&Remote, AddressLength, RemoteAddress, RemoteAddressLength);
    if (ErrorCode != ERROR_SUCCESS)
        return ErrorCode;

    if (!LocalAddress || !LocalAddressLength)
        return ERROR_SUCCESS;

    LocalLength = sizeof(Local);
    if (getsockname(s, (LPSOCKADDR)&Local, &LocalLength) == SOCKET_ERROR)
        return GetLastError();

    /* Windows 11 returns port 0 for a port the caller did not choose */
    if (!CallerBound)
        SS_PORT(&Local) = 0;

    return WsReturnAddress(&Local, AddressLength, LocalAddress, LocalAddressLength);
}

BOOL
PASCAL
WSAConnectByList(IN SOCKET s,
                 IN PSOCKET_ADDRESS_LIST SocketAddress,
                 IN OUT LPDWORD LocalAddressLength,
                 OUT LPSOCKADDR LocalAddress,
                 IN OUT LPDWORD RemoteAddressLength,
                 OUT LPSOCKADDR RemoteAddress,
                 IN const struct timeval *timeout,
                 IN LPWSAOVERLAPPED Reserved)
{
    WS_CONNECT_TARGET Target;
    PADDRINFOW Entries, AddrInfo = NULL, *Next = &AddrInfo;
    LPSOCKADDR Address;
    INT ErrorCode, i;

    DPRINT("WSAConnectByList: %Ix, %p\n", s, SocketAddress);

    ErrorCode = WsQuickProlog();
    if (ErrorCode == ERROR_SUCCESS)
        ErrorCode = WsQueryConnectTarget(s, &Target);
    if (ErrorCode == ERROR_SUCCESS && (Reserved || !SocketAddress || SocketAddress->iAddressCount <= 0))
        ErrorCode = WSAEINVAL;
    if (ErrorCode != ERROR_SUCCESS)
    {
        SetLastError(ErrorCode);
        return FALSE;
    }

    if ((SIZE_T)SocketAddress->iAddressCount > MAXLONG / sizeof(*Entries))
    {
        SetLastError(WSAENOBUFS);
        return FALSE;
    }

    Entries = HeapAlloc(WsSockHeap, HEAP_ZERO_MEMORY, SocketAddress->iAddressCount * sizeof(*Entries));
    if (!Entries)
    {
        SetLastError(WSAENOBUFS);
        return FALSE;
    }

    for (i = 0; i < SocketAddress->iAddressCount; i++)
    {
        Address = SocketAddress->Address[i].lpSockaddr;
        if (Address->sa_family != Target.Family ||
            (Target.Family != AF_INET && Target.Family != AF_INET6) ||
            (Target.V6Only && IN6_IS_ADDR_V4MAPPED(&((PSOCKADDR_IN6)Address)->sin6_addr)))
        {
            continue;
        }

        Entries[i].ai_family = Address->sa_family;
        Entries[i].ai_addr = Address;
        *Next = &Entries[i];
        Next = &Entries[i].ai_next;
    }

    ErrorCode = WSAEINVAL;
    if (AddrInfo)
    {
        SortAddrInfoList(&AddrInfo);
        ErrorCode = WsConnectAddrInfo(s,
                                      &Target,
                                      AddrInfo,
                                      LocalAddressLength,
                                      LocalAddress,
                                      RemoteAddressLength,
                                      RemoteAddress,
                                      timeout);
    }

    HeapFree(WsSockHeap, 0, Entries);
    SetLastError(ErrorCode);
    return ErrorCode == ERROR_SUCCESS;
}

BOOL
PASCAL
WSAConnectByNameW(IN SOCKET s,
                  IN LPWSTR nodename,
                  IN LPWSTR servicename,
                  IN OUT LPDWORD LocalAddressLength,
                  OUT LPSOCKADDR LocalAddress,
                  IN OUT LPDWORD RemoteAddressLength,
                  OUT LPSOCKADDR RemoteAddress,
                  IN const struct timeval *timeout,
                  IN LPWSAOVERLAPPED Reserved)
{
    WS_CONNECT_TARGET Target;
    ADDRINFOW Hints;
    PADDRINFOW AddrInfo = NULL;
    INT ErrorCode;

    DPRINT("WSAConnectByNameW: %Ix, %S, %S\n", s, nodename, servicename);

    ErrorCode = WsQuickProlog();
    if (ErrorCode == ERROR_SUCCESS)
        ErrorCode = WsQueryConnectTarget(s, &Target);
    if (ErrorCode == ERROR_SUCCESS &&
        (Reserved || !nodename || !servicename ||
         (Target.Family != AF_INET && Target.Family != AF_INET6)))
    {
        ErrorCode = WSAEINVAL;
    }
    if (ErrorCode != ERROR_SUCCESS)
    {
        SetLastError(ErrorCode);
        return FALSE;
    }

    RtlZeroMemory(&Hints, sizeof(Hints));
    Hints.ai_family = (Target.Family == AF_INET6 && !Target.V6Only) ? AF_UNSPEC : Target.Family;
    Hints.ai_socktype = SOCK_STREAM;
    ErrorCode = GetAddrInfoW(nodename, servicename, &Hints, &AddrInfo);
    if (ErrorCode == ERROR_SUCCESS)
    {
        ErrorCode = WsConnectAddrInfo(s,
                                      &Target,
                                      AddrInfo,
                                      LocalAddressLength,
                                      LocalAddress,
                                      RemoteAddressLength,
                                      RemoteAddress,
                                      timeout);
        if (ErrorCode == WSAEADDRNOTAVAIL)
            ErrorCode = WSAEHOSTUNREACH;
        freeaddrinfo((LPADDRINFO)AddrInfo);
    }

    SetLastError(ErrorCode);
    return ErrorCode == ERROR_SUCCESS;
}

BOOL
PASCAL
WSAConnectByNameA(IN SOCKET s,
                  IN LPCSTR nodename,
                  IN LPCSTR servicename,
                  IN OUT LPDWORD LocalAddressLength,
                  OUT LPSOCKADDR LocalAddress,
                  IN OUT LPDWORD RemoteAddressLength,
                  OUT LPSOCKADDR RemoteAddress,
                  IN const struct timeval *timeout,
                  IN LPWSAOVERLAPPED Reserved)
{
    LPWSTR NodeName, ServiceName;
    BOOL Result = FALSE;
    INT ErrorCode;

    ErrorCode = WsQuickProlog();
    if (ErrorCode == ERROR_SUCCESS && (!nodename || !servicename))
        ErrorCode = WSAEINVAL;
    if (ErrorCode != ERROR_SUCCESS)
    {
        SetLastError(ErrorCode);
        return FALSE;
    }

    NodeName = UnicodeDupFromAnsi(nodename);
    ServiceName = UnicodeDupFromAnsi(servicename);
    if (!NodeName || !ServiceName)
    {
        ErrorCode = WSAENOBUFS;
    }
    else
    {
        Result = WSAConnectByNameW(s,
                                   NodeName,
                                   ServiceName,
                                   LocalAddressLength,
                                   LocalAddress,
                                   RemoteAddressLength,
                                   RemoteAddress,
                                   timeout,
                                   Reserved);
        ErrorCode = GetLastError();
    }

    if (NodeName)
        HeapFree(WsSockHeap, 0, NodeName);
    if (ServiceName)
        HeapFree(WsSockHeap, 0, ServiceName);
    SetLastError(ErrorCode);
    return Result;
}
