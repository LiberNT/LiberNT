/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS WinSock Helper DLL for TCP/IP
 * FILE:        wshtcpip.c
 * PURPOSE:     DLL entry
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 *              Ahmed ARIF (arif.ing@outlook.com)
 * REVISIONS:
 *   CSH 01/09-2000 Created
 */
#include "wshtcpip.h"
#include <netioapi.h>
#include <mswsock.h>
#include <iofuncs.h>
#include <obfuncs.h>
#include <tcpip_undoc.h>
#include <libernt/ws2mptcp.h>
#include <stdlib.h>
#define NDEBUG
#include <debug.h>

BOOL
EXPORT
DllMain(HANDLE hInstDll,
        ULONG dwReason,
        PVOID Reserved)
{
    DPRINT("DllMain of wshtcpip.dll\n");

    switch (dwReason) {
    case DLL_PROCESS_ATTACH:
        /* Don't need thread attach notifications
           so disable them to improve performance */
        DisableThreadLibraryCalls(hInstDll);
        break;

    case DLL_THREAD_ATTACH:
        break;

    case DLL_THREAD_DETACH:
        break;

    case DLL_PROCESS_DETACH:
        break;
    }
    return TRUE;
}


INT
EXPORT
WSHAddressToString(
    IN      LPSOCKADDR Address,
    IN      INT AddressLength,
    IN      LPWSAPROTOCOL_INFOW ProtocolInfo    OPTIONAL,
    OUT     LPWSTR AddressString,
    IN OUT  LPDWORD AddressStringLength)
{
    UNIMPLEMENTED;

    return NO_ERROR;
}


INT
EXPORT
WSHEnumProtocols(
    IN      LPINT lpiProtocols  OPTIONAL,
    IN      LPWSTR lpTransportKeyName,
    IN OUT  LPVOID lpProtocolBuffer,
    IN OUT  LPDWORD lpdwBufferLength)
{
    UNIMPLEMENTED;

    return NO_ERROR;
}


INT
EXPORT
WSHGetBroadcastSockaddr(
    IN  PVOID HelperDllSocketContext,
    OUT PSOCKADDR Sockaddr,
    OUT PINT SockaddrLength)
{
    INT Size = 2 * sizeof(UINT);

    if (*SockaddrLength < Size)
    {
        DPRINT1("Socket address length too small: %d\n", *SockaddrLength);
        return WSAEFAULT;
    }

    RtlZeroMemory(Sockaddr, *SockaddrLength);

    Sockaddr->sa_family = AF_INET;
    *((PUINT)Sockaddr->sa_data) = INADDR_BROADCAST;

    /* *SockaddrLength = Size; */

    return NO_ERROR;
}


INT
EXPORT
WSHGetProviderGuid(
    IN  LPWSTR ProviderName,
    OUT LPGUID ProviderGuid)
{
    UNIMPLEMENTED;

    return NO_ERROR;
}


/*
Document from OSR how WSHGetSockaddrType works
http://www.osronline.com/ddkx/network/37wshfun_5lyq.htm
*/

INT
EXPORT
WSHGetSockaddrType(
    IN  PSOCKADDR Sockaddr,
    IN  DWORD SockaddrLength,
    OUT PSOCKADDR_INFO SockaddrInfo)
{
    PSOCKADDR_IN ipv4 = (PSOCKADDR_IN)Sockaddr;

    if (ipv4 && SockaddrInfo && ipv4->sin_family == AF_INET6)
    {
        PSOCKADDR_IN6 ipv6 = (PSOCKADDR_IN6)Sockaddr;

        if (SockaddrLength < sizeof(SOCKADDR_IN6))
            return WSAEFAULT;

        if (IN6_IS_ADDR_UNSPECIFIED(&ipv6->sin6_addr))
            SockaddrInfo->AddressInfo = SockaddrAddressInfoWildcard;
        else if (IN6_IS_ADDR_LOOPBACK(&ipv6->sin6_addr))
            SockaddrInfo->AddressInfo = SockaddrAddressInfoLoopback;
        else
            SockaddrInfo->AddressInfo = SockaddrAddressInfoNormal;

        if (ntohs(ipv6->sin6_port) == 0)
            SockaddrInfo->EndpointInfo = SockaddrEndpointInfoWildcard;
        else if (ntohs(ipv6->sin6_port) < IPPORT_RESERVED)
            SockaddrInfo->EndpointInfo = SockaddrEndpointInfoReserved;
        else
            SockaddrInfo->EndpointInfo = SockaddrEndpointInfoNormal;

        return NO_ERROR;
    }

    if (!ipv4 || !SockaddrInfo || SockaddrLength < sizeof(SOCKADDR_IN) ||
        ipv4->sin_family != AF_INET)
    {
        DPRINT1("Invalid parameter: %x %x %d %u\n", ipv4, SockaddrInfo, SockaddrLength, (ipv4 ? ipv4->sin_family : 0));
        return WSAEINVAL;
    }

    switch (ntohl(ipv4->sin_addr.s_addr))
    {
      case INADDR_ANY:
           SockaddrInfo->AddressInfo = SockaddrAddressInfoWildcard;
           break;

      case INADDR_BROADCAST:
           SockaddrInfo->AddressInfo = SockaddrAddressInfoBroadcast;
           break;

      case INADDR_LOOPBACK:
           SockaddrInfo->AddressInfo = SockaddrAddressInfoLoopback;
           break;

      default:
           SockaddrInfo->AddressInfo = SockaddrAddressInfoNormal;
	   break;
    }

    if (ntohs(ipv4->sin_port) == 0)
 	SockaddrInfo->EndpointInfo = SockaddrEndpointInfoWildcard;
    else if (ntohs(ipv4->sin_port) < IPPORT_RESERVED)
	SockaddrInfo->EndpointInfo = SockaddrEndpointInfoReserved;
    else
        SockaddrInfo->EndpointInfo = SockaddrEndpointInfoNormal;

    return NO_ERROR;
}

static
void
GetTdiTypeId(
    _In_ INT Level,
    _In_ INT OptionName,
    _Out_ PULONG TdiType,
    _Out_ PULONG TdiId)
{
    switch (Level)
    {
       case SOL_SOCKET:
          *TdiType = INFO_TYPE_CONNECTION;
          switch (OptionName)
          {
             case SO_KEEPALIVE:
                *TdiId = TCP_SOCKET_KEEPALIVE;
                return;
             default:
                break;
          }
          break;

       case IPPROTO_IP:
          *TdiType = INFO_TYPE_ADDRESS_OBJECT;
          switch (OptionName)
          {
             case IP_TTL:
                *TdiId = AO_OPTION_TTL;
                return;

             case IP_MULTICAST_IF:
                *TdiId = AO_OPTION_MCASTIF;
                return;

             case IP_MULTICAST_TTL:
                *TdiId = AO_OPTION_MCASTTTL;
                return;

             case IP_MULTICAST_LOOP:
                *TdiId = AO_OPTION_MCASTLOOP;
                return;

             case IP_ADD_MEMBERSHIP:
                *TdiId = AO_OPTION_ADD_MCAST;
                return;

             case IP_DROP_MEMBERSHIP:
                *TdiId = AO_OPTION_DEL_MCAST;
                return;

             case IP_UNICAST_IF:
                *TdiId = AO_OPTION_IP_UCASTIF;
                return;

             case IP_DONTFRAGMENT:
                 *TdiId = AO_OPTION_IP_DONTFRAGMENT;
                 return;

#if 0
             case IP_RECEIVE_BROADCAST:
                 *TdiId = AO_OPTION_BROADCAST;
                 return;
#endif

             case IP_HDRINCL:
                 *TdiId = AO_OPTION_IP_HDRINCL;
                 return;

             case IP_PKTINFO:
                 *TdiId = AO_OPTION_IP_PKTINFO;
                 return;

             case IP_RECVTTL:
                 *TdiId = AO_OPTION_IP_RECVTTL;
                 return;

             case IP_RECVTOS:
                 *TdiId = AO_OPTION_IP_RECVTOS;
                 return;

             case IP_RECVECN:
                 *TdiId = AO_OPTION_IP_RECVECN;
                 return;

             case IP_RECVDSTADDR:
                 *TdiId = AO_OPTION_IP_RECVDSTADDR;
                 return;

             default:
                break;
          }
          break;

       case IPPROTO_IPV6:
          *TdiType = INFO_TYPE_ADDRESS_OBJECT;
          switch (OptionName)
          {
             case IPV6_ADD_MEMBERSHIP:
                *TdiId = AO_OPTION_ADD_MCAST;
                return;

             case IPV6_DROP_MEMBERSHIP:
                *TdiId = AO_OPTION_DEL_MCAST;
                return;

             case IPV6_PKTINFO:
                *TdiId = AO_OPTION_IPV6_PKTINFO;
                return;

             case IPV6_HOPLIMIT:
                *TdiId = AO_OPTION_IPV6_RECVHOPLIMIT;
                return;

             case IPV6_RECVTCLASS:
                *TdiId = AO_OPTION_IPV6_RECVTCLASS;
                return;

             case IPV6_RECVECN:
                *TdiId = AO_OPTION_IPV6_RECVECN;
                return;

             default:
                break;
          }
          break;

       case IPPROTO_UDP:
          *TdiType = INFO_TYPE_ADDRESS_OBJECT;
          switch (OptionName)
          {
             case UDP_NOCHECKSUM:
                *TdiId = AO_OPTION_XSUM;
                return;

             case UDP_SEND_MSG_SIZE:
                *TdiId = AO_OPTION_UDP_SEND_MSG_SIZE;
                return;

             default:
                break;
          }
          break;

       case IPPROTO_TCP:
          *TdiType = INFO_TYPE_CONNECTION;
          switch (OptionName)
          {
             case TCP_NODELAY:
                 *TdiId = TCP_SOCKET_NODELAY;
                 return;
             default:
                 break;
          }

       default:
          break;
    }

    DPRINT1("Unknown level/option name: %d %d\n", Level, OptionName);
    *TdiType = 0;
    *TdiId = 0;
}

static ULONG
RecvInfoOptionBit(
    _In_ INT OptionName)
{
    switch (OptionName)
    {
        case IP_PKTINFO:
            return 0x1;
        case IP_RECVTTL:
            return 0x2;
        case IP_RECVTOS:
            return 0x4;
        case IP_RECVECN:
            return 0x8;
        case IP_RECVDSTADDR:
            return 0x10;
        default:
            return 0;
    }
}

static BOOLEAN
IsWindowsIpOption(
    _In_ INT OptionName)
{
    switch (OptionName)
    {
        case IP_OPTIONS:
        case IP_HDRINCL:
        case IP_TOS:
        case IP_TTL:
        case IP_MULTICAST_IF:
        case IP_MULTICAST_TTL:
        case IP_MULTICAST_LOOP:
        case IP_ADD_MEMBERSHIP:
        case IP_DROP_MEMBERSHIP:
        case IP_DONTFRAGMENT:
        case IP_ADD_SOURCE_MEMBERSHIP:
        case IP_DROP_SOURCE_MEMBERSHIP:
        case IP_BLOCK_SOURCE:
        case IP_UNBLOCK_SOURCE:
        case IP_PKTINFO:
        case IP_RECVTTL:
        case IP_RECEIVE_BROADCAST:
        case IP_RECVIF:
        case IP_RECVDSTADDR:
        case IP_IFLIST:
        case IP_ADD_IFLIST:
        case IP_DEL_IFLIST:
        case IP_UNICAST_IF:
        case IP_RTHDR:
        case IP_RECVRTHDR:
        case IP_TCLASS:
        case IP_RECVTOS:
        case IP_ORIGINAL_ARRIVAL_IF:
        case IP_RECVECN:
            return TRUE;
        default:
            return FALSE;
    }
}

INT
EXPORT
WSHGetSocketInformation(
    IN  PVOID HelperDllSocketContext,
    IN  SOCKET SocketHandle,
    IN  HANDLE TdiAddressObjectHandle,
    IN  HANDLE TdiConnectionObjectHandle,
    IN  INT Level,
    IN  INT OptionName,
    OUT PCHAR OptionValue,
    OUT LPINT OptionLength)
{
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    if (Level == IPPROTO_IP &&
        (OptionName == IP_MULTICAST_IF || OptionName == IP_MULTICAST_TTL || OptionName == IP_MULTICAST_LOOP))
    {
        if (Context->SocketType != SOCK_DGRAM && Context->SocketType != SOCK_RAW)
            return WSAENOPROTOOPT;
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(ULONG))
            return WSAEFAULT;
        memcpy(OptionValue, OptionName == IP_MULTICAST_IF ? &Context->MulticastInterface :
                            OptionName == IP_MULTICAST_TTL ? &Context->MulticastTTL : &Context->MulticastLoop,
               sizeof(ULONG));
        *OptionLength = sizeof(ULONG);
        return NO_ERROR;
    }
    if (Level == IPPROTO_IP && OptionName == IP_UNICAST_IF)
    {
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(ULONG))
            return WSAEFAULT;
        memcpy(OptionValue, &Context->UnicastInterface, sizeof(ULONG));
        *OptionLength = sizeof(ULONG);
        return NO_ERROR;
    }
    if (Level == IPPROTO_UDP)
    {
        if (Context->SocketType != SOCK_DGRAM)
            return WSAEINVAL;
        if (!OptionLength || !OptionValue)
            return WSAEFAULT;
        switch (OptionName)
        {
            case UDP_NOCHECKSUM:
                if (*OptionLength < sizeof(BOOLEAN))
                    return WSAEFAULT;
                *(BOOLEAN *)OptionValue = Context->UdpNoChecksum;
                *OptionLength = sizeof(BOOLEAN);
                return NO_ERROR;

            case UDP_SEND_MSG_SIZE:
            case UDP_RECV_MAX_COALESCED_SIZE:
                if (*OptionLength < sizeof(DWORD))
                    return WSAEFAULT;
                memcpy(OptionValue,
                       OptionName == UDP_SEND_MSG_SIZE ? &Context->UdpSendMsgSize : &Context->UdpRecvMaxCoalescedSize,
                       sizeof(DWORD));
                *OptionLength = sizeof(DWORD);
                return NO_ERROR;

            default:
                return WSAEINVAL;
        }
    }
    if (Level == IPPROTO_IP && OptionName == IP_TTL)
    {
        if (!OptionLength || !OptionValue || *OptionLength < 1)
            return WSAEFAULT;
        if (*OptionLength >= sizeof(DWORD))
        {
            *(DWORD *)OptionValue = Context->Ttl;
            *OptionLength = sizeof(DWORD);
        }
        else
        {
            *(PUCHAR)OptionValue = (UCHAR)Context->Ttl;
            *OptionLength = sizeof(UCHAR);
        }
        return NO_ERROR;
    }
    if ((Level == IPPROTO_IP && OptionName == IP_DONTFRAGMENT) ||
        (Level == IPPROTO_IPV6 && OptionName == IPV6_DONTFRAG))
    {
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(DWORD))
            return WSAEFAULT;
        *(DWORD *)OptionValue = Context->DontFragment ? 1 : 0;
        *OptionLength = sizeof(DWORD);
        return NO_ERROR;
    }
    if (Level == IPPROTO_IP && RecvInfoOptionBit(OptionName))
    {
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(DWORD))
            return WSAEFAULT;
        *(DWORD *)OptionValue = (Context->RecvInfoOptions & RecvInfoOptionBit(OptionName)) ? 1 : 0;
        *OptionLength = sizeof(DWORD);
        return NO_ERROR;
    }
    if (Level == IPPROTO_IP && OptionName == IP_HDRINCL)
    {
        if (Context->SocketType != SOCK_RAW)
            return WSAEINVAL;
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(DWORD))
            return WSAEFAULT;
        *(DWORD *)OptionValue = Context->HeaderIncl ? 1 : 0;
        *OptionLength = sizeof(DWORD);
        return NO_ERROR;
    }
    if (Level == IPPROTO_IPV6 && OptionName == IPV6_V6ONLY)
    {
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(DWORD))
            return WSAEFAULT;
        *(DWORD *)OptionValue = Context->V6Only ? 1 : 0;
        *OptionLength = sizeof(DWORD);
        return NO_ERROR;
    }
    if (Level == SOL_SOCKET)
    {
        switch (OptionName)
        {
            case SO_DONTROUTE:
            case SO_KEEPALIVE:
                if (!OptionLength || !OptionValue || *OptionLength < sizeof(BOOL))
                    return WSAEFAULT;
                *(BOOL *)OptionValue = (OptionName == SO_DONTROUTE) ? Context->DontRoute : Context->KeepAlive;
                *OptionLength = sizeof(BOOL);
                return NO_ERROR;

            case SO_MAX_MSG_SIZE:
                if (Context->SocketType != SOCK_DGRAM && Context->SocketType != SOCK_STREAM)
                    return WSAENOPROTOOPT;
                if (!OptionLength || !OptionValue || *OptionLength < sizeof(DWORD))
                    return WSAEFAULT;
                if (Context->SocketType == SOCK_STREAM)
                    *(DWORD *)OptionValue = 0xFFFFFFFF;
                else
                    *(DWORD *)OptionValue = Context->AddressFamily == AF_INET6 ? 0xFFFF - 8 : 0xFFFF - 20 - 8;
                *OptionLength = sizeof(DWORD);
                return NO_ERROR;

            default:
                return WSAENOPROTOOPT;
        }
    }
    if (Level == IPPROTO_TCP && OptionName == TCP_NODELAY)
    {
        if (Context->SocketType != SOCK_STREAM)
            return WSAEINVAL;
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(BOOLEAN))
            return WSAEFAULT;
        *(BOOLEAN *)OptionValue = Context->NoDelay;
        *OptionLength = sizeof(BOOLEAN);
        return NO_ERROR;
    }
    if (Level == IPPROTO_TCP && OptionName == TCP_IS_MPTCP)
    {
        DWORD Returned;
        INT Active = 0;

        if (Context->SocketType != SOCK_STREAM)
            return WSAENOPROTOOPT;
        if (!OptionLength || !OptionValue || *OptionLength < (INT)sizeof(Active))
            return WSAEFAULT;
        if (TdiConnectionObjectHandle &&
            (!DeviceIoControl(TdiConnectionObjectHandle, IOCTL_LIBERNT_TCP_IS_MPTCP, NULL, 0, &Active, sizeof(Active), &Returned, NULL) ||
             Returned != sizeof(Active)))
            return WSAEINVAL;
        memcpy(OptionValue, &Active, sizeof(Active));
        *OptionLength = sizeof(Active);
        return NO_ERROR;
    }
    if (Level == IPPROTO_TCP && (OptionName == TCP_KEEPALIVE || OptionName == TCP_KEEPINTVL || OptionName == TCP_KEEPCNT))
    {
        if (Context->SocketType != SOCK_STREAM)
            return WSAEINVAL;
        if (!OptionLength || !OptionValue || *OptionLength < sizeof(DWORD))
            return WSAEFAULT;
        if (OptionName == TCP_KEEPCNT)
            *(DWORD *)OptionValue = Context->KeepAliveCount;
        else
            *(DWORD *)OptionValue = (OptionName == TCP_KEEPALIVE ? Context->KeepAliveTime : Context->KeepAliveInterval) / 1000;
        *OptionLength = sizeof(DWORD);
        return NO_ERROR;
    }
    if (Level == IPPROTO_IP || Level == IPPROTO_TCP || Level == IPPROTO_IPV6)
        return WSAENOPROTOOPT;

    DPRINT1("Get: Unknown level/option name: %d %d\n", Level, OptionName);
    return WSAEINVAL;
}


INT
EXPORT
WSHGetWildcardSockaddr(
    IN  PVOID HelperDllSocketContext,
    OUT PSOCKADDR Sockaddr,
    OUT PINT SockaddrLength)
{
    INT Size = 2 * sizeof(UINT);
    PSOCKET_CONTEXT Context = HelperDllSocketContext;

    if (Context && Context->AddressFamily == AF_INET6)
    {
        if (*SockaddrLength < (INT)sizeof(SOCKADDR_IN6))
            return WSAEFAULT;

        RtlZeroMemory(Sockaddr, sizeof(SOCKADDR_IN6));
        Sockaddr->sa_family = AF_INET6;
        *SockaddrLength = sizeof(SOCKADDR_IN6);
        return NO_ERROR;
    }

    if (*SockaddrLength < Size)
    {
        DPRINT1("Socket address length too small: %d\n", *SockaddrLength);
        return WSAEFAULT;
    }

    RtlZeroMemory(Sockaddr, *SockaddrLength);

    Sockaddr->sa_family = AF_INET;
    *((PUINT)Sockaddr->sa_data) = INADDR_ANY;

    /* *SockaddrLength = Size; */

    return NO_ERROR;
}


DWORD
EXPORT
WSHGetWinsockMapping(
    OUT PWINSOCK_MAPPING Mapping,
    IN  DWORD MappingLength)
{
    DWORD Rows = 8;
    DWORD Columns = 3;
    DWORD Size = 2 * sizeof(DWORD) + Columns * Rows * sizeof(DWORD);

    if (MappingLength < Size)
    {
        DPRINT1("Mapping length too small: %d\n", MappingLength);
        return Size;
    }

    Mapping->Rows = Rows;
    Mapping->Columns = Columns;

    Mapping->Mapping[0].AddressFamily = AF_INET;
    Mapping->Mapping[0].SocketType = SOCK_STREAM;
    Mapping->Mapping[0].Protocol = 0;

    Mapping->Mapping[1].AddressFamily = AF_INET;
    Mapping->Mapping[1].SocketType = SOCK_STREAM;
    Mapping->Mapping[1].Protocol = IPPROTO_TCP;

    Mapping->Mapping[2].AddressFamily = AF_INET;
    Mapping->Mapping[2].SocketType = SOCK_DGRAM;
    Mapping->Mapping[2].Protocol = 0;

    Mapping->Mapping[3].AddressFamily = AF_INET;
    Mapping->Mapping[3].SocketType = SOCK_DGRAM;
    Mapping->Mapping[3].Protocol = IPPROTO_UDP;

    Mapping->Mapping[4].AddressFamily = AF_INET;
    Mapping->Mapping[4].SocketType = SOCK_RAW;
    Mapping->Mapping[4].Protocol = 0;

    Mapping->Mapping[5].AddressFamily = AF_INET;
    Mapping->Mapping[5].SocketType = SOCK_RAW;
    Mapping->Mapping[5].Protocol = IPPROTO_ICMP;

    Mapping->Mapping[6].AddressFamily = AF_INET;
    Mapping->Mapping[6].SocketType = SOCK_STREAM;
    Mapping->Mapping[6].Protocol = IPPROTO_MPTCP;

    Mapping->Mapping[7].AddressFamily = AF_INET6;
    Mapping->Mapping[7].SocketType = SOCK_STREAM;
    Mapping->Mapping[7].Protocol = IPPROTO_MPTCP;

    return NO_ERROR;
}


INT
EXPORT
WSHGetWSAProtocolInfo(
    IN  LPWSTR ProviderName,
    OUT LPWSAPROTOCOL_INFOW *ProtocolInfo,
    OUT LPDWORD ProtocolInfoEntries)
{
    UNIMPLEMENTED;

    return NO_ERROR;
}


typedef DWORD (WINAPI *PGET_BEST_ROUTE2)(NET_LUID *, NET_IFINDEX, const SOCKADDR_INET *,
                                         const SOCKADDR_INET *, ULONG, PMIB_IPFORWARD_ROW2, SOCKADDR_INET *);

static
PGET_BEST_ROUTE2
WshGetBestRoute2(VOID)
{
    static PGET_BEST_ROUTE2 pGetBestRoute2;
    HMODULE Iphlpapi;

    if (!pGetBestRoute2)
    {
        Iphlpapi = LoadLibraryW(L"iphlpapi.dll");
        if (Iphlpapi)
            pGetBestRoute2 = (PGET_BEST_ROUTE2)GetProcAddress(Iphlpapi, "GetBestRoute2");
    }
    return pGetBestRoute2;
}

static
INT
WSHIoctl_RoutingInterfaceQuery(
    IN  PSOCKET_CONTEXT Context,
    IN  LPVOID InputBuffer,
    IN  DWORD InputBufferLength,
    IN  LPVOID OutputBuffer,
    IN  DWORD OutputBufferLength,
    OUT LPDWORD NumberOfBytesReturned)
{
    PGET_BEST_ROUTE2 pGetBestRoute2;
    SOCKADDR_INET Destination, Source;
    MIB_IPFORWARD_ROW2 Route;
    DWORD AddressLength;

    if (!InputBuffer || InputBufferLength < sizeof(USHORT))
        return WSAEFAULT;

    RtlZeroMemory(&Destination, sizeof(Destination));
    Destination.si_family = ((PSOCKADDR)InputBuffer)->sa_family;
    if (Destination.si_family != Context->AddressFamily)
        return WSAEAFNOSUPPORT;

    if (Destination.si_family == AF_INET)
    {
        AddressLength = sizeof(SOCKADDR_IN);
        if (InputBufferLength < AddressLength)
            return WSAEFAULT;
        Destination.Ipv4 = *(PSOCKADDR_IN)InputBuffer;
        if (Destination.Ipv4.sin_addr.s_addr == INADDR_ANY)
            return WSAEINVAL;
    }
    else if (Destination.si_family == AF_INET6)
    {
        AddressLength = sizeof(SOCKADDR_IN6);
        if (InputBufferLength < AddressLength)
            return WSAEFAULT;
        Destination.Ipv6 = *(PSOCKADDR_IN6)InputBuffer;
        if (IN6_IS_ADDR_UNSPECIFIED(&Destination.Ipv6.sin6_addr))
            return WSAEINVAL;
    }
    else
    {
        return WSAEAFNOSUPPORT;
    }

    *NumberOfBytesReturned = AddressLength;
    if (!OutputBuffer || OutputBufferLength < AddressLength)
        return WSAEFAULT;

    pGetBestRoute2 = WshGetBestRoute2();
    if (!pGetBestRoute2)
        return WSAENETUNREACH;

    RtlZeroMemory(&Source, sizeof(Source));
    if (pGetBestRoute2(NULL, 0, NULL, &Destination, 0, &Route, &Source) != NO_ERROR)
        return WSAENETUNREACH;

    if (Source.si_family == AF_INET)
        Source.Ipv4.sin_port = 0;
    else
        Source.Ipv6.sin6_port = 0;

    RtlCopyMemory(OutputBuffer, &Source, AddressLength);
    return NO_ERROR;
}

typedef struct _WSH_SORT_ENTRY
{
    SOCKADDR_IN6 Destination;
    IN6_ADDR Source;
    BOOLEAN Usable;
    ULONG Index;
    PSOCKADDR_IN6 Original;
} WSH_SORT_ENTRY, *PWSH_SORT_ENTRY;

typedef struct _WSH_PREFIX_POLICY
{
    UCHAR Prefix[16];
    UCHAR Length;
    UCHAR Precedence;
    UCHAR Label;
} WSH_PREFIX_POLICY;

static const WSH_PREFIX_POLICY WshPrefixPolicies[] =
{
    { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, 128, 50, 0 },
    { { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff }, 96, 35, 4 },
    { { 0 }, 96, 1, 3 },
    { { 0x20, 0x01, 0, 0 }, 32, 5, 5 },
    { { 0x20, 0x02 }, 16, 30, 2 },
    { { 0x3f, 0xfe }, 16, 1, 12 },
    { { 0xfe, 0xc0 }, 10, 1, 11 },
    { { 0xfc }, 7, 3, 13 },
    { { 0 }, 0, 40, 1 },
};

static
ULONG
WshCommonPrefixLength(
    IN const IN6_ADDR *First,
    IN const IN6_ADDR *Second)
{
    ULONG Bit;

    for (Bit = 0; Bit < 128; Bit++)
    {
        UCHAR Mask = (UCHAR)(0x80 >> (Bit & 7));

        if ((First->u.Byte[Bit / 8] & Mask) != (Second->u.Byte[Bit / 8] & Mask))
            break;
    }
    return Bit;
}

static
const WSH_PREFIX_POLICY *
WshLookupPrefixPolicy(
    IN const IN6_ADDR *Address)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(WshPrefixPolicies) - 1; Index++)
    {
        if (WshCommonPrefixLength(Address, (const IN6_ADDR *)WshPrefixPolicies[Index].Prefix) >=
            WshPrefixPolicies[Index].Length)
        {
            return &WshPrefixPolicies[Index];
        }
    }
    return &WshPrefixPolicies[ARRAYSIZE(WshPrefixPolicies) - 1];
}

static
ULONG
WshAddressScope(
    IN const IN6_ADDR *Address)
{
    if (IN6_IS_ADDR_MULTICAST(Address))
        return Address->u.Byte[1] & 0x0f;
    if (IN6_IS_ADDR_LOOPBACK(Address) || IN6_IS_ADDR_LINKLOCAL(Address))
        return 2;
    if (IN6_IS_ADDR_SITELOCAL(Address))
        return 5;
    if (IN6_IS_ADDR_V4MAPPED(Address) &&
        (Address->u.Byte[12] == 127 || (Address->u.Byte[12] == 169 && Address->u.Byte[13] == 254)))
    {
        return 2;
    }
    return 14;
}

static
int
__cdecl
WshCompareDestinations(
    IN const void *First,
    IN const void *Second)
{
    const WSH_SORT_ENTRY *A = First, *B = Second;
    const IN6_ADDR *DestinationA = &A->Destination.sin6_addr, *DestinationB = &B->Destination.sin6_addr;
    const WSH_PREFIX_POLICY *PolicyA = WshLookupPrefixPolicy(DestinationA);
    const WSH_PREFIX_POLICY *PolicyB = WshLookupPrefixPolicy(DestinationB);
    ULONG ScopeA = WshAddressScope(DestinationA), ScopeB = WshAddressScope(DestinationB);

    if (A->Usable != B->Usable)
        return A->Usable ? -1 : 1;

    if (A->Usable)
    {
        BOOLEAN MatchA = ScopeA == WshAddressScope(&A->Source);
        BOOLEAN MatchB = ScopeB == WshAddressScope(&B->Source);

        if (MatchA != MatchB)
            return MatchA ? -1 : 1;

        MatchA = PolicyA->Label == WshLookupPrefixPolicy(&A->Source)->Label;
        MatchB = PolicyB->Label == WshLookupPrefixPolicy(&B->Source)->Label;
        if (MatchA != MatchB)
            return MatchA ? -1 : 1;
    }

    if (PolicyA->Precedence != PolicyB->Precedence)
        return PolicyA->Precedence > PolicyB->Precedence ? -1 : 1;

    if (ScopeA != ScopeB)
        return ScopeA < ScopeB ? -1 : 1;

    if (A->Usable && !IN6_IS_ADDR_V4MAPPED(DestinationA) && !IN6_IS_ADDR_V4MAPPED(DestinationB))
    {
        ULONG PrefixA = WshCommonPrefixLength(DestinationA, &A->Source);
        ULONG PrefixB = WshCommonPrefixLength(DestinationB, &B->Source);

        if (PrefixA != PrefixB)
            return PrefixA > PrefixB ? -1 : 1;
    }

    return A->Index < B->Index ? -1 : (A->Index > B->Index ? 1 : 0);
}

typedef struct _WSH_ROUTE_DEVICES
{
    HANDLE Ip;
    HANDLE Ip6;
} WSH_ROUTE_DEVICES, *PWSH_ROUTE_DEVICES;

static
HANDLE
WshOpenRouteDevice(
    IN OUT PHANDLE Handle,
    IN PCWSTR Path)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;

    if (!*Handle)
    {
        RtlInitUnicodeString(&Name, Path);
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        if (!NT_SUCCESS(NtOpenFile(Handle, SYNCHRONIZE, &Attributes, &Iosb, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   FILE_SYNCHRONOUS_IO_NONALERT)))
        {
            *Handle = NULL;
        }
    }
    return *Handle;
}

static
VOID
WshCloseRouteDevices(
    IN PWSH_ROUTE_DEVICES Devices)
{
    if (Devices->Ip)
        NtClose(Devices->Ip);
    if (Devices->Ip6)
        NtClose(Devices->Ip6);
}

static
BOOLEAN
WshResolveDestination(
    IN PWSH_ROUTE_DEVICES Devices,
    IN OUT PWSH_SORT_ENTRY Entry)
{
    IO_STATUS_BLOCK Iosb;
    ULONG InterfaceIndex;
    HANDLE Device;

    RtlZeroMemory(&Entry->Source, sizeof(Entry->Source));
    if (IN6_IS_ADDR_V4MAPPED(&Entry->Destination.sin6_addr))
    {
        IP_BEST_SOURCE Query;

        if (!(Device = WshOpenRouteDevice(&Devices->Ip, L"\\Device\\Ip")))
            return FALSE;
        RtlZeroMemory(&Query, sizeof(Query));
        RtlCopyMemory(&Query.Destination, &Entry->Destination.sin6_addr.u.Byte[12], sizeof(Query.Destination));
        if (!NT_SUCCESS(NtDeviceIoControlFile(Device, NULL, NULL, NULL, &Iosb, IOCTL_IP_GET_BEST_SOURCE,
                                              &Query, sizeof(Query), &Query, sizeof(Query))))
        {
            return FALSE;
        }
        Entry->Source.u.Byte[10] = 0xff;
        Entry->Source.u.Byte[11] = 0xff;
        RtlCopyMemory(&Entry->Source.u.Byte[12], &Query.Source, sizeof(Query.Source));
        InterfaceIndex = Query.InterfaceIndex;
    }
    else
    {
        IP6_BEST_ROUTE Query;

        if (Entry->Destination.sin6_scope_id && !IN6_IS_ADDR_LINKLOCAL(&Entry->Destination.sin6_addr))
            return FALSE;
        if (!(Device = WshOpenRouteDevice(&Devices->Ip6, L"\\Device\\Ip6")))
            return FALSE;
        RtlZeroMemory(&Query, sizeof(Query));
        RtlCopyMemory(Query.Destination, &Entry->Destination.sin6_addr, sizeof(Query.Destination));
        Query.ScopeId = Entry->Destination.sin6_scope_id;
        if (!NT_SUCCESS(NtDeviceIoControlFile(Device, NULL, NULL, NULL, &Iosb, IOCTL_IP6_GET_BEST_ROUTE,
                                              &Query, sizeof(Query), &Query, sizeof(Query))))
        {
            return FALSE;
        }
        RtlCopyMemory(&Entry->Source, Query.Source, sizeof(Entry->Source));
        InterfaceIndex = Query.InterfaceIndex;
    }

    if (Entry->Destination.sin6_scope_id == 0 && WshAddressScope(&Entry->Destination.sin6_addr) < 14 &&
        !IN6_IS_ADDR_V4MAPPED(&Entry->Destination.sin6_addr) && !IN6_IS_ADDR_LOOPBACK(&Entry->Destination.sin6_addr))
    {
        Entry->Destination.sin6_scope_id = InterfaceIndex;
    }
    return TRUE;
}

static
INT
WSHIoctl_AddressListSort(
    IN  LPVOID InputBuffer,
    IN  DWORD InputBufferLength,
    IN  LPVOID OutputBuffer,
    IN  DWORD OutputBufferLength,
    OUT LPDWORD NumberOfBytesReturned)
{
    PSOCKET_ADDRESS_LIST Input = InputBuffer, Output = OutputBuffer;
    WSH_ROUTE_DEVICES Devices = { NULL, NULL };
    PWSH_SORT_ENTRY Entries;
    PSOCKADDR_IN6 Addresses;
    ULONG Count, Kept = 0, Index;
    DWORD Required;

    if (!Input || InputBufferLength < FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address))
        return WSAEFAULT;
    if (Input->iAddressCount < 0)
        return WSAEINVAL;

    Count = (ULONG)Input->iAddressCount;
    if (Count > (InputBufferLength - FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address)) / sizeof(SOCKET_ADDRESS))
        return WSAEFAULT;

    Entries = HeapAlloc(GetProcessHeap(), 0, (Count ? Count : 1) * sizeof(*Entries));
    if (!Entries)
        return WSAENOBUFS;

    for (Index = 0; Index < Count; Index++)
    {
        PSOCKADDR_IN6 Address = (PSOCKADDR_IN6)Input->Address[Index].lpSockaddr;
        PWSH_SORT_ENTRY Entry = &Entries[Kept];

        if (!Address || Input->Address[Index].iSockaddrLength < (INT)sizeof(SOCKADDR_IN6) ||
            Address->sin6_family != AF_INET6)
        {
            WshCloseRouteDevices(&Devices);
            HeapFree(GetProcessHeap(), 0, Entries);
            return WSAEINVAL;
        }

        if (IN6_IS_ADDR_UNSPECIFIED(&Address->sin6_addr) || IN6_IS_ADDR_MULTICAST(&Address->sin6_addr))
            continue;

        Entry->Destination = *Address;
        Entry->Index = Index;
        Entry->Original = Address;
        Entry->Usable = WshResolveDestination(&Devices, Entry);
        if (!Entry->Usable && Entry->Destination.sin6_scope_id == 0 &&
            (IN6_IS_ADDR_LINKLOCAL(&Entry->Destination.sin6_addr) ||
             IN6_IS_ADDR_SITELOCAL(&Entry->Destination.sin6_addr)))
        {
            continue;
        }
        Kept++;
    }
    WshCloseRouteDevices(&Devices);

    qsort(Entries, Kept, sizeof(*Entries), WshCompareDestinations);

    Required = FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address) + Kept * (sizeof(SOCKET_ADDRESS) + sizeof(SOCKADDR_IN6));
    if (Output && OutputBufferLength < Required &&
        OutputBufferLength >= FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address) + Kept * sizeof(SOCKET_ADDRESS))
    {
        Output->iAddressCount = (INT)Kept;
        for (Index = 0; Index < Kept; Index++)
        {
            *Entries[Index].Original = Entries[Index].Destination;
            Output->Address[Index].lpSockaddr = (LPSOCKADDR)Entries[Index].Original;
            Output->Address[Index].iSockaddrLength = sizeof(SOCKADDR_IN6);
        }
        *NumberOfBytesReturned = FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address) + Kept * sizeof(SOCKET_ADDRESS);
        HeapFree(GetProcessHeap(), 0, Entries);
        return NO_ERROR;
    }
    *NumberOfBytesReturned = Required;
    if (!Output || OutputBufferLength < Required)
    {
        HeapFree(GetProcessHeap(), 0, Entries);
        return WSAEFAULT;
    }

    Addresses = (PSOCKADDR_IN6)&Output->Address[Kept];
    Output->iAddressCount = (INT)Kept;
    for (Index = 0; Index < Kept; Index++)
    {
        Addresses[Index] = Entries[Index].Destination;
        Output->Address[Index].lpSockaddr = (LPSOCKADDR)&Addresses[Index];
        Output->Address[Index].iSockaddrLength = sizeof(SOCKADDR_IN6);
    }

    HeapFree(GetProcessHeap(), 0, Entries);
    return NO_ERROR;
}

/* A connection option goes to the socket's own connection when it has one; the address file only knows its first */
static HANDLE ConnectionRequestHandle(PTCP_REQUEST_SET_INFORMATION_EX Info, HANDLE TdiAddressObjectHandle, HANDLE TdiConnectionObjectHandle)
{
    if (Info->ID.toi_type == INFO_TYPE_CONNECTION && TdiConnectionObjectHandle != NULL)
        return TdiConnectionObjectHandle;
    return TdiAddressObjectHandle;
}

static INT SubmitConnectionRequest(PSOCKET_CONTEXT Context, HANDLE TdiAddressObjectHandle, HANDLE TdiConnectionObjectHandle, ULONG TdiId, PVOID Buffer, ULONG BufferSize);

INT
EXPORT
WSHIoctl(
    IN  PVOID HelperDllSocketContext,
    IN  SOCKET SocketHandle,
    IN  HANDLE TdiAddressObjectHandle,
    IN  HANDLE TdiConnectionObjectHandle,
    IN  DWORD IoControlCode,
    IN  LPVOID InputBuffer,
    IN  DWORD InputBufferLength,
    IN  LPVOID OutputBuffer,
    IN  DWORD OutputBufferLength,
    OUT LPDWORD NumberOfBytesReturned,
    IN  LPWSAOVERLAPPED Overlapped,
    IN  LPWSAOVERLAPPED_COMPLETION_ROUTINE CompletionRoutine,
    OUT LPBOOL NeedsCompletion)
{
    INT res;
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    PTCP_REQUEST_SET_INFORMATION_EX Info;
    PQUEUED_REQUEST Queued, NextQueued;

    if (IoControlCode == SIO_GET_INTERFACE_LIST)
    {
        res = WSHIoctl_GetInterfaceList(
            OutputBuffer,
            OutputBufferLength,
            NumberOfBytesReturned,
            NeedsCompletion);
        return res;
    }
    else if (IoControlCode == SIO_ROUTING_INTERFACE_QUERY)
    {
        return WSHIoctl_RoutingInterfaceQuery(Context,
                                              InputBuffer,
                                              InputBufferLength,
                                              OutputBuffer,
                                              OutputBufferLength,
                                              NumberOfBytesReturned);
    }
    else if (IoControlCode == SIO_ADDRESS_LIST_SORT)
    {
        return WSHIoctl_AddressListSort(InputBuffer,
                                        InputBufferLength,
                                        OutputBuffer,
                                        OutputBufferLength,
                                        NumberOfBytesReturned);
    }
    else if (IoControlCode == SIO_TCP_INITIAL_RTO)
    {
        TCP_INITIAL_RTO_PARAMETERS Params;
        ULONG InitialRto;
        USHORT Attempts = 0;

        *NumberOfBytesReturned = 0;
        *NeedsCompletion = FALSE;
        if (Context->SocketType != SOCK_STREAM || (Context->Protocol && Context->Protocol != IPPROTO_TCP && Context->Protocol != IPPROTO_MPTCP))
            return WSAEOPNOTSUPP;
        if (InputBufferLength < sizeof(Params) ||
            !ReadProcessMemory(GetCurrentProcess(), InputBuffer, &Params, sizeof(Params), NULL))
            return WSAEFAULT;

        if (Params.Rtt == TCP_INITIAL_RTO_UNSPECIFIED_RTT)
            Params.Rtt = TCP_INITIAL_RTO_DEFAULT_RTT;
        if (Params.MaxSynRetransmissions == TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS)
            Attempts = 1;
        else if (Params.MaxSynRetransmissions != TCP_INITIAL_RTO_UNSPECIFIED_MAX_SYN_RETRANSMISSIONS &&
                 Params.MaxSynRetransmissions != TCP_INITIAL_RTO_DEFAULT_MAX_SYN_RETRANSMISSIONS)
            Attempts = Params.MaxSynRetransmissions + 1;

        InitialRto = MAKELONG(Params.Rtt, Attempts);
        res = SubmitConnectionRequest(Context, TdiAddressObjectHandle, NULL, TCP_SOCKET_INITIAL_RTO, &InitialRto, sizeof(InitialRto));
        if (res == NO_ERROR)
        {
            *NeedsCompletion = Overlapped != NULL;
            SetLastError(NO_ERROR);
        }
        return res;
    }
    else if (IoControlCode == SIO_KEEPALIVE_VALS || IoControlCode == SIO_UDP_CONNRESET)
    {
        ULONG ReportReset = 0;

        if (IoControlCode == SIO_UDP_CONNRESET)
        {
            /* TODO: the sizes Windows accepts here are not documented; any non-empty buffer is taken as the flag */
            if (!InputBuffer || InputBufferLength == 0)
                return WSAEFAULT;
            memcpy(&ReportReset, InputBuffer, min(InputBufferLength, sizeof(ReportReset)));
            ReportReset = (ReportReset != 0);
            InputBuffer = &ReportReset;
            InputBufferLength = sizeof(ReportReset);
        }
        else if (!InputBuffer || InputBufferLength != sizeof(struct tcp_keepalive))
        {
            return WSAEINVAL;
        }

        Info = HeapAlloc(GetProcessHeap(), 0, sizeof(*Info) + InputBufferLength);
        if (!Info)
            return WSAENOBUFS;

        Info->ID.toi_entity.tei_entity = Context->AddrFileEntityType;
        Info->ID.toi_entity.tei_instance = Context->AddrFileInstance;
        Info->ID.toi_class = INFO_CLASS_PROTOCOL;
        if (IoControlCode == SIO_UDP_CONNRESET)
        {
            Info->ID.toi_type = INFO_TYPE_ADDRESS_OBJECT;
            Info->ID.toi_id = AO_OPTION_UDP_CONNRESET;
        }
        else
        {
            Info->ID.toi_type = INFO_TYPE_CONNECTION;
            Info->ID.toi_id = TCP_SOCKET_KEEPALIVEVALS;
        }
        Info->BufferSize = InputBufferLength;
        memcpy(Info->Buffer, InputBuffer, InputBufferLength);

        if (Context->SocketState == SocketStateCreated &&
            !(Info->ID.toi_type == INFO_TYPE_CONNECTION && TdiConnectionObjectHandle != NULL))
        {
            if (Context->RequestQueue)
            {
                Queued = Context->RequestQueue;
                while ((NextQueued = Queued->Next))
                {
                    Queued = NextQueued;
                }

                Queued->Next = HeapAlloc(GetProcessHeap(), 0, sizeof(QUEUED_REQUEST));
                if (!Queued->Next)
                {
                    HeapFree(GetProcessHeap(), 0, Info);
                    return WSAENOBUFS;
                }

                NextQueued = Queued->Next;
                NextQueued->Next = NULL;
                NextQueued->Info = Info;
            }
            else
            {
                Context->RequestQueue = HeapAlloc(GetProcessHeap(), 0, sizeof(QUEUED_REQUEST));
                if (!Context->RequestQueue)
                {
                    HeapFree(GetProcessHeap(), 0, Info);
                    return WSAENOBUFS;
                }

                Context->RequestQueue->Next = NULL;
                Context->RequestQueue->Info = Info;
            }

            return 0;
        }

        res = SendRequest(Info, sizeof(*Info) + Info->BufferSize, IOCTL_TCP_SET_INFORMATION_EX,
                          ConnectionRequestHandle(Info, TdiAddressObjectHandle, TdiConnectionObjectHandle));

        HeapFree(GetProcessHeap(), 0, Info);
        return res;
    }

    UNIMPLEMENTED;

    DPRINT1("Ioctl: Unknown IOCTL code: %x\n", IoControlCode);

    return WSAEINVAL;
}


INT
EXPORT
WSHJoinLeaf(
    IN  PVOID HelperDllSocketContext,
    IN  SOCKET SocketHandle,
    IN  HANDLE TdiAddressObjectHandle,
    IN  HANDLE TdiConnectionObjectHandle,
    IN  PVOID LeafHelperDllSocketContext,
    IN  SOCKET LeafSocketHandle,
    IN  PSOCKADDR Sockaddr,
    IN  DWORD SockaddrLength,
    IN  LPWSABUF CallerData,
    IN  LPWSABUF CalleeData,
    IN  LPQOS SocketQOS,
    IN  LPQOS GroupQOS,
    IN  DWORD Flags)
{
    UNIMPLEMENTED;

    return NO_ERROR;
}

static
BOOL
IsMembershipOption(
    IN INT Level,
    IN INT OptionName,
    OUT PBOOL Join)
{
    if (Level == IPPROTO_IP && (OptionName == IP_ADD_MEMBERSHIP || OptionName == IP_DROP_MEMBERSHIP))
    {
        *Join = (OptionName == IP_ADD_MEMBERSHIP);
        return TRUE;
    }
    if (Level == IPPROTO_IPV6 && (OptionName == IPV6_ADD_MEMBERSHIP || OptionName == IPV6_DROP_MEMBERSHIP))
    {
        *Join = (OptionName == IPV6_ADD_MEMBERSHIP);
        return TRUE;
    }
    return FALSE;
}

static
INT
ChangeUnboundMembership(
    IN PSOCKET_CONTEXT Context,
    IN INT Level,
    IN BOOL Join,
    IN PCHAR OptionValue)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Ip");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Iosb;
    IP_MEMBERSHIP_REQUEST Request;
    DWORD Returned;

    if (!Context->MembershipHandle)
    {
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        if (!NT_SUCCESS(NtOpenFile(&Context->MembershipHandle, SYNCHRONIZE, &Attributes, &Iosb,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT)))
        {
            Context->MembershipHandle = NULL;
            return WSAENOBUFS;
        }
    }

    memset(&Request, 0, sizeof(Request));
    Request.Join = Join;
    if (Level == IPPROTO_IPV6)
    {
        const struct ipv6_mreq *Mreq = (const struct ipv6_mreq *)OptionValue;

        Request.Family = AF_INET6;
        Request.Interface = Mreq->ipv6mr_interface;
        memcpy(Request.Group, &Mreq->ipv6mr_multiaddr, sizeof(IN6_ADDR));
    }
    else
    {
        const struct ip_mreq *Mreq = (const struct ip_mreq *)OptionValue;

        Request.Family = AF_INET;
        Request.Interface = Mreq->imr_interface.s_addr;
        memcpy(Request.Group, &Mreq->imr_multiaddr, sizeof(IN_ADDR));
    }
    if (!DeviceIoControl(Context->MembershipHandle, IOCTL_IP_CHANGE_MEMBERSHIP, &Request, sizeof(Request),
                         NULL, 0, &Returned, NULL))
        return WSAEINVAL;
    return NO_ERROR;
}

static
VOID
DropQueuedMembership(
    IN PSOCKET_CONTEXT Context,
    IN PCHAR OptionValue,
    IN INT OptionLength)
{
    PQUEUED_REQUEST *Link = &Context->RequestQueue;

    while (*Link)
    {
        PQUEUED_REQUEST Queued = *Link;

        if (Queued->Info->ID.toi_id == AO_OPTION_ADD_MCAST && Queued->Info->BufferSize == (ULONG)OptionLength &&
            !memcmp(Queued->Info->Buffer, OptionValue, OptionLength))
        {
            *Link = Queued->Next;
            HeapFree(GetProcessHeap(), 0, Queued->Info);
            HeapFree(GetProcessHeap(), 0, Queued);
            return;
        }
        Link = (PQUEUED_REQUEST *)&Queued->Next;
    }
}

static
VOID
CloseMembershipHandle(
    IN PSOCKET_CONTEXT Context)
{
    if (Context->MembershipHandle)
    {
        CloseHandle(Context->MembershipHandle);
        Context->MembershipHandle = NULL;
    }
}

INT
SendRequest(
    IN PVOID Request,
    IN DWORD RequestSize,
    IN DWORD IOCTL,
    IN HANDLE TdiAddressObjectHandle)
{
    BOOLEAN Success;
    HANDLE TcpCC;
    DWORD BytesReturned;

    if (TdiAddressObjectHandle)
        TcpCC = TdiAddressObjectHandle;
    else if (openTcpFile(&TcpCC, FILE_READ_DATA | FILE_WRITE_DATA) != STATUS_SUCCESS)
        return WSAEINVAL;

    Success = DeviceIoControl(TcpCC,
                              IOCTL,
                              Request,
                              RequestSize,
                              NULL,
                              0,
                              &BytesReturned,
                              NULL);

    if (TcpCC != TdiAddressObjectHandle)
        closeTcpFile(TcpCC);

    DPRINT("DeviceIoControl: %ld\n", (Success ? NO_ERROR : GetLastError()));

    if (!Success)
        return WSAEINVAL;

    return NO_ERROR;
}

INT
EXPORT
WSHNotify(
    IN  PVOID HelperDllSocketContext,
    IN  SOCKET SocketHandle,
    IN  HANDLE TdiAddressObjectHandle,
    IN  HANDLE TdiConnectionObjectHandle,
    IN  DWORD NotifyEvent)
{
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    PQUEUED_REQUEST QueuedRequest, NextQueuedRequest;

    switch (NotifyEvent)
    {
        case WSH_NOTIFY_CLOSE:
            DPRINT("WSHNotify: WSH_NOTIFY_CLOSE\n");
            QueuedRequest = Context->RequestQueue;
            while (QueuedRequest)
            {
                NextQueuedRequest = QueuedRequest->Next;

                HeapFree(GetProcessHeap(), 0, QueuedRequest->Info);
                HeapFree(GetProcessHeap(), 0, QueuedRequest);

                QueuedRequest = NextQueuedRequest;
            }
            CloseMembershipHandle(Context);
            HeapFree(GetProcessHeap(), 0, HelperDllSocketContext);
            break;


        case WSH_NOTIFY_BIND:
            DPRINT("WSHNotify: WSH_NOTIFY_BIND\n");
            if (Context->SocketType == SOCK_STREAM)
                Context->AddrFileEntityType = CO_TL_ENTITY;
            else if (Context->SocketType == SOCK_RAW && Context->Protocol == IPPROTO_ICMP)
                Context->AddrFileEntityType = ER_ENTITY;
            else
                Context->AddrFileEntityType = CL_TL_ENTITY;
            Context->AddrFileInstance = TL_INSTANCE;

            Context->SocketState = SocketStateBound;

            QueuedRequest = Context->RequestQueue;
            while (QueuedRequest)
            {
                QueuedRequest->Info->ID.toi_entity.tei_entity = Context->AddrFileEntityType;
                QueuedRequest->Info->ID.toi_entity.tei_instance = Context->AddrFileInstance;

                SendRequest(QueuedRequest->Info,
                            sizeof(*QueuedRequest->Info) + QueuedRequest->Info->BufferSize,
                            IOCTL_TCP_SET_INFORMATION_EX,
                            TdiAddressObjectHandle);

                NextQueuedRequest = QueuedRequest->Next;

                HeapFree(GetProcessHeap(), 0, QueuedRequest->Info);
                HeapFree(GetProcessHeap(), 0, QueuedRequest);

                QueuedRequest = NextQueuedRequest;
            }
            Context->RequestQueue = NULL;
            CloseMembershipHandle(Context);
            break;

        default:
            DPRINT1("Unwanted notification received! (%ld)\n", NotifyEvent);
            break;
    }

    return NO_ERROR;
}


INT
EXPORT
WSHOpenSocket(
    IN OUT  PINT AddressFamily,
    IN OUT  PINT SocketType,
    IN OUT  PINT Protocol,
    OUT     PUNICODE_STRING TransportDeviceName,
    OUT     PVOID HelperDllSocketContext,
    OUT     PDWORD NotificationEvents)
/*
 * FUNCTION: Opens a socket
 */
{
    return WSHOpenSocket2(AddressFamily,
                          SocketType,
                          Protocol,
                          0,
                          0,
                          TransportDeviceName,
                          HelperDllSocketContext,
                          NotificationEvents);
}


INT
EXPORT
WSHOpenSocket2(
    OUT PINT AddressFamily,
    IN  OUT PINT SocketType,
    IN  OUT PINT Protocol,
    IN  GROUP Group,
    IN  DWORD Flags,
    OUT PUNICODE_STRING TransportDeviceName,
    OUT PVOID *HelperDllSocketContext,
    OUT PDWORD NotificationEvents)
/*
 * FUNCTION: Opens a socket
 * ARGUMENTS:
 *     AddressFamily          = Address of buffer with address family (updated)
 *     SocketType             = Address of buffer with type of socket (updated)
 *     Protocol               = Address of buffer with protocol number (updated)
 *     Group                  = Socket group
 *     Flags                  = Socket flags
 *     TransportDeviceName    = Address of buffer to place name of transport device
 *     HelperDllSocketContext = Address of buffer to place socket context pointer
 *     NotificationEvents     = Address of buffer to place flags for event notification
 * RETURNS:
 *     Status of operation
 * NOTES:
 *     Mapping tripple is returned in an canonicalized form
 */
{
    PSOCKET_CONTEXT Context;
    UNICODE_STRING String;
    UNICODE_STRING TcpDeviceName = RTL_CONSTANT_STRING(DD_TCP_DEVICE_NAME);
    UNICODE_STRING UdpDeviceName = RTL_CONSTANT_STRING(DD_UDP_DEVICE_NAME);
    UNICODE_STRING RawDeviceName = RTL_CONSTANT_STRING(DD_RAW_IP_DEVICE_NAME);
    UNICODE_STRING Tcp6DeviceName = RTL_CONSTANT_STRING(DD_TCPV6_DEVICE_NAME);
    UNICODE_STRING Udp6DeviceName = RTL_CONSTANT_STRING(DD_UDPV6_DEVICE_NAME);

    DPRINT("WSHOpenSocket2 called\n");

    if (*AddressFamily == AF_INET6 && *SocketType != SOCK_STREAM && *SocketType != SOCK_DGRAM)
        return WSAESOCKTNOSUPPORT;

    switch (*SocketType) {
    case SOCK_STREAM:
        String = (*AddressFamily == AF_INET6) ? Tcp6DeviceName : TcpDeviceName;
        break;

    case SOCK_DGRAM:
        String = (*AddressFamily == AF_INET6) ? Udp6DeviceName : UdpDeviceName;
        break;

    case SOCK_RAW:
        if ((*Protocol < 0) || (*Protocol > 255))
          return WSAEINVAL;

        String = RawDeviceName;
        break;

    default:
        return WSAEINVAL;
    }

    RtlInitUnicodeString(TransportDeviceName, NULL);

    TransportDeviceName->MaximumLength = String.Length +        /* Transport device name */
                                         (4 * sizeof(WCHAR) +   /* Separator and protocol */
                                         sizeof(UNICODE_NULL)); /* Terminating null */

    TransportDeviceName->Buffer = HeapAlloc(
        GetProcessHeap(),
        0,
        TransportDeviceName->MaximumLength);

    if (!TransportDeviceName->Buffer)
        return WSAENOBUFS;

    /* Append the transport device name */
    RtlAppendUnicodeStringToString(TransportDeviceName, &String);

    if (*SocketType == SOCK_RAW || (*SocketType == SOCK_STREAM && *Protocol == IPPROTO_MPTCP)) {
        /* Append a separator */
        TransportDeviceName->Buffer[TransportDeviceName->Length / sizeof(WCHAR)] = OBJ_NAME_PATH_SEPARATOR;
        TransportDeviceName->Length += sizeof(WCHAR);
        TransportDeviceName->Buffer[TransportDeviceName->Length / sizeof(WCHAR)] = UNICODE_NULL;

        /* Append the protocol number */
        String.Buffer = TransportDeviceName->Buffer + (TransportDeviceName->Length / sizeof(WCHAR));
        String.Length = 0;
        String.MaximumLength = TransportDeviceName->MaximumLength - TransportDeviceName->Length;

        RtlIntegerToUnicodeString((ULONG)*Protocol, 10, &String);

        TransportDeviceName->Length += String.Length;
    }

    /* Setup a socket context area */

    Context = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SOCKET_CONTEXT));
    if (!Context) {
        RtlFreeUnicodeString(TransportDeviceName);
        return WSAENOBUFS;
    }

    Context->AddressFamily = *AddressFamily;
    Context->SocketType    = *SocketType;
    Context->Protocol      = *Protocol;
    Context->Flags         = Flags;
    Context->SocketState   = SocketStateCreated;
    Context->MulticastTTL  = 1;
    Context->MulticastLoop = TRUE;
    Context->Ttl           = 128;
    Context->V6Only        = TRUE;
    Context->KeepAliveTime     = 7200 * 1000;
    Context->KeepAliveInterval = 1000;
    Context->KeepAliveCount    = 10;

    *HelperDllSocketContext = Context;
    *NotificationEvents = WSH_NOTIFY_CLOSE | WSH_NOTIFY_BIND;

    return NO_ERROR;
}

static INT ValidateMulticastInterface(ULONG Selector)
{
    HANDLE TcpFile;
    TDIEntityID *Entities;
    DWORD Count, i, j, AddressCount;
    IPAddrEntry *Addresses;
    NTSTATUS Status;
    INT Result = WSAEADDRNOTAVAIL;
    ULONG HostSelector = ntohl(Selector);

    if (!Selector) return NO_ERROR;
    Status = openTcpFile(&TcpFile, 0);
    if (!NT_SUCCESS(Status)) return WSAENETDOWN;
    Status = tdiGetEntityIDSet(TcpFile, &Entities, &Count);
    if (!NT_SUCCESS(Status))
    {
        closeTcpFile(TcpFile);
        return WSAENETDOWN;
    }
    for (i = 0; i < Count && Result; ++i)
    {
        if (Entities[i].tei_entity != CL_NL_ENTITY) continue;
        Status = tdiGetSetOfThings(TcpFile, INFO_CLASS_PROTOCOL, INFO_TYPE_PROVIDER,
                                  IP_MIB_ADDRTABLE_ENTRY_ID, Entities[i].tei_entity,
                                  Entities[i].tei_instance, 0, sizeof(*Addresses),
                                  (PVOID *)&Addresses, &AddressCount);
        if (!NT_SUCCESS(Status)) continue;
        for (j = 0; j < AddressCount; ++j)
            if ((HostSelector < 0x01000000 && Addresses[j].iae_index == HostSelector) ||
                (HostSelector >= 0x01000000 && Addresses[j].iae_addr == Selector))
            {
                Result = NO_ERROR;
                break;
            }
        tdiFreeThingSet(Addresses);
    }
    tdiFreeThingSet(Entities);
    closeTcpFile(TcpFile);
    return Result;
}

static INT SubmitConnectionRequest(PSOCKET_CONTEXT Context, HANDLE TdiAddressObjectHandle, HANDLE TdiConnectionObjectHandle, ULONG TdiId, PVOID Buffer, ULONG BufferSize)
{
    PTCP_REQUEST_SET_INFORMATION_EX Info;
    PQUEUED_REQUEST Request, Last;
    INT Status;

    Info = HeapAlloc(GetProcessHeap(), 0, sizeof(*Info) + BufferSize);
    if (!Info)
        return WSAENOBUFS;

    Info->ID.toi_entity.tei_entity = Context->AddrFileEntityType;
    Info->ID.toi_entity.tei_instance = Context->AddrFileInstance;
    Info->ID.toi_class = INFO_CLASS_PROTOCOL;
    Info->ID.toi_type = INFO_TYPE_CONNECTION;
    Info->ID.toi_id = TdiId;
    Info->BufferSize = BufferSize;
    memcpy(Info->Buffer, Buffer, BufferSize);

    if (Context->SocketState != SocketStateCreated || TdiConnectionObjectHandle != NULL)
    {
        Status = SendRequest(Info, sizeof(*Info) + Info->BufferSize, IOCTL_TCP_SET_INFORMATION_EX,
                             ConnectionRequestHandle(Info, TdiAddressObjectHandle, TdiConnectionObjectHandle));
        HeapFree(GetProcessHeap(), 0, Info);
        return Status;
    }

    Request = HeapAlloc(GetProcessHeap(), 0, sizeof(*Request));
    if (!Request)
    {
        HeapFree(GetProcessHeap(), 0, Info);
        return WSAENOBUFS;
    }
    Request->Info = Info;
    Request->Next = NULL;

    if (!Context->RequestQueue)
    {
        Context->RequestQueue = Request;
        return NO_ERROR;
    }
    Last = Context->RequestQueue;
    while (Last->Next)
        Last = Last->Next;
    Last->Next = Request;
    return NO_ERROR;
}

static INT SetKeepAliveValue(PSOCKET_CONTEXT Context, HANDLE TdiAddressObjectHandle, HANDLE TdiConnectionObjectHandle, INT OptionName, PCHAR OptionValue, INT OptionLength)
{
    struct tcp_keepalive Values;
    DWORD Value;
    INT Status;

    ASSERT(OptionName == TCP_KEEPALIVE || OptionName == TCP_KEEPINTVL || OptionName == TCP_KEEPCNT);

    if (Context->SocketType != SOCK_STREAM)
        return WSAEINVAL;
    if (!OptionValue || OptionLength < (INT)sizeof(DWORD))
        return WSAEFAULT;
    memcpy(&Value, OptionValue, sizeof(Value));

    if (OptionName == TCP_KEEPCNT)
    {
        if (Value > 255)
            return WSAEINVAL;
        Status = SubmitConnectionRequest(Context, TdiAddressObjectHandle, TdiConnectionObjectHandle,
                                         TCP_SOCKET_KEEPALIVECOUNT, &Value, sizeof(Value));
        if (Status != NO_ERROR)
            return Status;
        Context->KeepAliveCount = Value;
        return NO_ERROR;
    }

    if (Value == 0)
        return WSAEINVAL;

    Values.onoff = Context->KeepAlive ? 1 : 0;
    Values.keepalivetime = Context->KeepAliveTime;
    Values.keepaliveinterval = Context->KeepAliveInterval;
    if (OptionName == TCP_KEEPALIVE)
        Values.keepalivetime = (ULONG)min((ULONGLONG)Value * 1000, MAXULONG);
    else
        Values.keepaliveinterval = (ULONG)min((ULONGLONG)Value * 1000, MAXULONG);
    ASSERT(Values.keepalivetime != 0);
    ASSERT(Values.keepaliveinterval != 0);

    Status = SubmitConnectionRequest(Context, TdiAddressObjectHandle, TdiConnectionObjectHandle, TCP_SOCKET_KEEPALIVEVALS, &Values, sizeof(Values));
    if (Status != NO_ERROR)
        return Status;

    Context->KeepAliveTime = Values.keepalivetime;
    Context->KeepAliveInterval = Values.keepaliveinterval;
    return NO_ERROR;
}

INT
EXPORT
WSHSetSocketInformation(
    IN  PVOID HelperDllSocketContext,
    IN  SOCKET SocketHandle,
    IN  HANDLE TdiAddressObjectHandle,
    IN  HANDLE TdiConnectionObjectHandle,
    IN  INT Level,
    IN  INT OptionName,
    IN  PCHAR OptionValue,
    IN  INT OptionLength)
{
    PSOCKET_CONTEXT Context = HelperDllSocketContext;
    ULONG TdiType, TdiId;
    INT Status;
    PTCP_REQUEST_SET_INFORMATION_EX Info;
    PQUEUED_REQUEST Queued, NextQueued;
    ULONG MulticastValue;
    ULONG InterfaceIndex = 0;
    ULONG UdpValue = 0;
    ULONG RecvValue = 0;
    BOOL Join;
    INT Error;

    DPRINT("WSHSetSocketInformation\n");

    /* FIXME: We only handle address file object here */

    switch (Level)
    {
        case SOL_SOCKET:
            switch (OptionName)
            {
                case SO_DONTROUTE:
                    if (OptionLength < sizeof(BOOL))
                    {
                        return WSAEFAULT;
                    }
                    Context->DontRoute = *(BOOL*)OptionValue;
                    /* This is silently ignored on Windows */
                    return 0;

                case SO_KEEPALIVE:
                    if (OptionLength < sizeof(DWORD))
                    {
                        return WSAEFAULT;
                    }
                    break;

                default:
                    /* Invalid option */
                    DPRINT1("Set: Received unexpected SOL_SOCKET option %d\n", OptionName);
                    return WSAENOPROTOOPT;
            }
            break;

        case IPPROTO_IP:
            switch (OptionName)
            {
                case IP_MULTICAST_IF:
                    if (Context->SocketType != SOCK_DGRAM && Context->SocketType != SOCK_RAW)
                        return WSAENOPROTOOPT;
                    if (!OptionValue || OptionLength < sizeof(ULONG))
                        return WSAEFAULT;
                    Status = ValidateMulticastInterface(*(ULONG *)OptionValue);
                    if (Status) return Status;
                    OptionLength = sizeof(ULONG);
                    break;

                case IP_MULTICAST_TTL:
                    if (Context->SocketType != SOCK_DGRAM && Context->SocketType != SOCK_RAW)
                        return WSAENOPROTOOPT;
                    if (!OptionValue || OptionLength < 1)
                        return WSAEFAULT;
                    MulticastValue = 0;
                    memcpy(&MulticastValue, OptionValue, min(OptionLength, (INT)sizeof(ULONG)));
                    if (MulticastValue > 255)
                        return WSAEINVAL;
                    OptionValue = (PCHAR)&MulticastValue;
                    OptionLength = sizeof(ULONG);
                    break;

                case IP_MULTICAST_LOOP:
                    if (Context->SocketType != SOCK_DGRAM && Context->SocketType != SOCK_RAW)
                        return WSAENOPROTOOPT;
                    if (!OptionValue || OptionLength < 1)
                        return WSAEFAULT;
                    MulticastValue = 0;
                    memcpy(&MulticastValue, OptionValue, min(OptionLength, (INT)sizeof(ULONG)));
                    MulticastValue = (MulticastValue != 0);
                    OptionValue = (PCHAR)&MulticastValue;
                    OptionLength = sizeof(ULONG);
                    break;

                case IP_UNICAST_IF:
                    if (!OptionValue || OptionLength < sizeof(ULONG))
                        return WSAEFAULT;
                    memcpy(&InterfaceIndex, OptionValue, sizeof(ULONG));
                    if (ntohl(InterfaceIndex) >= 0x01000000)
                        return WSAEADDRNOTAVAIL;
                    Status = ValidateMulticastInterface(InterfaceIndex);
                    if (Status == WSAEADDRNOTAVAIL)
                        return WSAEINVAL;
                    if (Status)
                        return Status;
                    OptionValue = (PCHAR)&InterfaceIndex;
                    OptionLength = sizeof(ULONG);
                    break;

                case IP_TTL:
                    if (!OptionValue || OptionLength < 1)
                        return WSAEFAULT;
                    break;

                case IP_ADD_MEMBERSHIP:
                case IP_DROP_MEMBERSHIP:
                    if (!OptionValue || OptionLength < sizeof(struct ip_mreq))
                        return WSAEFAULT;
                    OptionLength = sizeof(struct ip_mreq);
                    break;

                case IP_HDRINCL:
                    if (Context->SocketType != SOCK_RAW)
                        return WSAEINVAL;
                    if (!OptionValue || OptionLength < 1)
                        return WSAEFAULT;
                    memcpy(&RecvValue, OptionValue, min(OptionLength, (INT)sizeof(ULONG)));
                    RecvValue = (RecvValue != 0);
                    OptionValue = (PCHAR)&RecvValue;
                    OptionLength = sizeof(ULONG);
                    break;

                case IP_DONTFRAGMENT:
                case IP_PKTINFO:
                case IP_RECVTTL:
                case IP_RECVTOS:
                case IP_RECVECN:
                case IP_RECVDSTADDR:
                    if (!OptionValue || OptionLength < 1)
                        return WSAEFAULT;
                    memcpy(&RecvValue, OptionValue, min(OptionLength, (INT)sizeof(ULONG)));
                    RecvValue = (RecvValue != 0);
                    OptionValue = (PCHAR)&RecvValue;
                    OptionLength = sizeof(ULONG);
                    break;

                default:
                    if (!IsWindowsIpOption(OptionName))
                        return WSAENOPROTOOPT;
                    DPRINT1("Set: Received unsupported IPPROTO_IP option %d\n", OptionName);
                    return 0;
            }
            break;

        case IPPROTO_TCP:
            switch (OptionName)
            {
                case TCP_NODELAY:
                    if (Context->SocketType != SOCK_STREAM)
                        return WSAEINVAL;
                    if (OptionLength < sizeof(CHAR))
                    {
                        return WSAEFAULT;
                    }
                    break;

                case TCP_KEEPALIVE:
                case TCP_KEEPINTVL:
                case TCP_KEEPCNT:
                    return SetKeepAliveValue(Context, TdiAddressObjectHandle, TdiConnectionObjectHandle, OptionName, OptionValue, OptionLength);

                default:
                    /* Invalid option */
                    DPRINT1("Set: Received unexpected IPPROTO_TCP option %d\n", OptionName);
                    return 0;
            }
            break;

        case IPPROTO_IPV6:
            if (OptionName == IPV6_DONTFRAG)
            {
                if (!OptionValue || OptionLength < 1)
                    return WSAEFAULT;
                memcpy(&RecvValue, OptionValue, min(OptionLength, (INT)sizeof(ULONG)));
                RecvValue = (RecvValue != 0);
                OptionValue = (PCHAR)&RecvValue;
                OptionLength = sizeof(ULONG);
                Level = IPPROTO_IP;
                OptionName = IP_DONTFRAGMENT;
                break;
            }
            if (OptionName == IPV6_ADD_MEMBERSHIP || OptionName == IPV6_DROP_MEMBERSHIP)
            {
                if (!OptionValue || OptionLength < sizeof(struct ipv6_mreq))
                    return WSAEFAULT;
                OptionLength = sizeof(struct ipv6_mreq);
                break;
            }
            if (OptionName == IPV6_PKTINFO || OptionName == IPV6_HOPLIMIT ||
                OptionName == IPV6_RECVTCLASS || OptionName == IPV6_RECVECN)
            {
                if (!OptionValue || OptionLength < 1)
                    return WSAEFAULT;
                memcpy(&RecvValue, OptionValue, min(OptionLength, (INT)sizeof(ULONG)));
                RecvValue = (RecvValue != 0);
                OptionValue = (PCHAR)&RecvValue;
                OptionLength = sizeof(ULONG);
                break;
            }
            if (OptionName != IPV6_V6ONLY)
                return 0;
            if (!OptionValue || OptionLength < sizeof(DWORD))
                return WSAEFAULT;
            if (Context->SocketState != SocketStateCreated)
                return WSAEINVAL;
            Context->V6Only = *(DWORD *)OptionValue != 0;
            return 0;

        case IPPROTO_UDP:
            if (Context->SocketType != SOCK_DGRAM)
                return WSAEINVAL;
            switch (OptionName)
            {
                case UDP_NOCHECKSUM:
                    if (!OptionValue || OptionLength < sizeof(BOOLEAN))
                        return WSAEFAULT;
                    if (OptionLength >= sizeof(DWORD))
                        memcpy(&UdpValue, OptionValue, sizeof(DWORD));
                    else
                        UdpValue = *(PUCHAR)OptionValue;
                    UdpValue = (UdpValue == 0);
                    OptionValue = (PCHAR)&UdpValue;
                    OptionLength = sizeof(ULONG);
                    break;

                case UDP_SEND_MSG_SIZE:
                    if (!OptionValue || OptionLength < sizeof(DWORD))
                        return WSAEFAULT;
                    memcpy(&UdpValue, OptionValue, sizeof(DWORD));
                    OptionValue = (PCHAR)&UdpValue;
                    OptionLength = sizeof(ULONG);
                    break;

                case UDP_RECV_MAX_COALESCED_SIZE:
                    if (!OptionValue || OptionLength < sizeof(DWORD))
                        return WSAEFAULT;
                    memcpy(&Context->UdpRecvMaxCoalescedSize, OptionValue, sizeof(DWORD));
                    return 0;

                default:
                    return WSAEINVAL;
            }
            break;

        default:
            DPRINT1("Set: Received unexpected %d option %d\n", Level, OptionName);
            return WSAEINVAL;
    }

    /* If we get here, GetAddressOption must return something valid */
    GetTdiTypeId(Level, OptionName, &TdiType, &TdiId);
    ASSERT((TdiId != 0) && (TdiType != 0));

    Info = HeapAlloc(GetProcessHeap(), 0, sizeof(*Info) + OptionLength);
    if (!Info)
        return WSAENOBUFS;

    Info->ID.toi_entity.tei_entity = Context->AddrFileEntityType;
    Info->ID.toi_entity.tei_instance = Context->AddrFileInstance;
    Info->ID.toi_class = INFO_CLASS_PROTOCOL;
    Info->ID.toi_type = TdiType;
    Info->ID.toi_id = TdiId;
    Info->BufferSize = OptionLength;
    memcpy(Info->Buffer, OptionValue, OptionLength);

    if (Context->SocketState == SocketStateCreated && !(TdiType == INFO_TYPE_CONNECTION && TdiConnectionObjectHandle != NULL))
    {
        if (Context->SocketType != SOCK_STREAM && IsMembershipOption(Level, OptionName, &Join))
        {
            Error = ChangeUnboundMembership(Context, Level, Join, OptionValue);
            if (Error != NO_ERROR || !Join)
            {
                if (Error == NO_ERROR)
                    DropQueuedMembership(Context, OptionValue, OptionLength);
                HeapFree(GetProcessHeap(), 0, Info);
                return Error;
            }
        }
        if (Context->RequestQueue)
        {
            Queued = Context->RequestQueue;
            while ((NextQueued = Queued->Next))
            {
               Queued = NextQueued;
            }

            Queued->Next = HeapAlloc(GetProcessHeap(), 0, sizeof(QUEUED_REQUEST));
            if (!Queued->Next)
            {
                HeapFree(GetProcessHeap(), 0, Info);
                return WSAENOBUFS;
            }

            NextQueued = Queued->Next;
            NextQueued->Next = NULL;
            NextQueued->Info = Info;
        }
        else
        {
            Context->RequestQueue = HeapAlloc(GetProcessHeap(), 0, sizeof(QUEUED_REQUEST));
            if (!Context->RequestQueue)
            {
                HeapFree(GetProcessHeap(), 0, Info);
                return WSAENOBUFS;
            }

            Context->RequestQueue->Next = NULL;
            Context->RequestQueue->Info = Info;
        }

        if (Level == IPPROTO_IP && OptionName == IP_MULTICAST_IF)
            memcpy(&Context->MulticastInterface, OptionValue, sizeof(ULONG));
        if (Level == IPPROTO_IP && OptionName == IP_MULTICAST_TTL)
            memcpy(&Context->MulticastTTL, OptionValue, sizeof(ULONG));
        if (Level == IPPROTO_IP && OptionName == IP_MULTICAST_LOOP)
            memcpy(&Context->MulticastLoop, OptionValue, sizeof(ULONG));
        if (Level == IPPROTO_IP && OptionName == IP_UNICAST_IF)
            Context->UnicastInterface = ntohl(InterfaceIndex);
        if (Level == IPPROTO_UDP && OptionName == UDP_NOCHECKSUM)
            Context->UdpNoChecksum = (UdpValue == 0);
        if (Level == IPPROTO_UDP && OptionName == UDP_SEND_MSG_SIZE)
            Context->UdpSendMsgSize = UdpValue;
        if (Level == IPPROTO_IP && RecvInfoOptionBit(OptionName))
        {
            if (RecvValue)
                Context->RecvInfoOptions |= RecvInfoOptionBit(OptionName);
            else
                Context->RecvInfoOptions &= ~RecvInfoOptionBit(OptionName);
        }
        if (Level == IPPROTO_IP && OptionName == IP_TTL)
            Context->Ttl = *(PUCHAR)OptionValue;
        if (Level == IPPROTO_IP && OptionName == IP_DONTFRAGMENT)
            Context->DontFragment = (RecvValue != 0);
        if (Level == IPPROTO_IP && OptionName == IP_HDRINCL)
            Context->HeaderIncl = (RecvValue != 0);
        if (Level == SOL_SOCKET && OptionName == SO_KEEPALIVE)
            Context->KeepAlive = (*(DWORD *)OptionValue != 0);
        if (Level == IPPROTO_TCP && OptionName == TCP_NODELAY)
            Context->NoDelay = (*(PUCHAR)OptionValue != 0);
        return 0;
    }

    Status = SendRequest(Info, sizeof(*Info) + Info->BufferSize, IOCTL_TCP_SET_INFORMATION_EX,
                         ConnectionRequestHandle(Info, TdiAddressObjectHandle, TdiConnectionObjectHandle));
    if (!Status && Level == IPPROTO_IP && OptionName == IP_MULTICAST_IF)
        memcpy(&Context->MulticastInterface, OptionValue, sizeof(ULONG));
    if (!Status && Level == IPPROTO_IP && OptionName == IP_MULTICAST_TTL)
        memcpy(&Context->MulticastTTL, OptionValue, sizeof(ULONG));
    if (!Status && Level == IPPROTO_IP && OptionName == IP_MULTICAST_LOOP)
        memcpy(&Context->MulticastLoop, OptionValue, sizeof(ULONG));
    if (!Status && Level == IPPROTO_IP && OptionName == IP_UNICAST_IF)
        Context->UnicastInterface = ntohl(InterfaceIndex);
    if (!Status && Level == IPPROTO_UDP && OptionName == UDP_NOCHECKSUM)
        Context->UdpNoChecksum = (UdpValue == 0);
    if (!Status && Level == IPPROTO_UDP && OptionName == UDP_SEND_MSG_SIZE)
        Context->UdpSendMsgSize = UdpValue;
    if (!Status && Level == IPPROTO_IP && RecvInfoOptionBit(OptionName))
    {
        if (RecvValue)
            Context->RecvInfoOptions |= RecvInfoOptionBit(OptionName);
        else
            Context->RecvInfoOptions &= ~RecvInfoOptionBit(OptionName);
    }
    if (!Status && Level == IPPROTO_IP && OptionName == IP_TTL)
        Context->Ttl = *(PUCHAR)OptionValue;
    if (!Status && Level == IPPROTO_IP && OptionName == IP_DONTFRAGMENT)
        Context->DontFragment = (RecvValue != 0);
    if (!Status && Level == IPPROTO_IP && OptionName == IP_HDRINCL)
        Context->HeaderIncl = (RecvValue != 0);
    if (!Status && Level == SOL_SOCKET && OptionName == SO_KEEPALIVE)
        Context->KeepAlive = (*(DWORD *)OptionValue != 0);
    if (!Status && Level == IPPROTO_TCP && OptionName == TCP_NODELAY)
        Context->NoDelay = (*(PUCHAR)OptionValue != 0);

    HeapFree(GetProcessHeap(), 0, Info);

    return Status;
}


INT
EXPORT
WSHStringToAddress(
    IN      LPWSTR AddressString,
    IN      DWORD AddressFamily,
    IN      LPWSAPROTOCOL_INFOW ProtocolInfo    OPTIONAL,
    OUT     LPSOCKADDR Address,
    IN OUT  LPDWORD AddressStringLength)
{
    UNIMPLEMENTED;

    return NO_ERROR;
}

/* EOF */
