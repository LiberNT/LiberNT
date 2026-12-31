/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock Helper DLL for TCP/IP
 * FILE:        wshtcpip.c
 * PURPOSE:     DLL entry
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Ahmed ARIF (arif.ing@outlook.com)
 * REVISIONS:
 *   CSH 01/09-2000 Created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wshtcpip.h"
#include <netioapi.h>
#include <mswsock.h>
#include <nspapi.h>
#include <iofuncs.h>
#include <obfuncs.h>
#include <tcpip_undoc.h>
#include <libernt/ws2mptcp.h>
#include <pseh/pseh2.h>
#include <stdio.h>
#include <stdlib.h>

#define NDEBUG
#include <debug.h>

#define FIRST_ORDINARY_PORT 2000
#define FIRST_SELECTOR_ADDRESS 0x01000000
#define SMALLEST_IP_MTU 576
#define SMALLEST_IPV6_MTU 1280
#define PROTOCOL_NAME_ROOM 7
#define DEVICE_NAME_ROOM 32
#define TRANSPORT_INSTANCE 0

#ifndef TCP_FAIL_CONNECT_ON_ICMP_ERROR
#define TCP_FAIL_CONNECT_ON_ICMP_ERROR 18
#endif
#ifndef IP_USER_MTU
#define IP_USER_MTU 76
#define IP_UNSPECIFIED_USER_MTU MAXULONG
#endif

/* The handles of the transport that the provider passes with each call */
typedef struct _SOCKET_HANDLES
{
    HANDLE Address;
    HANDLE Connection;
} SOCKET_HANDLES;

typedef const SOCKET_HANDLES *PCSOCKET_HANDLES;

/* Addresses */

static BOOLEAN
IsLoopback4(
    _In_ const IN_ADDR *Address)
{
    return Address->S_un.S_un_b.s_b1 == 127;
}

INT
WINAPI
WSHGetSockaddrType(
    _In_reads_bytes_(SockaddrLength) PSOCKADDR Sockaddr,
    _In_ DWORD SockaddrLength,
    _Out_ PSOCKADDR_INFO SockaddrInfo)
{
    const SOCKADDR_IN *Address4 = (const SOCKADDR_IN *)Sockaddr;
    const SOCKADDR_IN6 *Address6 = (const SOCKADDR_IN6 *)Sockaddr;
    USHORT Port;

    if (!Sockaddr || !SockaddrInfo || SockaddrLength < sizeof(*Address4))
        return WSAEFAULT;

    SockaddrInfo->AddressInfo = SockaddrAddressInfoNormal;
    if (Sockaddr->sa_family == AF_INET)
    {
        if (Address4->sin_addr.s_addr == INADDR_ANY)
            SockaddrInfo->AddressInfo = SockaddrAddressInfoWildcard;
        else if (Address4->sin_addr.s_addr == INADDR_BROADCAST)
            SockaddrInfo->AddressInfo = SockaddrAddressInfoBroadcast;
        else if (IsLoopback4(&Address4->sin_addr))
            SockaddrInfo->AddressInfo = SockaddrAddressInfoLoopback;
    }
    else if (Sockaddr->sa_family == AF_INET6)
    {
        if (SockaddrLength < sizeof(*Address6))
            return WSAEFAULT;
        if (IN6_IS_ADDR_UNSPECIFIED(&Address6->sin6_addr))
            SockaddrInfo->AddressInfo = SockaddrAddressInfoWildcard;
        else if (IN6_IS_ADDR_LOOPBACK(&Address6->sin6_addr))
            SockaddrInfo->AddressInfo = SockaddrAddressInfoLoopback;
    }
    else
    {
        return WSAEAFNOSUPPORT;
    }

    /* The port is at the same place in both */
    Port = ntohs(Address4->sin_port);
    if (!Port)
        SockaddrInfo->EndpointInfo = SockaddrEndpointInfoWildcard;
    else
        SockaddrInfo->EndpointInfo = Port < FIRST_ORDINARY_PORT ? SockaddrEndpointInfoReserved : SockaddrEndpointInfoNormal;
    return NO_ERROR;
}

INT
WINAPI
WSHGetWildcardSockaddr(
    _In_ PVOID HelperDllSocketContext,
    _Out_writes_bytes_to_(*SockaddrLength, *SockaddrLength) PSOCKADDR Sockaddr,
    _Inout_ PINT SockaddrLength)
{
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    BOOLEAN Is6 = Context && Context->AddressFamily == AF_INET6;
    INT Length = Is6 ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN);

    if (!Sockaddr || !SockaddrLength || *SockaddrLength < Length)
        return WSAEFAULT;
    RtlZeroMemory(Sockaddr, Length);
    Sockaddr->sa_family = Is6 ? AF_INET6 : AF_INET;
    *SockaddrLength = Length;
    return NO_ERROR;
}

INT
WINAPI
WSHGetBroadcastSockaddr(
    _In_ PVOID HelperDllSocketContext,
    _Out_writes_bytes_to_(*SockaddrLength, *SockaddrLength) PSOCKADDR Sockaddr,
    _Inout_ PINT SockaddrLength)
{
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    PSOCKADDR_IN Address = (PSOCKADDR_IN)Sockaddr;

    if (Context && Context->AddressFamily == AF_INET6)
        return WSAENOPROTOOPT;
    if (!Sockaddr || !SockaddrLength || *SockaddrLength < (INT)sizeof(*Address))
        return WSAEFAULT;
    RtlZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_addr.s_addr = INADDR_BROADCAST;
    *SockaddrLength = sizeof(*Address);
    return NO_ERROR;
}

INT
WINAPI
WSHAddressToString(
    _In_reads_bytes_(AddressLength) LPSOCKADDR Address,
    _In_ INT AddressLength,
    _In_opt_ LPWSAPROTOCOL_INFOW ProtocolInfo,
    _Out_writes_to_opt_(*AddressStringLength, *AddressStringLength) LPWSTR AddressString,
    _Inout_ LPDWORD AddressStringLength)
{
    const SOCKADDR_IN *Address4 = (const SOCKADDR_IN *)Address;
    const SOCKADDR_IN6 *Address6 = (const SOCKADDR_IN6 *)Address;
    ULONG Length;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ProtocolInfo);
    if (!Address || !AddressStringLength || AddressLength < (INT)sizeof(*Address4) || (!AddressString && *AddressStringLength))
        return WSAEFAULT;
    if (Address->sa_family != AF_INET && Address->sa_family != AF_INET6)
        return WSAEINVAL;
    if (Address->sa_family == AF_INET6 && AddressLength < (INT)sizeof(*Address6))
        return WSAEFAULT;

    Length = *AddressStringLength;
    if (Address->sa_family == AF_INET)
        Status = RtlIpv4AddressToStringExW(&Address4->sin_addr, Address4->sin_port, AddressString, &Length);
    else
        Status = RtlIpv6AddressToStringExW(&Address6->sin6_addr, Address6->sin6_scope_id, Address6->sin6_port, AddressString, &Length);
    *AddressStringLength = Length;
    return NT_SUCCESS(Status) ? NO_ERROR : WSAEFAULT;
}

INT
WINAPI
WSHStringToAddress(
    _In_ LPWSTR AddressString,
    _In_ DWORD AddressFamily,
    _In_opt_ LPWSAPROTOCOL_INFOW ProtocolInfo,
    _Out_writes_bytes_to_(*AddressLength, *AddressLength) LPSOCKADDR Address,
    _Inout_ LPDWORD AddressLength)
{
    PSOCKADDR_IN Address4 = (PSOCKADDR_IN)Address;
    PSOCKADDR_IN6 Address6 = (PSOCKADDR_IN6)Address;
    DWORD Length = AddressFamily == AF_INET6 ? sizeof(*Address6) : sizeof(*Address4);
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(ProtocolInfo);
    if (AddressFamily != AF_INET && AddressFamily != AF_INET6)
        return WSAEINVAL;
    if (!AddressString || !Address || !AddressLength || *AddressLength < Length)
        return WSAEFAULT;

    RtlZeroMemory(Address, Length);
    if (AddressFamily == AF_INET)
        Status = RtlIpv4StringToAddressExW(AddressString, FALSE, &Address4->sin_addr, &Address4->sin_port);
    else
        Status = RtlIpv6StringToAddressExW(AddressString, &Address6->sin6_addr, &Address6->sin6_scope_id, &Address6->sin6_port);
    if (!NT_SUCCESS(Status))
        return WSAEINVAL;
    Address->sa_family = (ADDRESS_FAMILY)AddressFamily;
    *AddressLength = Length;
    return NO_ERROR;
}

/* The protocols and their providers */

static const GUID ProviderGuids[2] =
{
    { 0xe70f1aa0, 0xab8b, 0x11cf, { 0x8c, 0xa3, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 } },
    { 0xf9eab0c0, 0x26d4, 0x11d0, { 0xbb, 0xbf, 0x00, 0xaa, 0x00, 0x6c, 0x34, 0xe4 } }
};

#define STREAM_SERVICE (XP1_GUARANTEED_DELIVERY | XP1_GUARANTEED_ORDER | XP1_GRACEFUL_CLOSE | XP1_EXPEDITED_DATA | XP1_IFS_HANDLES)
#define DATAGRAM_SERVICE \
    (XP1_CONNECTIONLESS | XP1_MESSAGE_ORIENTED | XP1_SUPPORT_BROADCAST | XP1_SUPPORT_MULTIPOINT | XP1_IFS_HANDLES)

#define PROTOCOL_ROW(Service, Provider, Family, Address, Type, Protocol, LastProtocol, MessageSize, Name) \
    { Service, 0, 0, 0, Provider, { 0 }, 0, { BASE_PROTOCOL }, 2, Family, sizeof(Address), sizeof(Address), Type, Protocol, \
      LastProtocol, BIGENDIAN, SECURITY_PROTOCOL_NONE, MessageSize, 0, Name }

static WSAPROTOCOL_INFOW Protocols[2][3] =
{
    {
        PROTOCOL_ROW(STREAM_SERVICE, PFL_MATCHES_PROTOCOL_ZERO, AF_INET, SOCKADDR_IN, SOCK_STREAM, IPPROTO_TCP, 0, 0,
                     L"@%SystemRoot%\\System32\\mswsock.dll,-60100"),
        PROTOCOL_ROW(DATAGRAM_SERVICE, PFL_MATCHES_PROTOCOL_ZERO, AF_INET, SOCKADDR_IN, SOCK_DGRAM, IPPROTO_UDP, 0, 65527,
                     L"@%SystemRoot%\\System32\\mswsock.dll,-60101"),
        PROTOCOL_ROW(DATAGRAM_SERVICE, PFL_MATCHES_PROTOCOL_ZERO | PFL_HIDDEN, AF_INET, SOCKADDR_IN, SOCK_RAW, 0, 255, 32768,
                     L"@%SystemRoot%\\System32\\mswsock.dll,-60102")
    },
    {
        PROTOCOL_ROW(STREAM_SERVICE, PFL_MATCHES_PROTOCOL_ZERO, AF_INET6, SOCKADDR_IN6, SOCK_STREAM, IPPROTO_TCP, 0, 0,
                     L"@%SystemRoot%\\System32\\mswsock.dll,-60200"),
        PROTOCOL_ROW(DATAGRAM_SERVICE, PFL_MATCHES_PROTOCOL_ZERO, AF_INET6, SOCKADDR_IN6, SOCK_DGRAM, IPPROTO_UDP, 0, 65527,
                     L"@%SystemRoot%\\System32\\mswsock.dll,-60201"),
        PROTOCOL_ROW(DATAGRAM_SERVICE, PFL_MATCHES_PROTOCOL_ZERO | PFL_HIDDEN, AF_INET6, SOCKADDR_IN6, SOCK_RAW, 0, 255, 32768,
                     L"@%SystemRoot%\\System32\\mswsock.dll,-60202")
    }
};

/* One helper serves the transports of both families */
static BOOLEAN
FindProvider(
    _In_ PCWSTR Name,
    _Out_ PULONG Index)
{
    *Index = _wcsicmp(Name, L"Tcpip6") == 0;
    return *Index || _wcsicmp(Name, L"Tcpip") == 0;
}

INT
WINAPI
WSHGetProviderGuid(
    _In_ LPWSTR ProviderName,
    _Out_ LPGUID ProviderGuid)
{
    ULONG Index;

    if (!ProviderName || !ProviderGuid)
        return WSAEFAULT;
    if (!FindProvider(ProviderName, &Index))
        return WSAEINVAL;
    *ProviderGuid = ProviderGuids[Index];
    return NO_ERROR;
}

INT
WINAPI
WSHGetWSAProtocolInfo(
    _In_ LPWSTR ProviderName,
    _Outptr_ LPWSAPROTOCOL_INFOW *ProtocolInfo,
    _Out_ LPDWORD ProtocolInfoEntries)
{
    ULONG Index;

    if (!ProviderName || !ProtocolInfo || !ProtocolInfoEntries)
        return WSAEFAULT;
    if (!FindProvider(ProviderName, &Index))
        return WSAEINVAL;
    *ProtocolInfo = Protocols[Index];
    *ProtocolInfoEntries = ARRAYSIZE(Protocols[Index]);
    return NO_ERROR;
}

static BOOLEAN
IsProtocolWanted(
    _In_opt_ const INT *Wanted,
    _In_ INT Protocol)
{
    if (!Wanted)
        return TRUE;
    while (*Wanted && *Wanted != Protocol)
        Wanted++;
    return *Wanted == Protocol;
}

/* The names stand at the end of the buffer, the one of the first entry last */
INT
WINAPI
WSHEnumProtocols(
    _In_opt_ LPINT lpiProtocols,
    _In_ LPWSTR lpTransportKeyName,
    _Out_writes_bytes_to_(*lpdwBufferLength, *lpdwBufferLength) LPVOID lpProtocolBuffer,
    _Inout_ LPDWORD lpdwBufferLength)
{
    static const struct { DWORD Service; INT Type, Protocol; DWORD MessageSize; WCHAR Name[PROTOCOL_NAME_ROOM]; } Rows[] =
    {
        { XP_GUARANTEED_DELIVERY | XP_GUARANTEED_ORDER | XP_GRACEFUL_CLOSE | XP_EXPEDITED_DATA | XP_FRAGMENTATION,
          SOCK_STREAM, IPPROTO_TCP, 0, L"TCP/IP" },
        { XP_CONNECTIONLESS | XP_MESSAGE_ORIENTED | XP_SUPPORTS_BROADCAST | XP_SUPPORTS_MULTICAST | XP_FRAGMENTATION,
          SOCK_DGRAM, IPPROTO_UDP, 65527, L"UDP/IP" }
    };
    PPROTOCOL_INFOW Entry = lpProtocolBuffer;
    PUCHAR Names = (PUCHAR)lpProtocolBuffer + *lpdwBufferLength;
    DWORD Needed = 0;
    ULONG Family = 0, i;
    INT Count = 0;

    if (lpTransportKeyName)
        FindProvider(lpTransportKeyName, &Family);
    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        if (IsProtocolWanted(lpiProtocols, Rows[i].Protocol))
            Needed += sizeof(*Entry) + sizeof(Rows[i].Name);
    }
    if (*lpdwBufferLength < Needed)
    {
        *lpdwBufferLength = Needed;
        return SOCKET_ERROR;
    }

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        if (!IsProtocolWanted(lpiProtocols, Rows[i].Protocol))
            continue;
        Names -= sizeof(Rows[i].Name);
        RtlCopyMemory(Names, Rows[i].Name, sizeof(Rows[i].Name));
        Entry->dwServiceFlags = Rows[i].Service;
        Entry->iAddressFamily = Family ? AF_INET6 : AF_INET;
        Entry->iMaxSockAddr = Entry->iMinSockAddr = Family ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN);
        Entry->iSocketType = Rows[i].Type;
        Entry->iProtocol = Rows[i].Protocol;
        Entry->dwMessageSize = Rows[i].MessageSize;
        Entry->lpProtocol = (LPWSTR)Names;
        Entry++;
        Count++;
    }
    *lpdwBufferLength = Needed;
    return Count;
}

DWORD
WINAPI
WSHGetWinsockMapping(
    _Out_writes_bytes_(MappingLength) PWINSOCK_MAPPING Mapping,
    _In_ DWORD MappingLength)
{
    static const DWORD Triples[][3] =
    {
        { AF_INET, SOCK_STREAM, IPPROTO_TCP },
        { AF_INET, SOCK_STREAM, 0 },
        { AF_INET, 0, IPPROTO_TCP },
        { AF_INET, SOCK_DGRAM, IPPROTO_UDP },
        { AF_INET, SOCK_DGRAM, 0 },
        { AF_INET, 0, IPPROTO_UDP },
        { AF_INET, SOCK_RAW, IPPROTO_RAW },
        { AF_INET, SOCK_RAW, 0 },
        { AF_INET, SOCK_STREAM, IPPROTO_MPTCP },
        { AF_INET6, SOCK_STREAM, IPPROTO_MPTCP }
    };
    const DWORD Size = FIELD_OFFSET(WINSOCK_MAPPING, Mapping) + sizeof(Triples);

    if (MappingLength >= Size)
    {
        Mapping->Rows = ARRAYSIZE(Triples);
        Mapping->Columns = ARRAYSIZE(Triples[0]);
        RtlCopyMemory(Mapping->Mapping, Triples, sizeof(Triples));
    }
    return Size;
}

/* Requests to the transport */

static INT
SendRequest(
    _In_opt_ HANDLE Handle,
    _In_ PTCP_REQUEST_SET_INFORMATION_EX Info)
{
    DWORD Returned;

    if (!Handle || !DeviceIoControl(Handle, IOCTL_TCP_SET_INFORMATION_EX, Info, sizeof(*Info) + Info->BufferSize, NULL, 0,
                                    &Returned, NULL))
        return WSAEINVAL;
    return NO_ERROR;
}

static VOID
FreeQueued(
    _In_ PQUEUED_REQUEST Queued)
{
    HeapFree(GetProcessHeap(), 0, Queued->Info);
    HeapFree(GetProcessHeap(), 0, Queued);
}

static BOOLEAN
IsMembershipRequest(
    _In_ PTCP_REQUEST_SET_INFORMATION_EX Info)
{
    return Info->ID.toi_type == INFO_TYPE_ADDRESS_OBJECT &&
           (Info->ID.toi_id == AO_OPTION_ADD_MCAST || Info->ID.toi_id == AO_OPTION_DEL_MCAST);
}

/* A later value takes the place of an earlier one; each group counts for itself */
static INT
QueueRequest(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PTCP_REQUEST_SET_INFORMATION_EX Info)
{
    PQUEUED_REQUEST *Link = &Context->RequestQueue, Queued, New;

    New = HeapAlloc(GetProcessHeap(), 0, sizeof(*New));
    if (!New)
        return WSAENOBUFS;
    New->Info = Info;
    New->Next = NULL;
    while ((Queued = *Link) != NULL)
    {
        if (!IsMembershipRequest(Info) && Queued->Info->ID.toi_type == Info->ID.toi_type &&
            Queued->Info->ID.toi_id == Info->ID.toi_id)
        {
            *Link = Queued->Next;
            FreeQueued(Queued);
            continue;
        }
        Link = &Queued->Next;
    }
    *Link = New;
    return NO_ERROR;
}

/* What belongs to a connection goes to the connection of the socket when it has one; the address only knows its first */
static INT
SubmitRequest(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ ULONG Type,
    _In_ ULONG Id,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    BOOLEAN ToConnection = Type == INFO_TYPE_CONNECTION && Handles->Connection;
    PTCP_REQUEST_SET_INFORMATION_EX Info;
    INT Error;

    Info = HeapAlloc(GetProcessHeap(), 0, sizeof(*Info) + Size);
    if (!Info)
        return WSAENOBUFS;
    Info->ID.toi_entity.tei_entity = Context->AddrFileEntityType;
    Info->ID.toi_entity.tei_instance = Context->AddrFileInstance;
    Info->ID.toi_class = INFO_CLASS_PROTOCOL;
    Info->ID.toi_type = Type;
    Info->ID.toi_id = Id;
    Info->BufferSize = Size;
    RtlCopyMemory(Info->Buffer, Data, Size);

    if (Context->SocketState == SocketStateCreated && !ToConnection)
    {
        Error = QueueRequest(Context, Info);
        if (Error == NO_ERROR)
            return NO_ERROR;
    }
    else
    {
        Error = SendRequest(ToConnection ? Handles->Connection : Handles->Address, Info);
    }
    HeapFree(GetProcessHeap(), 0, Info);
    return Error;
}

/* Options with a value: which sockets have them, how the value is passed, and what the transport is told */

#define STREAM 0x1
#define DATAGRAM 0x2
#define RAW 0x4
#define PACKET (DATAGRAM | RAW)
#define ANY (STREAM | PACKET)

typedef enum _VALUE_KIND
{
    ValueByteFlag,      /* A flag that is read as one byte; the first byte sets it */
    ValueFlag,          /* A flag of four bytes */
    ValueShortFlag,     /* A flag of four bytes, or of one when there is no room for more */
    ValueShortNumber,   /* A number, likewise */
    ValueHops,          /* Likewise, and -1 stands for the largest */
    ValueFirstByte,     /* A number of four bytes of which only the first one is looked at */
    ValueNumber,        /* A number of four bytes */
    ValueSeconds        /* A number of four bytes in seconds, kept in milliseconds */
} VALUE_KIND;

typedef struct _SOCKET_OPTION
{
    INT Level;
    INT Name;
    UCHAR Sockets;
    UCHAR Kind;
    ULONG Default;
    ULONG Minimum;
    ULONG Maximum;
    /* Zero: the transport does not know the option. The second one is for the IPv6 side of a socket */
    ULONG Request[2];
} SOCKET_OPTION;

typedef const SOCKET_OPTION *PCSOCKET_OPTION;

/* TODO: options without a request are kept and read back, but the transport does not act on them */
static const SOCKET_OPTION Options[] =
{
    { SOL_SOCKET, SO_KEEPALIVE, STREAM, ValueByteFlag, FALSE, 0, MAXULONG, { TCP_SOCKET_KEEPALIVE } },
    { SOL_SOCKET, SO_DONTROUTE, ANY, ValueByteFlag, FALSE, 0, MAXULONG },

    { IPPROTO_IP, IP_HDRINCL, RAW, ValueFlag, FALSE, 0, MAXULONG, { AO_OPTION_IP_HDRINCL } },
    { IPPROTO_IP, IP_TOS, ANY, ValueShortNumber, 0, 0, MAXUCHAR },
    { IPPROTO_IP, IP_TTL, ANY, ValueHops, 128, 0, MAXUCHAR, { AO_OPTION_TTL } },
    { IPPROTO_IP, IP_MULTICAST_IF, PACKET, ValueNumber, 0, 0, MAXULONG, { AO_OPTION_MCASTIF } },
    { IPPROTO_IP, IP_MULTICAST_TTL, PACKET, ValueHops, 1, 0, MAXUCHAR, { AO_OPTION_MCASTTTL } },
    { IPPROTO_IP, IP_MULTICAST_LOOP, PACKET, ValueShortFlag, TRUE, 0, MAXULONG, { AO_OPTION_MCASTLOOP } },
    /* FIXME: the transport has one rule for both families of a socket */
    { IPPROTO_IP, IP_DONTFRAGMENT, STREAM, ValueShortFlag, TRUE, 0, MAXULONG,
      { AO_OPTION_IP_DONTFRAGMENT, AO_OPTION_IP_DONTFRAGMENT } },
    { IPPROTO_IP, IP_DONTFRAGMENT, PACKET, ValueShortFlag, FALSE, 0, MAXULONG,
      { AO_OPTION_IP_DONTFRAGMENT, AO_OPTION_IP_DONTFRAGMENT } },
    { IPPROTO_IP, IP_PKTINFO, PACKET, ValueFlag, FALSE, 0, MAXULONG, { AO_OPTION_IP_PKTINFO, AO_OPTION_IPV6_PKTINFO } },
    { IPPROTO_IP, IP_RECVTTL, PACKET, ValueFlag, FALSE, 0, MAXULONG, { AO_OPTION_IP_RECVTTL, AO_OPTION_IPV6_RECVHOPLIMIT } },
    { IPPROTO_IP, IP_RECEIVE_BROADCAST, PACKET, ValueFlag, TRUE, 0, MAXULONG },
    { IPPROTO_IP, IPV6_PROTECTION_LEVEL, ANY, ValueNumber, PROTECTION_LEVEL_UNRESTRICTED, 0, MAXULONG },
    { IPPROTO_IP, IP_RECVIF, PACKET, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_RECVDSTADDR, PACKET, ValueFlag, FALSE, 0, MAXULONG, { AO_OPTION_IP_RECVDSTADDR } },
    { IPPROTO_IP, IP_IFLIST, ANY, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_UNICAST_IF, ANY, ValueNumber, 0, 0, MAXULONG, { AO_OPTION_IP_UCASTIF } },
    { IPPROTO_IP, IP_RECVRTHDR, PACKET, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_RECVTOS, PACKET, ValueFlag, FALSE, 0, MAXULONG, { AO_OPTION_IP_RECVTOS, AO_OPTION_IPV6_RECVTCLASS } },
    { IPPROTO_IP, IP_ORIGINAL_ARRIVAL_IF, PACKET, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_RECVECN, PACKET, ValueFlag, FALSE, 0, MAXULONG, { AO_OPTION_IP_RECVECN, AO_OPTION_IPV6_RECVECN } },
    { IPPROTO_IP, IP_PKTINFO_EX, PACKET, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_WFP_REDIRECT_RECORDS, PACKET, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_WFP_REDIRECT_CONTEXT, PACKET, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_RECVERR, DATAGRAM, ValueFlag, FALSE, 0, MAXULONG },
    { IPPROTO_IP, IP_MTU_DISCOVER, ANY, ValueFirstByte, IP_PMTUDISC_NOT_SET, 0, IP_PMTUDISC_PROBE },
    { IPPROTO_IP, IP_USER_MTU, ANY, ValueNumber, IP_UNSPECIFIED_USER_MTU, SMALLEST_IP_MTU, MAXULONG },

    { IPPROTO_IPV6, IPV6_V6ONLY, STREAM, ValueFlag, TRUE, 0, MAXULONG },
    { IPPROTO_IPV6, IPV6_V6ONLY, DATAGRAM, ValueByteFlag, TRUE, 0, MAXULONG },
    { IPPROTO_IPV6, IPV6_V6ONLY, RAW, ValueByteFlag, FALSE, 0, MAXULONG },

    { IPPROTO_TCP, TCP_NODELAY, STREAM, ValueByteFlag, FALSE, 0, MAXULONG, { TCP_SOCKET_NODELAY } },
    { IPPROTO_TCP, TCP_EXPEDITED_1122, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_KEEPALIVE, STREAM, ValueSeconds, 7200 * 1000, 1, MAXULONG, { TCP_SOCKET_KEEPALIVEVALS } },
    /* TODO: TCP_ATMARK */
    /* FIXME: the limit in seconds and the one in milliseconds should change each other */
    { IPPROTO_TCP, TCP_MAXRT, STREAM, ValueNumber, 0, 0, MAXULONG },
    { IPPROTO_TCP, TCP_MAXRTMS, STREAM, ValueNumber, 0, 100, MAXULONG },
    { IPPROTO_TCP, TCP_STDURG, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_NOURG, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_NOSYNRETRIES, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_TIMESTAMPS, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_CONGESTION_ALGORITHM, STREAM, ValueNumber, 0, 0, 6 },
    { IPPROTO_TCP, TCP_DELAY_FIN_ACK, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_FASTOPEN, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },
    { IPPROTO_TCP, TCP_KEEPCNT, STREAM, ValueNumber, 10, 0, MAXUCHAR, { TCP_SOCKET_KEEPALIVECOUNT } },
    { IPPROTO_TCP, TCP_KEEPINTVL, STREAM, ValueSeconds, 1000, 1, MAXULONG, { TCP_SOCKET_KEEPALIVEVALS } },
    { IPPROTO_TCP, TCP_FAIL_CONNECT_ON_ICMP_ERROR, STREAM, ValueByteFlag, FALSE, 0, MAXULONG },

    { IPPROTO_UDP, UDP_NOCHECKSUM, DATAGRAM, ValueByteFlag, FALSE, 0, MAXULONG, { AO_OPTION_XSUM } },
    { IPPROTO_UDP, UDP_SEND_MSG_SIZE, DATAGRAM, ValueNumber, 0, 0, MAXULONG, { AO_OPTION_UDP_SEND_MSG_SIZE } },
    { IPPROTO_UDP, UDP_RECV_MAX_COALESCED_SIZE, DATAGRAM, ValueNumber, 0, 0, MAXULONG }
};

C_ASSERT(ARRAYSIZE(Options) <= MAX_SOCKET_OPTIONS);

static UCHAR
KindOfSocket(
    _In_ const SOCKET_CONTEXT *Context)
{
    return Context->SocketType == SOCK_STREAM ? STREAM : Context->SocketType == SOCK_DGRAM ? DATAGRAM : RAW;
}

/* An option of another kind of socket is told from one that there is not */
static INT
FindOption(
    _In_ const SOCKET_CONTEXT *Context,
    _In_ INT Level,
    _In_ INT Name,
    _Out_ PCSOCKET_OPTION *Option)
{
    INT Error = Level == IPPROTO_UDP || (Level == SOL_SOCKET && Context->SocketType != SOCK_STREAM) ? WSAEINVAL : WSAENOPROTOOPT;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Options); i++)
    {
        if (Options[i].Level != Level || Options[i].Name != Name)
            continue;
        if (Options[i].Sockets & KindOfSocket(Context))
        {
            *Option = &Options[i];
            return NO_ERROR;
        }
        Error = WSAEINVAL;
    }
    return Error;
}

static PULONG
ValueOf(
    _In_ PSOCKET_CONTEXT Context,
    _In_ ULONG Side,
    _In_ INT Level,
    _In_ INT Name)
{
    PCSOCKET_OPTION Option;

    if (FindOption(Context, Level, Name, &Option) != NO_ERROR)
        return NULL;
    return &Context->Values[Side][Option - Options];
}

static VOID
SetDefaults(
    _Out_ PSOCKET_CONTEXT Context)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Options); i++)
        Context->Values[0][i] = Context->Values[1][i] = Options[i].Default;
}

static BOOLEAN
IsOnlyIpv6(
    _In_ PSOCKET_CONTEXT Context)
{
    PULONG Value = ValueOf(Context, 0, IPPROTO_IPV6, IPV6_V6ONLY);

    return Context->AddressFamily == AF_INET6 && Value && *Value;
}

/* An IPv4 socket has one side, whichever level is named. The IPv4 side of an IPv6 socket opens when it takes both families */
static ULONG
SideOfLevel(
    _In_ PSOCKET_CONTEXT Context,
    _In_ INT Level)
{
    return Context->AddressFamily == AF_INET6 && (Level == IPPROTO_IPV6 || IsOnlyIpv6(Context));
}

static BOOLEAN
IsIpLevel(
    _In_ INT Level)
{
    return Level == IPPROTO_IP || Level == IPPROTO_IPV6;
}

/* The IPv6 options have the numbers of the IPv4 ones, but for the one that chooses between the two */
static INT
FindOptionOfLevel(
    _In_ const SOCKET_CONTEXT *Context,
    _In_ INT Level,
    _In_ INT Name,
    _Out_ PCSOCKET_OPTION *Option)
{
    if ((Level == IPPROTO_TCP && Context->SocketType != SOCK_STREAM) ||
        (Level != SOL_SOCKET && Level != IPPROTO_TCP && Level != IPPROTO_UDP && !IsIpLevel(Level)))
        return WSAEINVAL;
    return FindOption(Context, Level == IPPROTO_IPV6 && Name != IPV6_V6ONLY ? IPPROTO_IP : Level, Name, Option);
}

static INT
ReadValue(
    _In_ PCSOCKET_OPTION Option,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ INT Length,
    _Out_ PULONG Value)
{
    BOOLEAN Short = Option->Kind == ValueByteFlag || Option->Kind == ValueShortFlag || Option->Kind == ValueShortNumber ||
                    Option->Kind == ValueHops || Option->Kind == ValueFirstByte;

    if (Length < 0)
        return WSAENOBUFS;
    if (Length < (INT)(Short ? sizeof(UCHAR) : sizeof(*Value)))
        return WSAEFAULT;
    if (Option->Kind == ValueByteFlag || Option->Kind == ValueFirstByte || Length < (INT)sizeof(*Value))
        *Value = *(const UCHAR *)Buffer;
    else
        RtlCopyMemory(Value, Buffer, sizeof(*Value));

    if (Option->Kind == ValueByteFlag || Option->Kind == ValueFlag || Option->Kind == ValueShortFlag)
        *Value = *Value != 0;
    if (Option->Kind == ValueHops && *Value == MAXULONG)
        *Value = Option->Maximum;
    if (*Value < Option->Minimum || *Value > Option->Maximum)
        return WSAEINVAL;
    if (Option->Kind == ValueSeconds)
        *Value = (ULONG)min((ULONGLONG)*Value * 1000, MAXULONG);
    return NO_ERROR;
}

static INT
ReturnValue(
    _In_ PCSOCKET_OPTION Option,
    _In_ ULONG Value,
    _Out_writes_bytes_to_(*Length, *Length) PCHAR Buffer,
    _Inout_ PINT Length)
{
    BOOLEAN Short = Option->Kind == ValueShortFlag || Option->Kind == ValueShortNumber || Option->Kind == ValueHops;

    if (Option->Kind == ValueByteFlag || (Short && *Length >= 1 && *Length < (INT)sizeof(Value)))
    {
        if (*Length < 1)
            return WSAEFAULT;
        *Buffer = (CHAR)Value;
        *Length = 1;
        return NO_ERROR;
    }
    if (*Length < (INT)sizeof(Value))
    {
        *Length = 0;
        return WSAEFAULT;
    }
    if (Option->Kind == ValueSeconds)
        Value /= 1000;
    RtlCopyMemory(Buffer, &Value, sizeof(Value));
    *Length = sizeof(Value);
    return NO_ERROR;
}

static INT
SubmitKeepAlive(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles)
{
    struct tcp_keepalive Values;

    Values.onoff = *ValueOf(Context, 0, SOL_SOCKET, SO_KEEPALIVE);
    Values.keepalivetime = *ValueOf(Context, 0, IPPROTO_TCP, TCP_KEEPALIVE);
    Values.keepaliveinterval = *ValueOf(Context, 0, IPPROTO_TCP, TCP_KEEPINTVL);
    return SubmitRequest(Context, Handles, INFO_TYPE_CONNECTION, TCP_SOCKET_KEEPALIVEVALS, &Values, sizeof(Values));
}

static INT
SubmitValue(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ PCSOCKET_OPTION Option,
    _In_ ULONG Side,
    _In_ ULONG Value)
{
    BOOLEAN OfConnection = Option->Level == SOL_SOCKET || Option->Level == IPPROTO_TCP;
    ULONG Id = Option->Request[Side];

    if (!Id)
        return NO_ERROR;
    if (OfConnection && Id == TCP_SOCKET_KEEPALIVEVALS)
        return SubmitKeepAlive(Context, Handles);
    if (!OfConnection && Id == AO_OPTION_XSUM)
        Value = !Value;
    if (!OfConnection && Id == AO_OPTION_IP_UCASTIF)
        Value = htonl(Value);
    /* FIXME: the transport refuses to send with no hops at all and goes on with its last number */
    if (!OfConnection && Id == AO_OPTION_TTL && !Value)
        return NO_ERROR;
    return SubmitRequest(Context, Handles, OfConnection ? INFO_TYPE_CONNECTION : INFO_TYPE_ADDRESS_OBJECT, Id, &Value, sizeof(Value));
}

/* The value stays as it was when the transport does not take the new one */
static INT
ChangeValue(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ PCSOCKET_OPTION Option,
    _In_ ULONG Side,
    _In_ ULONG Value)
{
    PULONG Kept = &Context->Values[Side][Option - Options];
    ULONG Old = *Kept;
    INT Error;

    *Kept = Value;
    Error = SubmitValue(Context, Handles, Option, Side, Value);
    if (Error != NO_ERROR)
        *Kept = Old;
    return Error;
}

/* A selector is an address of the interface or, below 1.0.0.0, its index; both are in network order */
static INT
FindInterface(
    _In_ ULONG Selector,
    _Out_ PULONG Index)
{
    ULONG Host = ntohl(Selector), Count, AddressCount, i, j;
    BOOLEAN IsIndex = Host < FIRST_SELECTOR_ADDRESS;
    INT Error = IsIndex ? WSAEINVAL : WSAEADDRNOTAVAIL;
    TDIEntityID *Entities;
    IPAddrEntry *Addresses;
    HANDLE File;

    *Index = 0;
    if (!Selector)
        return NO_ERROR;
    if (!NT_SUCCESS(openTcpFile(&File, 0)))
        return WSAENETDOWN;
    if (!NT_SUCCESS(tdiGetEntityIDSet(File, &Entities, &Count)))
    {
        closeTcpFile(File);
        return WSAENETDOWN;
    }
    for (i = 0; i < Count && Error != NO_ERROR; i++)
    {
        if (Entities[i].tei_entity != CL_NL_ENTITY ||
            !NT_SUCCESS(tdiGetSetOfThings(File, INFO_CLASS_PROTOCOL, INFO_TYPE_PROVIDER, IP_MIB_ADDRTABLE_ENTRY_ID,
                                          Entities[i].tei_entity, Entities[i].tei_instance, 0, sizeof(*Addresses),
                                          (PVOID *)&Addresses, &AddressCount)))
            continue;
        for (j = 0; j < AddressCount && Error != NO_ERROR; j++)
        {
            if (IsIndex ? Addresses[j].iae_index != Host : Addresses[j].iae_addr != Selector)
                continue;
            *Index = Addresses[j].iae_index;
            Error = NO_ERROR;
        }
        tdiFreeThingSet(Addresses);
    }
    tdiFreeThingSet(Entities);
    closeTcpFile(File);
    return Error;
}

/* The rules that go beyond the range of a value */
static INT
CheckValue(
    _In_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_OPTION Option,
    _In_ ULONG Side,
    _Inout_ PULONG Value)
{
    ULONG Index;
    INT Error;

    if (Option->Level == IPPROTO_IPV6)
        return Context->SocketState == SocketStateCreated ? NO_ERROR : WSAEINVAL;
    if (Option->Level != IPPROTO_IP)
        return NO_ERROR;
    switch (Option->Name)
    {
        case IPV6_PROTECTION_LEVEL:
            if (*Value == MAXULONG)
                *Value = Option->Default;
            return *Value == PROTECTION_LEVEL_UNRESTRICTED || *Value == PROTECTION_LEVEL_EDGERESTRICTED ||
                   *Value == PROTECTION_LEVEL_RESTRICTED ? NO_ERROR : WSAEINVAL;
        case IP_USER_MTU:
            return Side && *Value < SMALLEST_IPV6_MTU ? WSAEINVAL : NO_ERROR;
        case IP_MTU_DISCOVER:
            return Context->FragmentRuleSet[Side] ? WSAEINVAL : NO_ERROR;
        case IP_MULTICAST_IF:
        case IP_UNICAST_IF:
            /* FIXME: an index that no interface has is taken for IPv6 */
            if (Side)
                return NO_ERROR;
            /* TODO: INADDR_BROADCAST as the selector */
            Error = FindInterface(*Value, &Index);
            if (Error == NO_ERROR && Option->Name == IP_UNICAST_IF)
                *Value = Index;
            return Error;
    }
    return NO_ERROR;
}

/* The older option names the rule, the newer one also how the path is explored */
static INT
FollowDiscoveryRule(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ ULONG Side,
    _In_ ULONG Rule)
{
    PCSOCKET_OPTION Option;
    ULONG Value;

    FindOption(Context, IPPROTO_IP, IP_DONTFRAGMENT, &Option);
    Value = Rule == IP_PMTUDISC_NOT_SET ? Option->Default : Rule != IP_PMTUDISC_DONT;
    return ChangeValue(Context, Handles, Option, Side, Value);
}

static INT
SetOption(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ PCSOCKET_OPTION Option,
    _In_ ULONG Side,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ INT Length)
{
    ULONG Value;
    INT Error;

    Error = ReadValue(Option, Buffer, Length, &Value);
    if (Error == WSAEFAULT && Option->Level == IPPROTO_IP && Option->Name == IPV6_PROTECTION_LEVEL)
        Error = WSAEINVAL;
    if (Error == NO_ERROR)
        Error = CheckValue(Context, Option, Side, &Value);
    if (Error == NO_ERROR && Option->Level == IPPROTO_IP && Option->Name == IP_MTU_DISCOVER)
        Error = FollowDiscoveryRule(Context, Handles, Side, Value);
    if (Error == NO_ERROR)
        Error = ChangeValue(Context, Handles, Option, Side, Value);
    if (Error == NO_ERROR && Option->Level == IPPROTO_IP && Option->Name == IP_DONTFRAGMENT)
        Context->FragmentRuleSet[Side] = TRUE;
    return Error;
}

/* Multicast groups */

/* A socket that is not bound has no address in the transport yet; until then a handle of its own holds the group */
static INT
ChangeUnboundMembership(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ ULONG Side,
    _In_ BOOLEAN Join,
    _In_ const VOID *Buffer)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Ip");
    const struct ipv6_mreq *Group6 = Buffer;
    const struct ip_mreq *Group4 = Buffer;
    IP_MEMBERSHIP_REQUEST Request = { 0 };
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    DWORD Returned;

    if (!Context->MembershipHandle)
    {
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        if (!NT_SUCCESS(NtOpenFile(&Context->MembershipHandle, SYNCHRONIZE, &Attributes, &Iosb, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   FILE_SYNCHRONOUS_IO_NONALERT)))
        {
            Context->MembershipHandle = NULL;
            return WSAENOBUFS;
        }
    }

    Request.Join = Join;
    if (Side)
    {
        Request.Family = AF_INET6;
        Request.Interface = Group6->ipv6mr_interface;
        RtlCopyMemory(Request.Group, &Group6->ipv6mr_multiaddr, sizeof(Group6->ipv6mr_multiaddr));
    }
    else
    {
        Request.Family = AF_INET;
        Request.Interface = Group4->imr_interface.s_addr;
        RtlCopyMemory(Request.Group, &Group4->imr_multiaddr, sizeof(Group4->imr_multiaddr));
    }
    return DeviceIoControl(Context->MembershipHandle, IOCTL_IP_CHANGE_MEMBERSHIP, &Request, sizeof(Request), NULL, 0, &Returned,
                           NULL) ? NO_ERROR : WSAEINVAL;
}

static VOID
DropQueuedMembership(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_reads_bytes_(Size) const VOID *Group,
    _In_ ULONG Size)
{
    PQUEUED_REQUEST *Link, Queued;

    for (Link = &Context->RequestQueue; (Queued = *Link) != NULL; Link = &Queued->Next)
    {
        if (IsMembershipRequest(Queued->Info) && Queued->Info->BufferSize == Size &&
            RtlEqualMemory(Queued->Info->Buffer, Group, Size))
        {
            *Link = Queued->Next;
            FreeQueued(Queued);
            return;
        }
    }
}

static VOID
CloseMembershipHandle(
    _Inout_ PSOCKET_CONTEXT Context)
{
    if (Context->MembershipHandle)
        CloseHandle(Context->MembershipHandle);
    Context->MembershipHandle = NULL;
}

static INT
ChangeMembership(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ ULONG Side,
    _In_ BOOLEAN Join,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ INT Length)
{
    ULONG Size = Side ? sizeof(struct ipv6_mreq) : sizeof(struct ip_mreq);
    INT Error;

    if (Length < (INT)Size)
        return WSAEFAULT;
    if (Context->SocketState == SocketStateCreated)
    {
        Error = ChangeUnboundMembership(Context, Side, Join, Buffer);
        if (Error != NO_ERROR)
            return Error;
        if (!Join)
        {
            DropQueuedMembership(Context, Buffer, Size);
            return NO_ERROR;
        }
    }
    return SubmitRequest(Context, Handles, INFO_TYPE_ADDRESS_OBJECT, Join ? AO_OPTION_ADD_MCAST : AO_OPTION_DEL_MCAST, Buffer, Size);
}

/* The options that are no plain value. Returns FALSE for the others */
static BOOLEAN
SetSpecialIpOption(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ INT Level,
    _In_ INT Name,
    _In_reads_bytes_(Length) const VOID *Buffer,
    _In_ INT Length,
    _Out_ PINT Error)
{
    ULONG Side = SideOfLevel(Context, Level);

    *Error = WSAEINVAL;
    switch (Name)
    {
        case IP_OPTIONS:
            /* FIXME: the options for the IPv4 header are taken and forgotten */
            if (!Side || !Length)
                *Error = NO_ERROR;
            return TRUE;
        case IP_RTHDR:
            /* TODO: routing headers */
            if (!Length)
                *Error = NO_ERROR;
            return TRUE;
        case IP_ADD_IFLIST:
        case IP_DEL_IFLIST:
            /* TODO: lists of interfaces */
            return TRUE;
        case IP_ADD_MEMBERSHIP:
        case IP_DROP_MEMBERSHIP:
            if (Context->SocketType != SOCK_STREAM)
                *Error = ChangeMembership(Context, Handles, Side, Name == IP_ADD_MEMBERSHIP, Buffer, Length);
            return TRUE;
        case IP_ADD_SOURCE_MEMBERSHIP:
        case IP_DROP_SOURCE_MEMBERSHIP:
        case IP_BLOCK_SOURCE:
        case IP_UNBLOCK_SOURCE:
            if (Context->SocketType == SOCK_STREAM || Level == IPPROTO_IPV6)
                return TRUE;
            if (Length < (INT)sizeof(struct ip_mreq_source))
                *Error = WSAEFAULT;
            /* FIXME: the group is not joined, the transport has no lists of sources */
            else if (Name == IP_ADD_SOURCE_MEMBERSHIP)
                *Error = NO_ERROR;
            return TRUE;
        case MCAST_JOIN_GROUP:
        case MCAST_LEAVE_GROUP:
        case MCAST_BLOCK_SOURCE:
        case MCAST_UNBLOCK_SOURCE:
        case MCAST_JOIN_SOURCE_GROUP:
        case MCAST_LEAVE_SOURCE_GROUP:
            /* TODO: the requests that do not depend on the family */
            if (Context->SocketType != SOCK_STREAM)
                *Error = Length < (INT)sizeof(struct group_req) ? WSAEFAULT : WSAENOPROTOOPT;
            return TRUE;
    }
    return FALSE;
}

INT
WINAPI
WSHSetSocketInformation(
    _In_ PVOID HelperDllSocketContext,
    _In_ SOCKET SocketHandle,
    _In_opt_ HANDLE TdiAddressObjectHandle,
    _In_opt_ HANDLE TdiConnectionObjectHandle,
    _In_ INT Level,
    _In_ INT OptionName,
    _In_reads_bytes_(OptionLength) PCHAR OptionValue,
    _In_ INT OptionLength)
{
    const SOCKET_HANDLES Handles = { TdiAddressObjectHandle, TdiConnectionObjectHandle };
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    PCSOCKET_OPTION Option;
    INT Error;

    UNREFERENCED_PARAMETER(SocketHandle);
    if (Level == SOL_INTERNAL)
        return OptionName == SO_CONTEXT ? NO_ERROR : WSAEINVAL;
    if (!OptionValue)
        return WSAEFAULT;
    if (Level == IPPROTO_IP && IsOnlyIpv6(Context))
        return WSAEINVAL;
    if (IsIpLevel(Level) && SetSpecialIpOption(Context, &Handles, Level, OptionName, OptionValue, OptionLength, &Error))
        return Error;
    Error = FindOptionOfLevel(Context, Level, OptionName, &Option);
    if (Error != NO_ERROR)
        return Error;
    return SetOption(Context, &Handles, Option, IsIpLevel(Option->Level) && OptionName != IPV6_V6ONLY ? SideOfLevel(Context, Level) : 0,
                     OptionValue, OptionLength);
}

static INT
GetLargestMessage(
    _In_ const SOCKET_CONTEXT *Context,
    _Out_writes_bytes_to_(*Length, *Length) PCHAR Buffer,
    _Inout_ PINT Length)
{
    DWORD Size = MAXDWORD;

    if (*Length < (INT)sizeof(Size))
        return WSAEFAULT;
    if (Context->SocketType != SOCK_STREAM)
    {
        Size = Context->AddressFamily == AF_INET6 ? 65535 : 65535 - 20;
        if (Context->SocketType == SOCK_DGRAM)
            Size -= 8;
    }
    RtlCopyMemory(Buffer, &Size, sizeof(Size));
    *Length = sizeof(Size);
    return NO_ERROR;
}

static INT
IsMultipath(
    _In_ const SOCKET_CONTEXT *Context,
    _In_ PCSOCKET_HANDLES Handles,
    _Out_writes_bytes_to_(*Length, *Length) PCHAR Buffer,
    _Inout_ PINT Length)
{
    INT Active = 0;
    DWORD Returned;

    if (Context->SocketType != SOCK_STREAM)
        return WSAENOPROTOOPT;
    if (*Length < (INT)sizeof(Active))
        return WSAEFAULT;
    if (Handles->Connection &&
        (!DeviceIoControl(Handles->Connection, IOCTL_LIBERNT_TCP_IS_MPTCP, NULL, 0, &Active, sizeof(Active), &Returned, NULL) ||
         Returned != sizeof(Active)))
        return WSAEINVAL;
    RtlCopyMemory(Buffer, &Active, sizeof(Active));
    *Length = sizeof(Active);
    return NO_ERROR;
}

INT
WINAPI
WSHGetSocketInformation(
    _In_ PVOID HelperDllSocketContext,
    _In_ SOCKET SocketHandle,
    _In_opt_ HANDLE TdiAddressObjectHandle,
    _In_opt_ HANDLE TdiConnectionObjectHandle,
    _In_ INT Level,
    _In_ INT OptionName,
    _Out_writes_bytes_to_opt_(*OptionLength, *OptionLength) PCHAR OptionValue,
    _Inout_ LPINT OptionLength)
{
    const SOCKET_HANDLES Handles = { TdiAddressObjectHandle, TdiConnectionObjectHandle };
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    PCSOCKET_OPTION Option;
    ULONG Side = 0;
    INT Error;

    UNREFERENCED_PARAMETER(SocketHandle);
    if (!OptionLength)
        return WSAEFAULT;
    if (Level == SOL_INTERNAL)
    {
        if (OptionName != SO_CONTEXT)
            return WSAENOPROTOOPT;
        if (OptionValue && *OptionLength < (INT)sizeof(Context))
            return WSAEFAULT;
        if (OptionValue)
            RtlCopyMemory(OptionValue, &Context, sizeof(Context));
        *OptionLength = sizeof(Context);
        return NO_ERROR;
    }
    if (!OptionValue)
        return WSAEFAULT;
    if (Level == SOL_SOCKET && OptionName == SO_MAX_MSG_SIZE)
        return GetLargestMessage(Context, OptionValue, OptionLength);
    if (Level == IPPROTO_TCP && OptionName == TCP_IS_MPTCP)
        return IsMultipath(Context, &Handles, OptionValue, OptionLength);
    if (IsIpLevel(Level))
    {
        if (OptionName == IP_OPTIONS || OptionName == IP_RTHDR)
        {
            *OptionLength = 0;
            return NO_ERROR;
        }
        if (OptionName == IP_GET_IFLIST)
            return WSAEINVAL;
        /* TODO: the largest packet of the path of a connected socket */
        if (OptionName == (Level == IPPROTO_IP ? IP_MTU : IPV6_MTU))
            return WSAENOTCONN;
        Side = OptionName == IPV6_V6ONLY ? 0 : SideOfLevel(Context, Level);
    }
    Error = FindOptionOfLevel(Context, Level, OptionName, &Option);
    if (Error != NO_ERROR)
        return Error;
    return ReturnValue(Option, Context->Values[Side][Option - Options], OptionValue, OptionLength);
}

/* Destinations and the way to them */

typedef DWORD
(WINAPI *PGET_BEST_ROUTE2)(NET_LUID *, NET_IFINDEX, const SOCKADDR_INET *, const SOCKADDR_INET *, ULONG, PMIB_IPFORWARD_ROW2,
                           SOCKADDR_INET *);

static PGET_BEST_ROUTE2
LoadBestRoute(VOID)
{
    static PGET_BEST_ROUTE2 GetBestRoute;
    HMODULE Library;

    if (!GetBestRoute)
    {
        Library = LoadLibraryW(L"iphlpapi.dll");
        if (Library)
            GetBestRoute = (PGET_BEST_ROUTE2)GetProcAddress(Library, "GetBestRoute2");
    }
    return GetBestRoute;
}

/* The address that the socket would send from to reach the destination */
static INT
QueryRoute(
    _In_ const SOCKET_CONTEXT *Context,
    _In_reads_bytes_opt_(InputLength) const VOID *Input,
    _In_ DWORD InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ DWORD OutputLength,
    _Out_ PDWORD Returned)
{
    BOOLEAN Is6 = Context->AddressFamily == AF_INET6;
    DWORD Length = Is6 ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN);
    SOCKADDR_INET Destination = { 0 }, Source = { 0 };
    PGET_BEST_ROUTE2 GetBestRoute;
    MIB_IPFORWARD_ROW2 Route;

    if (!Input || InputLength < Length)
        return WSAEINVAL;
    RtlCopyMemory(&Destination, Input, Length);
    if (Destination.si_family != Context->AddressFamily)
        return WSAEAFNOSUPPORT;
    if (Is6 ? IN6_IS_ADDR_UNSPECIFIED(&Destination.Ipv6.sin6_addr) : Destination.Ipv4.sin_addr.s_addr == INADDR_ANY)
        return WSAEINVAL;
    *Returned = Length;
    if (!Output || OutputLength < Length)
        return WSAEFAULT;

    GetBestRoute = LoadBestRoute();
    if (!GetBestRoute || GetBestRoute(NULL, 0, NULL, &Destination, 0, &Route, &Source) != NO_ERROR)
    {
        *Returned = 0;
        return WSAENETUNREACH;
    }
    /* The port is at the same place in both */
    Source.Ipv4.sin_port = 0;
    RtlCopyMemory(Output, &Source, Length);
    return NO_ERROR;
}

/* RFC 6724: the order in which a client tries the addresses of a server */

#define SCOPE_LINK 2
#define SCOPE_SITE 5
#define SCOPE_GLOBAL 14

typedef struct _DESTINATION
{
    SOCKADDR_IN6 Address;
    IN6_ADDR Source;
    BOOLEAN Usable;
    ULONG Index;
    PSOCKADDR_IN6 Original;
} DESTINATION, *PDESTINATION;

typedef const DESTINATION *PCDESTINATION;

typedef struct _PREFIX_POLICY
{
    IN6_ADDR Prefix;
    UCHAR Length;
    UCHAR Precedence;
    UCHAR Label;
} PREFIX_POLICY;

typedef const PREFIX_POLICY *PCPREFIX_POLICY;

/* The last one takes every address */
static const PREFIX_POLICY Policies[] =
{
    { {{{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }}}, 128, 50, 0 },
    { {{{ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff }}}, 96, 35, 4 },
    { {{{ 0 }}}, 96, 1, 3 },
    { {{{ 0x20, 0x01, 0, 0 }}}, 32, 5, 5 },
    { {{{ 0x20, 0x02 }}}, 16, 30, 2 },
    { {{{ 0x3f, 0xfe }}}, 16, 1, 12 },
    { {{{ 0xfe, 0xc0 }}}, 10, 1, 11 },
    { {{{ 0xfc }}}, 7, 3, 13 },
    { {{{ 0 }}}, 0, 40, 1 }
};

static ULONG
CommonPrefix(
    _In_ const IN6_ADDR *First,
    _In_ const IN6_ADDR *Second)
{
    ULONG Bit;

    for (Bit = 0; Bit < 128; Bit++)
    {
        if ((First->u.Byte[Bit / 8] ^ Second->u.Byte[Bit / 8]) & (0x80 >> (Bit % 8)))
            break;
    }
    return Bit;
}

static PCPREFIX_POLICY
PolicyOf(
    _In_ const IN6_ADDR *Address)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Policies) - 1; i++)
    {
        if (CommonPrefix(Address, &Policies[i].Prefix) >= Policies[i].Length)
            break;
    }
    return &Policies[i];
}

static ULONG
ScopeOf(
    _In_ const IN6_ADDR *Address)
{
    const UCHAR *Bytes = Address->u.Byte;

    if (IN6_IS_ADDR_MULTICAST(Address))
        return Bytes[1] & 0x0f;
    if (IN6_IS_ADDR_LOOPBACK(Address) || IN6_IS_ADDR_LINKLOCAL(Address))
        return SCOPE_LINK;
    if (IN6_IS_ADDR_SITELOCAL(Address))
        return SCOPE_SITE;
    if (IN6_IS_ADDR_V4MAPPED(Address) && (Bytes[12] == 127 || (Bytes[12] == 169 && Bytes[13] == 254)))
        return SCOPE_LINK;
    return SCOPE_GLOBAL;
}

static int
__cdecl
CompareDestinations(
    _In_ const void *First,
    _In_ const void *Second)
{
    PCDESTINATION A = First, B = Second;
    const IN6_ADDR *AddressA = &A->Address.sin6_addr, *AddressB = &B->Address.sin6_addr;
    PCPREFIX_POLICY PolicyA = PolicyOf(AddressA), PolicyB = PolicyOf(AddressB);
    ULONG ScopeA = ScopeOf(AddressA), ScopeB = ScopeOf(AddressB), PrefixA, PrefixB;
    BOOLEAN MatchA, MatchB;

    if (A->Usable != B->Usable)
        return A->Usable ? -1 : 1;
    if (A->Usable)
    {
        MatchA = ScopeA == ScopeOf(&A->Source);
        MatchB = ScopeB == ScopeOf(&B->Source);
        if (MatchA != MatchB)
            return MatchA ? -1 : 1;
        MatchA = PolicyA->Label == PolicyOf(&A->Source)->Label;
        MatchB = PolicyB->Label == PolicyOf(&B->Source)->Label;
        if (MatchA != MatchB)
            return MatchA ? -1 : 1;
    }
    if (PolicyA->Precedence != PolicyB->Precedence)
        return PolicyA->Precedence > PolicyB->Precedence ? -1 : 1;
    if (ScopeA != ScopeB)
        return ScopeA < ScopeB ? -1 : 1;
    if (A->Usable && !IN6_IS_ADDR_V4MAPPED(AddressA) && !IN6_IS_ADDR_V4MAPPED(AddressB))
    {
        PrefixA = CommonPrefix(AddressA, &A->Source);
        PrefixB = CommonPrefix(AddressB, &B->Source);
        if (PrefixA != PrefixB)
            return PrefixA > PrefixB ? -1 : 1;
    }
    return A->Index < B->Index ? -1 : A->Index > B->Index;
}

typedef struct _ROUTE_DEVICES
{
    HANDLE Ip;
    HANDLE Ip6;
} ROUTE_DEVICES, *PROUTE_DEVICES;

static BOOLEAN
QueryRouteDevice(
    _Inout_ PHANDLE Device,
    _In_ PCWSTR Path,
    _In_ ULONG Code,
    _Inout_updates_bytes_(Size) PVOID Query,
    _In_ ULONG Size)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Iosb;

    if (!*Device)
    {
        RtlInitUnicodeString(&Name, Path);
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        if (!NT_SUCCESS(NtOpenFile(Device, SYNCHRONIZE, &Attributes, &Iosb, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   FILE_SYNCHRONOUS_IO_NONALERT)))
        {
            *Device = NULL;
            return FALSE;
        }
    }
    return NT_SUCCESS(NtDeviceIoControlFile(*Device, NULL, NULL, NULL, &Iosb, Code, Query, Size, Query, Size));
}

static VOID
CloseRouteDevices(
    _In_ const ROUTE_DEVICES *Devices)
{
    if (Devices->Ip)
        NtClose(Devices->Ip);
    if (Devices->Ip6)
        NtClose(Devices->Ip6);
}

/* Finds the source for a destination, and the interface of one that is only valid on its link or site */
static BOOLEAN
ResolveDestination(
    _Inout_ PROUTE_DEVICES Devices,
    _Inout_ PDESTINATION Destination)
{
    PSOCKADDR_IN6 Address = &Destination->Address;
    IP_BEST_SOURCE Query4 = { 0 };
    IP6_BEST_ROUTE Query6 = { 0 };

    RtlZeroMemory(&Destination->Source, sizeof(Destination->Source));
    if (IN6_IS_ADDR_V4MAPPED(&Address->sin6_addr))
    {
        RtlCopyMemory(&Query4.Destination, &Address->sin6_addr.u.Byte[12], sizeof(Query4.Destination));
        if (!QueryRouteDevice(&Devices->Ip, L"\\Device\\Ip", IOCTL_IP_GET_BEST_SOURCE, &Query4, sizeof(Query4)))
            return FALSE;
        Destination->Source.u.Byte[10] = Destination->Source.u.Byte[11] = 0xff;
        RtlCopyMemory(&Destination->Source.u.Byte[12], &Query4.Source, sizeof(Query4.Source));
        return TRUE;
    }

    if (Address->sin6_scope_id && !IN6_IS_ADDR_LINKLOCAL(&Address->sin6_addr))
        return FALSE;
    RtlCopyMemory(Query6.Destination, &Address->sin6_addr, sizeof(Query6.Destination));
    Query6.ScopeId = Address->sin6_scope_id;
    if (!QueryRouteDevice(&Devices->Ip6, L"\\Device\\Ip6", IOCTL_IP6_GET_BEST_ROUTE, &Query6, sizeof(Query6)))
        return FALSE;
    RtlCopyMemory(&Destination->Source, Query6.Source, sizeof(Destination->Source));
    if (!Address->sin6_scope_id && (IN6_IS_ADDR_LINKLOCAL(&Address->sin6_addr) || IN6_IS_ADDR_SITELOCAL(&Address->sin6_addr)))
        Address->sin6_scope_id = Query6.InterfaceIndex;
    return TRUE;
}

/* Leaves out the addresses that lead nowhere because their interface is not known */
static INT
CollectDestinations(
    _In_reads_(Count) const SOCKET_ADDRESS *Addresses,
    _In_ ULONG Count,
    _Inout_ PROUTE_DEVICES Devices,
    _Out_writes_to_(Count, *Kept) PDESTINATION Destinations,
    _Out_ PULONG Kept)
{
    PDESTINATION Destination = Destinations;
    PSOCKADDR_IN6 Address;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        Address = (PSOCKADDR_IN6)Addresses[i].lpSockaddr;
        if (!Address || Addresses[i].iSockaddrLength < (INT)sizeof(*Address) || Address->sin6_family != AF_INET6)
            return WSAEINVAL;
        Destination->Address = *Address;
        Destination->Index = i;
        Destination->Original = Address;
        Destination->Usable = ResolveDestination(Devices, Destination);
        if (Destination->Usable || Address->sin6_scope_id ||
            (!IN6_IS_ADDR_LINKLOCAL(&Address->sin6_addr) && !IN6_IS_ADDR_SITELOCAL(&Address->sin6_addr)))
            Destination++;
    }
    *Kept = (ULONG)(Destination - Destinations);
    return NO_ERROR;
}

/* The answer names the addresses of the caller in their new order. It may take the place of the list itself */
static INT
WSHIoctl_AddressListSort(
    _In_reads_bytes_(InputLength) PVOID InputBuffer,
    _In_ DWORD InputLength,
    _Out_writes_bytes_(OutputLength) PVOID OutputBuffer,
    _In_ DWORD OutputLength,
    _Out_ PDWORD Returned)
{
    const DWORD Header = FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address);
    PSOCKET_ADDRESS_LIST Input = InputBuffer, Output = OutputBuffer;
    ROUTE_DEVICES Devices = { NULL, NULL };
    PDESTINATION Destinations;
    ULONG Count, Kept = 0, i;
    INT Error;

    *Returned = 0;
    if (!Input)
        return WSAEFAULT;
    if (InputLength < Header || Input->iAddressCount < 0 ||
        (ULONG)Input->iAddressCount > (InputLength - Header) / sizeof(SOCKET_ADDRESS))
        return WSAEINVAL;
    Count = Input->iAddressCount;
    if (!Output || OutputLength < Header + Count * sizeof(SOCKET_ADDRESS))
        return WSAEINVAL;
    Destinations = HeapAlloc(GetProcessHeap(), 0, max(Count, 1) * sizeof(*Destinations));
    if (!Destinations)
        return WSAENOBUFS;

    _SEH2_TRY
    {
        Error = CollectDestinations(Input->Address, Count, &Devices, Destinations, &Kept);
        if (Error == NO_ERROR)
        {
            qsort(Destinations, Kept, sizeof(*Destinations), CompareDestinations);
            for (i = 0; i < Kept; i++)
            {
                Destinations[i].Original->sin6_scope_id = Destinations[i].Address.sin6_scope_id;
                Output->Address[i].lpSockaddr = (LPSOCKADDR)Destinations[i].Original;
                Output->Address[i].iSockaddrLength = sizeof(SOCKADDR_IN6);
            }
            Output->iAddressCount = Kept;
            *Returned = Header + Kept * sizeof(SOCKET_ADDRESS);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    CloseRouteDevices(&Devices);
    HeapFree(GetProcessHeap(), 0, Destinations);
    return Error;
}

/* Control codes */

/* Input that cannot be read comes before every other error */
static INT
CopyInput(
    _Out_writes_bytes_(Size) PVOID Target,
    _In_ DWORD Size,
    _In_reads_bytes_opt_(Length) const VOID *Input,
    _In_ DWORD Length)
{
    if (!Length)
        return NO_ERROR;
    if (!Input)
        return WSAEFAULT;
    RtlCopyMemory(Target, Input, min(Length, Size));
    return NO_ERROR;
}

static INT
SetKeepAlive(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_reads_bytes_opt_(Length) const VOID *Input,
    _In_ DWORD Length)
{
    struct tcp_keepalive Values = { 0 };
    INT Error;

    Error = CopyInput(&Values, sizeof(Values), Input, Length);
    if (Error != NO_ERROR)
        return Error;
    if (Context->SocketType != SOCK_STREAM)
        return WSAEOPNOTSUPP;
    if (Length < sizeof(Values))
        return WSAEFAULT;

    /* The times only count together with the value that switches it on */
    if (Values.onoff != 1)
    {
        Values.onoff = FALSE;
        Values.keepalivetime = *ValueOf(Context, 0, IPPROTO_TCP, TCP_KEEPALIVE);
        Values.keepaliveinterval = *ValueOf(Context, 0, IPPROTO_TCP, TCP_KEEPINTVL);
    }
    Error = SubmitRequest(Context, Handles, INFO_TYPE_CONNECTION, TCP_SOCKET_KEEPALIVEVALS, &Values, sizeof(Values));
    if (Error != NO_ERROR)
        return Error;
    *ValueOf(Context, 0, SOL_SOCKET, SO_KEEPALIVE) = Values.onoff;
    *ValueOf(Context, 0, IPPROTO_TCP, TCP_KEEPALIVE) = Values.keepalivetime;
    *ValueOf(Context, 0, IPPROTO_TCP, TCP_KEEPINTVL) = Values.keepaliveinterval;
    return NO_ERROR;
}

static INT
SetInitialRto(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_reads_bytes_opt_(Length) const VOID *Input,
    _In_ DWORD Length)
{
    /* The transport takes it for the address, whose connections start with it */
    const SOCKET_HANDLES OfAddress = { Handles->Address, NULL };
    TCP_INITIAL_RTO_PARAMETERS Parameters = { 0 };
    USHORT Attempts = 0;
    ULONG Value;
    INT Error;

    Error = CopyInput(&Parameters, sizeof(Parameters), Input, Length);
    if (Error != NO_ERROR)
        return Error;
    if (Context->SocketType != SOCK_STREAM)
        return WSAEOPNOTSUPP;
    if (Length < sizeof(Parameters))
        return WSAEFAULT;

    if (Parameters.Rtt == TCP_INITIAL_RTO_UNSPECIFIED_RTT)
        Parameters.Rtt = TCP_INITIAL_RTO_DEFAULT_RTT;
    if (Parameters.MaxSynRetransmissions == TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS)
        Attempts = 1;
    else if (Parameters.MaxSynRetransmissions != TCP_INITIAL_RTO_UNSPECIFIED_MAX_SYN_RETRANSMISSIONS &&
             Parameters.MaxSynRetransmissions != TCP_INITIAL_RTO_DEFAULT_MAX_SYN_RETRANSMISSIONS)
        Attempts = Parameters.MaxSynRetransmissions + 1;

    Value = MAKELONG(Parameters.Rtt, Attempts);
    Error = SubmitRequest(Context, &OfAddress, INFO_TYPE_CONNECTION, TCP_SOCKET_INITIAL_RTO, &Value, sizeof(Value));
    if (Error == NO_ERROR)
        SetLastError(NO_ERROR);
    return Error;
}

/* Whether an answer that nobody listens to makes the next receive fail. Only the first byte counts */
static INT
SetUdpReports(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ DWORD Code,
    _In_reads_bytes_opt_(Length) const VOID *Input,
    _In_ DWORD Length)
{
    BOOLEAN Byte = FALSE;
    ULONG Report;

    if (!Length || CopyInput(&Byte, sizeof(Byte), Input, Length) != NO_ERROR)
        return WSAEFAULT;
    Report = Byte != 0;
    if (Context->SocketType == SOCK_STREAM)
        return WSAEINVAL;
    /* TODO: SIO_UDP_NETRESET, the transport does not report an expired packet */
    if (Code == SIO_UDP_NETRESET)
        return NO_ERROR;
    return SubmitRequest(Context, Handles, INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_UDP_CONNRESET, &Report, sizeof(Report));
}

/* These two are other names for options of the family of the socket */
static INT
SetMulticastOption(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ INT Name,
    _In_reads_bytes_opt_(Length) const VOID *Input,
    _In_ DWORD Length)
{
    PCSOCKET_OPTION Option;
    ULONG Value;
    INT Error;

    Error = FindOption(Context, IPPROTO_IP, Name, &Option);
    if (Error == NO_ERROR)
        Error = CopyInput(&Value, sizeof(Value), Input, Length);
    if (Error != NO_ERROR)
        return Error;
    return SetOption(Context, Handles, Option, Context->AddressFamily == AF_INET6, &Value, min(Length, sizeof(Value)));
}

static INT
GetBroadcastAddress(
    _In_ PSOCKET_CONTEXT Context,
    _Out_writes_bytes_opt_(Length) PVOID Output,
    _In_ DWORD Length,
    _Out_ PDWORD Returned)
{
    INT Size = min(Length, MAXLONG), Error;

    if (Context->SocketType == SOCK_STREAM)
        return WSAEINVAL;
    Error = WSHGetBroadcastSockaddr(Context, Output, &Size);
    if (Error == NO_ERROR)
        *Returned = Size;
    return Error;
}

static INT
Control(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_ PCSOCKET_HANDLES Handles,
    _In_ DWORD Code,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ DWORD InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ DWORD OutputLength,
    _Inout_ PDWORD Returned,
    _Out_ PBOOL NeedsCompletion)
{
    switch (Code)
    {
        case SIO_GET_INTERFACE_LIST:
            if (Context->AddressFamily != AF_INET)
                return WSAEINVAL;
            return WSHIoctl_GetInterfaceList(Output, OutputLength, Returned, NeedsCompletion);
        case SIO_ROUTING_INTERFACE_QUERY:
            return QueryRoute(Context, Input, InputLength, Output, OutputLength, Returned);
        case SIO_ADDRESS_LIST_SORT:
            if (Context->AddressFamily != AF_INET6)
                return Input ? WSAEINVAL : WSAEFAULT;
            return WSHIoctl_AddressListSort(Input, InputLength, Output, OutputLength, Returned);
        case SIO_GET_BROADCAST_ADDRESS:
            return GetBroadcastAddress(Context, Output, OutputLength, Returned);
        case SIO_KEEPALIVE_VALS:
            return SetKeepAlive(Context, Handles, Input, InputLength);
        case SIO_TCP_INITIAL_RTO:
            return SetInitialRto(Context, Handles, Input, InputLength);
        case SIO_UDP_CONNRESET:
        case SIO_UDP_NETRESET:
            return SetUdpReports(Context, Handles, Code, Input, InputLength);
        case SIO_MULTIPOINT_LOOPBACK:
            return SetMulticastOption(Context, Handles, IP_MULTICAST_LOOP, Input, InputLength);
        case SIO_MULTICAST_SCOPE:
            return SetMulticastOption(Context, Handles, IP_MULTICAST_TTL, Input, InputLength);
        case SIO_ENABLE_CIRCULAR_QUEUEING:
            /* FIXME: a full queue still drops the newest datagram */
            return Context->SocketType == SOCK_STREAM ? WSAEINVAL : NO_ERROR;
        case SIO_RCVALL:
        case SIO_RCVALL_MCAST:
        case SIO_RCVALL_IGMPMCAST:
            /* TODO: a raw socket that receives every packet of its interface */
            return WSAEINVAL;
        case SIO_ASSOCIATE_HANDLE:
        case SIO_TRANSLATE_HANDLE:
            return WSAENOPROTOOPT;
    }
    /* TODO: SIO_ROUTING_INTERFACE_CHANGE and the quality of service codes */
    return WSAEOPNOTSUPP;
}

INT
WINAPI
WSHIoctl(
    _In_ PVOID HelperDllSocketContext,
    _In_ SOCKET SocketHandle,
    _In_opt_ HANDLE TdiAddressObjectHandle,
    _In_opt_ HANDLE TdiConnectionObjectHandle,
    _In_ DWORD IoControlCode,
    _In_reads_bytes_opt_(InputBufferLength) LPVOID InputBuffer,
    _In_ DWORD InputBufferLength,
    _Out_writes_bytes_opt_(OutputBufferLength) LPVOID OutputBuffer,
    _In_ DWORD OutputBufferLength,
    _Out_ LPDWORD NumberOfBytesReturned,
    _In_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE CompletionRoutine,
    _Out_ LPBOOL NeedsCompletion)
{
    const SOCKET_HANDLES Handles = { TdiAddressObjectHandle, TdiConnectionObjectHandle };
    INT Error;

    UNREFERENCED_PARAMETER(SocketHandle);
    UNREFERENCED_PARAMETER(CompletionRoutine);
    *NumberOfBytesReturned = 0;
    *NeedsCompletion = Overlapped != NULL;
    _SEH2_TRY
    {
        Error = Control(HelperDllSocketContext, &Handles, IoControlCode, InputBuffer, InputBufferLength, OutputBuffer,
                        OutputBufferLength, NumberOfBytesReturned, NeedsCompletion);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

/* The life of a socket */

INT
WINAPI
WSHOpenSocket2(
    _Inout_ PINT AddressFamily,
    _Inout_ PINT SocketType,
    _Inout_ PINT Protocol,
    _In_ GROUP Group,
    _In_ DWORD Flags,
    _Out_ PUNICODE_STRING TransportDeviceName,
    _Outptr_ PVOID *HelperDllSocketContext,
    _Out_ PDWORD NotificationEvents)
{
    BOOLEAN Is6 = *AddressFamily == AF_INET6;
    INT Type = *SocketType, Number = *Protocol;
    WCHAR Name[DEVICE_NAME_ROOM];
    PSOCKET_CONTEXT Context;

    UNREFERENCED_PARAMETER(Group);
    UNREFERENCED_PARAMETER(Flags);
    if (*AddressFamily != AF_INET && !Is6)
        return WSAEINVAL;
    if (!Type)
        Type = Number == IPPROTO_TCP ? SOCK_STREAM : Number == IPPROTO_UDP ? SOCK_DGRAM : 0;
    if (!Number)
        Number = Type == SOCK_STREAM ? IPPROTO_TCP : Type == SOCK_DGRAM ? IPPROTO_UDP : 0;

    if (Type == SOCK_STREAM && Number == IPPROTO_TCP)
        wcscpy(Name, Is6 ? L"\\Device\\Tcp6" : L"\\Device\\Tcp");
    else if (Type == SOCK_STREAM && Number == IPPROTO_MPTCP)
        _snwprintf(Name, ARRAYSIZE(Name), Is6 ? L"\\Device\\Tcp6\\%d" : L"\\Device\\Tcp\\%d", Number);
    else if (Type == SOCK_DGRAM && Number == IPPROTO_UDP)
        wcscpy(Name, Is6 ? L"\\Device\\Udp6" : L"\\Device\\Udp");
    else if (Type == SOCK_RAW && Number >= 0 && Number <= MAXUCHAR && !Is6)
        _snwprintf(Name, ARRAYSIZE(Name), L"\\Device\\RawIp\\%d", Number);
    else
        /* TODO: raw IPv6 sockets, the transport has no device for them */
        return Is6 && Type != SOCK_STREAM && Type != SOCK_DGRAM ? WSAESOCKTNOSUPPORT : WSAEINVAL;

    Context = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Context));
    if (!Context)
        return WSAENOBUFS;
    if (!RtlCreateUnicodeString(TransportDeviceName, Name))
    {
        HeapFree(GetProcessHeap(), 0, Context);
        return WSAENOBUFS;
    }
    Context->AddressFamily = *AddressFamily;
    Context->SocketType = Type;
    Context->Protocol = Number;
    Context->SocketState = SocketStateCreated;
    SetDefaults(Context);

    *SocketType = Type;
    *Protocol = Number;
    *HelperDllSocketContext = Context;
    *NotificationEvents = WSH_NOTIFY_CLOSE | WSH_NOTIFY_BIND;
    return NO_ERROR;
}

INT
WINAPI
WSHOpenSocket(
    _Inout_ PINT AddressFamily,
    _Inout_ PINT SocketType,
    _Inout_ PINT Protocol,
    _Out_ PUNICODE_STRING TransportDeviceName,
    _Out_ PVOID HelperDllSocketContext,
    _Out_ PDWORD NotificationEvents)
{
    return WSHOpenSocket2(AddressFamily, SocketType, Protocol, 0, 0, TransportDeviceName, HelperDllSocketContext, NotificationEvents);
}

/* What was asked for before the socket had an address goes out in the order it came. No caller waits for an answer */
static VOID
EmptyQueue(
    _Inout_ PSOCKET_CONTEXT Context,
    _In_opt_ HANDLE Address)
{
    PQUEUED_REQUEST Queued;

    while ((Queued = Context->RequestQueue) != NULL)
    {
        Context->RequestQueue = Queued->Next;
        if (Address)
        {
            Queued->Info->ID.toi_entity.tei_entity = Context->AddrFileEntityType;
            Queued->Info->ID.toi_entity.tei_instance = Context->AddrFileInstance;
            SendRequest(Address, Queued->Info);
        }
        FreeQueued(Queued);
    }
}

INT
WINAPI
WSHNotify(
    _In_ PVOID HelperDllSocketContext,
    _In_ SOCKET SocketHandle,
    _In_opt_ HANDLE TdiAddressObjectHandle,
    _In_opt_ HANDLE TdiConnectionObjectHandle,
    _In_ DWORD NotifyEvent)
{
    PSOCKET_CONTEXT Context = HelperDllSocketContext;

    UNREFERENCED_PARAMETER(SocketHandle);
    UNREFERENCED_PARAMETER(TdiConnectionObjectHandle);
    if (NotifyEvent == WSH_NOTIFY_CLOSE)
    {
        EmptyQueue(Context, NULL);
        CloseMembershipHandle(Context);
        HeapFree(GetProcessHeap(), 0, Context);
    }
    else if (NotifyEvent == WSH_NOTIFY_BIND)
    {
        if (Context->SocketType == SOCK_STREAM)
            Context->AddrFileEntityType = CO_TL_ENTITY;
        else if (Context->SocketType == SOCK_RAW && Context->Protocol == IPPROTO_ICMP)
            Context->AddrFileEntityType = ER_ENTITY;
        else
            Context->AddrFileEntityType = CL_TL_ENTITY;
        Context->AddrFileInstance = TRANSPORT_INSTANCE;
        Context->SocketState = SocketStateBound;
        /* The address joins the groups before the handle that held them lets go */
        EmptyQueue(Context, TdiAddressObjectHandle);
        CloseMembershipHandle(Context);
    }
    return NO_ERROR;
}

INT
WINAPI
WSHJoinLeaf(
    _In_ PVOID HelperDllSocketContext,
    _In_ SOCKET SocketHandle,
    _In_opt_ HANDLE TdiAddressObjectHandle,
    _In_opt_ HANDLE TdiConnectionObjectHandle,
    _In_opt_ PVOID LeafHelperDllSocketContext,
    _In_ SOCKET LeafSocketHandle,
    _In_reads_bytes_(SockaddrLength) PSOCKADDR Sockaddr,
    _In_ DWORD SockaddrLength,
    _In_opt_ LPWSABUF CallerData,
    _In_opt_ LPWSABUF CalleeData,
    _In_opt_ LPQOS SocketQOS,
    _In_opt_ LPQOS GroupQOS,
    _In_ DWORD Flags)
{
    const SOCKET_HANDLES Handles = { TdiAddressObjectHandle, TdiConnectionObjectHandle };
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    BOOLEAN Is6 = Context->AddressFamily == AF_INET6;
    struct ipv6_mreq Group6 = { 0 };
    struct ip_mreq Group4 = { 0 };

    UNREFERENCED_PARAMETER(SocketHandle);
    UNREFERENCED_PARAMETER(Flags);
    if (Context->SocketType == SOCK_STREAM || LeafHelperDllSocketContext || LeafSocketHandle != INVALID_SOCKET || !Sockaddr ||
        SockaddrLength < (Is6 ? sizeof(SOCKADDR_IN6) : sizeof(SOCKADDR_IN)) || Sockaddr->sa_family != Context->AddressFamily ||
        (CallerData && CallerData->len) || (CalleeData && CalleeData->len) || SocketQOS || GroupQOS)
        return WSAEINVAL;

    if (Is6)
    {
        Group6.ipv6mr_multiaddr = ((PSOCKADDR_IN6)Sockaddr)->sin6_addr;
        return ChangeMembership(Context, &Handles, 1, TRUE, &Group6, sizeof(Group6));
    }
    Group4.imr_multiaddr = ((PSOCKADDR_IN)Sockaddr)->sin_addr;
    return ChangeMembership(Context, &Handles, 0, TRUE, &Group4, sizeof(Group4));
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
