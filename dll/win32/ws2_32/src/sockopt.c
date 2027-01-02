/*
 * PROJECT:     LiberNT Windows Sockets 2 API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Socket options, and the open type that belongs to the thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sockcall.h"

static INT
GetOpenType(
    _In_ PWSTHREAD Thread,
    _Out_writes_bytes_(*Length) CHAR *Value,
    _Inout_ INT *Length)
{
    INT Error = WSAEFAULT;

    _SEH2_TRY
    {
        if (Length && (ULONG)*Length >= sizeof(DWORD))
        {
            *(UNALIGNED DWORD *)Value = Thread->OpenType;
            *Length = sizeof(DWORD);
            Error = NO_ERROR;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

static INT
SetOpenType(
    _Inout_ PWSTHREAD Thread,
    _In_reads_bytes_(Length) const CHAR *Value,
    _In_ INT Length)
{
    INT Error = NO_ERROR;

    if ((ULONG)Length < sizeof(DWORD))
        return WSAEFAULT;
    _SEH2_TRY
    {
        Thread->OpenType = *(const UNALIGNED DWORD *)Value;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

/* A length that is too short is answered with the right one */
static INT
CheckAnsiInfoRoom(
    _In_opt_ const CHAR *Value,
    _Inout_ INT *Length)
{
    INT Error = NO_ERROR;

    _SEH2_TRY
    {
        if (!Value || (ULONG)*Length < sizeof(WSAPROTOCOL_INFOA))
        {
            *Length = sizeof(WSAPROTOCOL_INFOA);
            Error = WSAEFAULT;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

/* The provider only knows the wide form */
static INT
GetAnsiProtocolInfo(
    _In_ PWSSOCKET Socket,
    _In_ SOCKET Handle,
    _Out_writes_bytes_(*Length) CHAR *Value,
    _Inout_ INT *Length,
    _Out_ PINT Error)
{
    INT Size = sizeof(WSAPROTOCOL_INFOW), Result;
    WSAPROTOCOL_INFOW Info;

    *Error = CheckAnsiInfoRoom(Value, Length);
    if (*Error != NO_ERROR)
        return SOCKET_ERROR;

    Result = Socket->Provider->Service.lpWSPGetSockOpt(Handle, SOL_SOCKET, SO_PROTOCOL_INFOW, (CHAR *)&Info, &Size, Error);
    if (Result != NO_ERROR)
        return Result;
    _SEH2_TRY
    {
        *Error = MapUnicodeProtocolInfoToAnsi(&Info, (LPWSAPROTOCOL_INFOA)Value);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Error = WSAEFAULT;
    }
    _SEH2_END;
    return *Error == NO_ERROR ? NO_ERROR : SOCKET_ERROR;
}

INT
WSAAPI
getsockopt(
    _In_ SOCKET s,
    _In_ INT level,
    _In_ INT optname,
    _Out_writes_bytes_(*optlen) CHAR *optval,
    _Inout_ INT *optlen)
{
    INT Error, Result = SOCKET_ERROR;
    PWSPROCESS Process;
    PWSSOCKET Socket;
    PWSTHREAD Thread;

    Error = WsApiProlog(&Process, &Thread);
    if (Error != NO_ERROR)
        return WsSockEndCall(NULL, TRUE, Error);
    if (level == SOL_SOCKET && optname == SO_OPENTYPE)
    {
        Error = GetOpenType(Thread, optval, optlen);
        return WsSockEndCall(NULL, Error != NO_ERROR, Error);
    }

    Socket = WsSockBeginCall(s, &Error);
    if (Socket && level == SOL_SOCKET && optname == SO_PROTOCOL_INFOA)
        Result = GetAnsiProtocolInfo(Socket, s, optval, optlen, &Error);
    else if (Socket)
        Result = Socket->Provider->Service.lpWSPGetSockOpt(s, level, optname, optval, optlen, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}

INT
WSAAPI
setsockopt(
    _In_ SOCKET s,
    _In_ INT level,
    _In_ INT optname,
    _In_reads_bytes_opt_(optlen) const CHAR *optval,
    _In_ INT optlen)
{
    INT Error, Result = SOCKET_ERROR;
    PWSPROCESS Process;
    PWSSOCKET Socket;
    PWSTHREAD Thread;

    Error = WsApiProlog(&Process, &Thread);
    if (Error != NO_ERROR)
        return WsSockEndCall(NULL, TRUE, Error);
    if (level == SOL_SOCKET && optname == SO_OPENTYPE)
    {
        Error = SetOpenType(Thread, optval, optlen);
        return WsSockEndCall(NULL, Error != NO_ERROR, Error);
    }

    Socket = WsSockBeginCall(s, &Error);
    if (Socket)
        Result = Socket->Provider->Service.lpWSPSetSockOpt(s, level, optname, optval, optlen, &Error);
    return WsSockEndCall(Socket, Result != NO_ERROR, Error);
}
