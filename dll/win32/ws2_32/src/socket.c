/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Making a socket with the provider that fits, and closing it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

typedef struct
{
    INT Family;
    INT Type;
    INT Protocol;
} SOCKET_KIND;

/* What the caller leaves open comes from the protocol info, which names the provider */
static INT
ReadProtocolInfo(
    _In_ const WSAPROTOCOL_INFOW *Info,
    _Inout_ SOCKET_KIND *Kind,
    _Out_ PDWORD CatalogId)
{
    INT Error = NO_ERROR;

    _SEH2_TRY
    {
        if (!Kind->Family || Kind->Family == FROM_PROTOCOL_INFO)
            Kind->Family = Info->iAddressFamily;
        if (!Kind->Type || Kind->Type == FROM_PROTOCOL_INFO)
            Kind->Type = Info->iSocketType;
        if (!Kind->Protocol || Kind->Protocol == FROM_PROTOCOL_INFO)
            Kind->Protocol = Info->iProtocol;
        *CatalogId = Info->dwCatalogEntryId;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

static INT
FindNamedProvider(
    _In_ PTCATALOG Catalog,
    _In_ const WSAPROTOCOL_INFOW *Info,
    _Inout_ SOCKET_KIND *Kind,
    _Out_ PTCATALOG_ENTRY *Entry)
{
    DWORD CatalogId;
    INT Error = ReadProtocolInfo(Info, Kind, &CatalogId);

    if (Error != NO_ERROR)
        return Error;
    if (Kind->Family == AF_UNSPEC)
        return WSAEAFNOSUPPORT;

    /* A kind that no provider has fails with the reason, whatever provider the caller names */
    Error = WsTcGetEntryFromTriplet(Catalog, Kind->Family, Kind->Type, Kind->Protocol, 0, Entry);
    if (Error != NO_ERROR)
        return Error;
    WsTcEntryDereference(*Entry);
    return WsTcGetEntryFromCatalogEntryId(Catalog, CatalogId, Entry);
}

static SOCKET
CreateWithProvider(
    _Inout_ PWSTHREAD Thread,
    _In_ PTCATALOG_ENTRY Entry,
    _In_ const SOCKET_KIND *Kind,
    _In_ LPWSAPROTOCOL_INFOW Info,
    _In_ GROUP Group,
    _In_ DWORD Flags,
    _Out_ PINT Error)
{
    DWORD OpenType = Thread->OpenType;
    SOCKET Handle;

    Thread->OpenType = Flags & WSA_FLAG_OVERLAPPED ? 0 : SO_SYNCHRONOUS_NONALERT;
    Handle = Entry->Provider->Service.lpWSPSocket(Kind->Family, Kind->Type, Kind->Protocol, Info, Group, Flags, Error);
    Thread->OpenType = OpenType;
    return Handle;
}

SOCKET
WSAAPI
WSASocketW(
    _In_ INT af,
    _In_ INT type,
    _In_ INT protocol,
    _In_opt_ LPWSAPROTOCOL_INFOW lpProtocolInfo,
    _In_ GROUP g,
    _In_ DWORD dwFlags)
{
    SOCKET_KIND Kind = { af, type, protocol };
    SOCKET Handle = INVALID_SOCKET;
    PTCATALOG_ENTRY Entry;
    PWSPROCESS Process;
    PWSTHREAD Thread;
    PTCATALOG Catalog;
    DWORD LastId = 0;
    BOOL TryNext;
    INT Error;

    Error = WsApiProlog(&Process, &Thread);
    if (Error == NO_ERROR && !lpProtocolInfo && af == AF_UNSPEC && !protocol)
        Error = WSAEINVAL;
    if (Error != NO_ERROR)
    {
        SetLastError(Error);
        return INVALID_SOCKET;
    }

    Catalog = WsProcGetTCatalog(Process);
    do
    {
        if (lpProtocolInfo)
            Error = FindNamedProvider(Catalog, lpProtocolInfo, &Kind, &Entry);
        else
            Error = WsTcGetEntryFromTriplet(Catalog, af, type, protocol, LastId, &Entry);
        if (Error != NO_ERROR)
            break;

        Handle = CreateWithProvider(Thread, Entry, &Kind, lpProtocolInfo ? lpProtocolInfo : &Entry->ProtocolInfo, g, dwFlags,
                                    &Error);
        LastId = Entry->ProtocolInfo.dwCatalogEntryId;
        WsTcEntryDereference(Entry);

        /* This error of a provider passes the call on to the next one that fits */
        TryNext = Handle == INVALID_SOCKET && Error == WSAEINPROGRESS && !lpProtocolInfo;
    } while (TryNext);

    if (Handle != INVALID_SOCKET)
    {
        WsSockAddApiReference(Handle);
        Error = NO_ERROR;
    }
    SetLastError(Error);
    return Handle;
}

static INT
WidenProtocolInfo(
    _In_ const WSAPROTOCOL_INFOA *Info,
    _Out_ LPWSAPROTOCOL_INFOW Wide)
{
    INT Error = NO_ERROR;

    _SEH2_TRY
    {
        RtlCopyMemory(Wide, Info, FIELD_OFFSET(WSAPROTOCOL_INFOA, szProtocol));
        if (!MultiByteToWideChar(CP_ACP, 0, Info->szProtocol, -1, Wide->szProtocol, RTL_NUMBER_OF(Wide->szProtocol)))
            Error = WSASYSCALLFAILURE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

SOCKET
WSAAPI
WSASocketA(
    _In_ INT af,
    _In_ INT type,
    _In_ INT protocol,
    _In_opt_ LPWSAPROTOCOL_INFOA lpProtocolInfo,
    _In_ GROUP g,
    _In_ DWORD dwFlags)
{
    INT Error = NO_ERROR;
    WSAPROTOCOL_INFOW Info;

    if (lpProtocolInfo)
        Error = WidenProtocolInfo(lpProtocolInfo, &Info);
    if (Error != NO_ERROR)
    {
        SetLastError(Error);
        return INVALID_SOCKET;
    }
    return WSASocketW(af, type, protocol, lpProtocolInfo ? &Info : NULL, g, dwFlags);
}

SOCKET
WSAAPI
socket(
    _In_ INT af,
    _In_ INT type,
    _In_ INT protocol)
{
    PWSPROCESS Process;
    PWSTHREAD Thread;
    INT Error = WsApiProlog(&Process, &Thread);

    if (Error != NO_ERROR)
    {
        SetLastError(Error);
        return INVALID_SOCKET;
    }

    /* The NetBIOS provider names its protocols with negative numbers */
    if (af == AF_NETBIOS && protocol > 0)
        protocol = -protocol;
    return WSASocketW(af, type, protocol, NULL, 0, Thread->OpenType ? 0 : WSA_FLAG_OVERLAPPED);
}

INT
WSAAPI
closesocket(
    _In_ SOCKET s)
{
    INT Error, Result = SOCKET_ERROR;
    PWSSOCKET Socket = WsSockBeginCall(s, &Error);
    BOOLEAN IsProvider;

    if (Socket)
    {
        IsProvider = Socket->IsProvider;
        Result = Socket->Provider->Service.lpWSPCloseSocket(s, &Error);

        /* The handle table has a reference of its own */
        if (Result == NO_ERROR && IsProvider && WsSockDisassociateHandle(Socket) == NO_ERROR)
            WsSockDereference(Socket);
    }
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
