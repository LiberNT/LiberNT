/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the control codes of TCP, UDP and raw sockets: what they take, what they answer and which ones there are not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "helper.h"

#define UNREADABLE ((PVOID)(ULONG_PTR)0x10000)

static DWORD Returned;
static BOOL NeedsCompletion;

static INT Ioctl(PVOID Context, HANDLE Address, HANDLE Connection, DWORD Code, const void *Input, DWORD InputLength, void *Output,
                   DWORD OutputLength)
{
    Returned = 0x5555;
    return WSHIoctl(Context, 1, Address, Connection, Code, (PVOID)Input, InputLength, Output, OutputLength, &Returned, NULL, NULL,
                    &NeedsCompletion);
}

/* 0 is TCP, 1 UDP and 2 a raw socket; 3 and 4 are TCP and UDP over IPv6 */
static PVOID OpenKind(unsigned Kind)
{
    static const INT Types[] = { SOCK_STREAM, SOCK_DGRAM, SOCK_RAW, SOCK_STREAM, SOCK_DGRAM };
    static const INT Protocols[] = { IPPROTO_TCP, IPPROTO_UDP, IPPROTO_ICMP, IPPROTO_TCP, IPPROTO_UDP };

    return Open(Kind < 3 ? AF_INET : AF_INET6, Types[Kind], Protocols[Kind]);
}

/* A code that nobody knows is not supported. That is no matter of its arguments */
static void CheckCodes(void)
{
    static const struct { DWORD Code; INT Errors[5]; } Rows[] =
    {
        { 0x1234, { WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP } },
        { SIO_FLUSH, { WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP } },
        { SIO_FIND_ROUTE, { WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP, WSAEOPNOTSUPP } },
        { SIO_ASSOCIATE_HANDLE, { WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT } },
        { SIO_TRANSLATE_HANDLE, { WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT, WSAENOPROTOOPT } },
        { SIO_ENABLE_CIRCULAR_QUEUEING, { WSAEINVAL, NO_ERROR, NO_ERROR, WSAEINVAL, NO_ERROR } },
        { SIO_RCVALL, { WSAEINVAL, WSAEINVAL, WSAEINVAL, WSAEINVAL, WSAEINVAL } },
        { SIO_RCVALL_MCAST, { WSAEINVAL, WSAEINVAL, WSAEINVAL, WSAEINVAL, WSAEINVAL } },
        { SIO_RCVALL_IGMPMCAST, { WSAEINVAL, WSAEINVAL, WSAEINVAL, WSAEINVAL, WSAEINVAL } },
        { SIO_GET_INTERFACE_LIST, { NO_ERROR, NO_ERROR, NO_ERROR, WSAEINVAL, WSAEINVAL } }
    };
    ULONG Input = 1, Output[4];
    PVOID Context;
    unsigned Kind, i;
    INT Error;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        for (Kind = 0; Kind < 5; Kind++)
        {
            Context = OpenKind(Kind);
            Error = Ioctl(Context, NULL, NULL, Rows[i].Code, &Input, sizeof(Input), Output, sizeof(Output));
            HOST_CHECK_MSG(Error == Rows[i].Errors[Kind] && Returned == 0, "code %#x socket %u: %d", (unsigned)Rows[i].Code, Kind, Error);
            Close(Context);
        }
    }
}

static void CheckKeepAlive(void)
{
    struct tcp_keepalive Values[2] = { { 1, 1000, 500 } }, Off = { 0, 1000, 500 };
    PVOID Context = OpenKind(0), Datagram = OpenKind(1);
    const DWORD Code = SIO_KEEPALIVE_VALS;

    SentCount = 0;
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, NULL, sizeof(Off), NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, UNREADABLE, sizeof(Off), NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, NULL, 0, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, Values, sizeof(Off) - 1, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Datagram, NULL, NULL, Code, Values, sizeof(Off), NULL, 0) == WSAEOPNOTSUPP);
    HOST_CHECK(Ioctl(Datagram, NULL, NULL, Code, NULL, sizeof(Off), NULL, 0) == WSAEFAULT);

    /* More than the structure is fine */
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, Values, sizeof(Values), NULL, 0) == NO_ERROR && Returned == 0);
    HOST_CHECK(Get(Context, SOL_SOCKET, SO_KEEPALIVE) == 1 && Get(Context, IPPROTO_TCP, TCP_KEEPALIVE) == 1);
    HOST_CHECK(Get(Context, IPPROTO_TCP, TCP_KEEPINTVL) == 0);
    Bind(Context);
    HOST_CHECK(SentCount == 1 && WasSent(0, ADDRESS_HANDLE, INFO_TYPE_CONNECTION, TCP_SOCKET_KEEPALIVEVALS, Values, sizeof(Off)));

    /* Switched off, or with another value than 1, the times stay */
    Values[0].onoff = 2;
    Values[0].keepalivetime = 9000;
    HOST_CHECK(Ioctl(Context, ADDRESS_HANDLE, CONNECTION_HANDLE, Code, Values, sizeof(Off), NULL, 0) == NO_ERROR);
    HOST_CHECK(WasSent(1, CONNECTION_HANDLE, INFO_TYPE_CONNECTION, TCP_SOCKET_KEEPALIVEVALS, &Off, sizeof(Off)));
    HOST_CHECK(Get(Context, SOL_SOCKET, SO_KEEPALIVE) == 0 && Get(Context, IPPROTO_TCP, TCP_KEEPALIVE) == 1);
    Refuse = TRUE;
    Values[0].onoff = 1;
    HOST_CHECK(Ioctl(Context, ADDRESS_HANDLE, CONNECTION_HANDLE, Code, Values, sizeof(Off), NULL, 0) == WSAEINVAL);
    HOST_CHECK(Get(Context, SOL_SOCKET, SO_KEEPALIVE) == 0 && Get(Context, IPPROTO_TCP, TCP_KEEPALIVE) == 1);
    Refuse = FALSE;
    Close(Context);
    Close(Datagram);
}

static void CheckInitialRto(void)
{
    static const struct { USHORT Rtt; UCHAR Retransmissions; ULONG Sent; } Rows[] =
    {
        { 500, 3, MAKELONG(500, 4) },
        { TCP_INITIAL_RTO_UNSPECIFIED_RTT, TCP_INITIAL_RTO_UNSPECIFIED_MAX_SYN_RETRANSMISSIONS, 0 },
        { 0, TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS, MAKELONG(0, 1) }
    };
    PVOID Context = OpenKind(0), Datagram = OpenKind(1);
    TCP_INITIAL_RTO_PARAMETERS Parameters = { 0 };
    const DWORD Code = SIO_TCP_INITIAL_RTO;
    unsigned i;

    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, UNREADABLE, sizeof(Parameters), NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &Parameters, sizeof(Parameters) - 1, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Datagram, NULL, NULL, Code, &Parameters, sizeof(Parameters), NULL, 0) == WSAEOPNOTSUPP);
    HOST_CHECK(Ioctl(Datagram, NULL, NULL, Code, NULL, sizeof(Parameters), NULL, 0) == WSAEFAULT);
    Bind(Context);
    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        SentCount = 0;
        Parameters.Rtt = Rows[i].Rtt;
        Parameters.MaxSynRetransmissions = Rows[i].Retransmissions;
        /* It is kept with the address, even when there is a connection */
        HOST_CHECK(Ioctl(Context, ADDRESS_HANDLE, CONNECTION_HANDLE, Code, &Parameters, sizeof(Parameters), NULL, 0) == NO_ERROR);
        HOST_CHECK(WasSentValue(0, ADDRESS_HANDLE, INFO_TYPE_CONNECTION, TCP_SOCKET_INITIAL_RTO, Rows[i].Sent));
    }
    Close(Context);
    Close(Datagram);
}

static void CheckUdpReports(void)
{
    static const struct { ULONG Input; DWORD Length; ULONG Sent; } Rows[] = { { 1, 4, 1 }, { 0, 4, 0 }, { 5, 1, 1 }, { 0x100, 4, 0 } };
    PVOID Context = OpenKind(1), Stream = OpenKind(0);
    ULONG Input = 1;
    unsigned i;

    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_UDP_CONNRESET, NULL, 0, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_UDP_CONNRESET, NULL, 4, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_UDP_CONNRESET, UNREADABLE, 4, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Stream, NULL, NULL, SIO_UDP_CONNRESET, &Input, 4, NULL, 0) == WSAEINVAL);
    HOST_CHECK(Ioctl(Stream, NULL, NULL, SIO_UDP_NETRESET, &Input, 4, NULL, 0) == WSAEINVAL);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_UDP_NETRESET, NULL, 0, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_UDP_NETRESET, &Input, 4, NULL, 0) == NO_ERROR);
    Bind(Context);
    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        SentCount = 0;
        HOST_CHECK(Ioctl(Context, ADDRESS_HANDLE, NULL, SIO_UDP_CONNRESET, &Rows[i].Input, Rows[i].Length, NULL, 0) == NO_ERROR);
        HOST_CHECK_MSG(WasSentValue(0, ADDRESS_HANDLE, INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_UDP_CONNRESET, Rows[i].Sent), "row %u", i);
    }
    Close(Context);
    Close(Stream);
}

/* Two codes are other names for options */
static void CheckMulticast(void)
{
    PVOID Context = OpenKind(1), Stream = OpenKind(0), Six = OpenKind(4);
    ULONG Off = 0, Hops = 300;
    UCHAR Byte = 7;

    HOST_CHECK(Ioctl(Stream, NULL, NULL, SIO_MULTIPOINT_LOOPBACK, &Off, 4, NULL, 0) == WSAEINVAL);
    HOST_CHECK(Ioctl(Stream, NULL, NULL, SIO_MULTICAST_SCOPE, &Off, 4, NULL, 0) == WSAEINVAL);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_MULTIPOINT_LOOPBACK, &Off, 0, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_MULTICAST_SCOPE, NULL, 4, NULL, 0) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_MULTICAST_SCOPE, &Hops, 4, NULL, 0) == WSAEINVAL);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_MULTIPOINT_LOOPBACK, &Off, 4, NULL, 0) == NO_ERROR);
    HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_MULTICAST_SCOPE, &Byte, 1, NULL, 0) == NO_ERROR);
    HOST_CHECK(Get(Context, IPPROTO_IP, IP_MULTICAST_LOOP) == 0 && Get(Context, IPPROTO_IP, IP_MULTICAST_TTL) == 7);
    SentCount = 0;
    Bind(Context);
    HOST_CHECK(SentCount == 2 && WasSentValue(0, ADDRESS_HANDLE, INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_MCASTLOOP, 0) &&
               WasSentValue(1, ADDRESS_HANDLE, INFO_TYPE_ADDRESS_OBJECT, AO_OPTION_MCASTTTL, 7));
    HOST_CHECK(Ioctl(Six, NULL, NULL, SIO_MULTICAST_SCOPE, &Byte, 1, NULL, 0) == NO_ERROR);
    HOST_CHECK(Get(Six, IPPROTO_IPV6, IPV6_MULTICAST_HOPS) == 7);
    Close(Context);
    Close(Stream);
    Close(Six);
}

static void CheckBroadcast(void)
{
    static const INT Errors[] = { WSAEINVAL, NO_ERROR, NO_ERROR, WSAEINVAL, WSAENOPROTOOPT };
    SOCKADDR_IN Address;
    PVOID Context;
    unsigned Kind;

    for (Kind = 0; Kind < 5; Kind++)
    {
        Context = OpenKind(Kind);
        HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_GET_BROADCAST_ADDRESS, NULL, 0, &Address, sizeof(Address)) == Errors[Kind]);
        HOST_CHECK(Returned == (Errors[Kind] ? 0 : sizeof(Address)));
        if (Errors[Kind] == NO_ERROR)
        {
            HOST_CHECK(Address.sin_family == AF_INET && !Address.sin_port && Address.sin_addr.s_addr == INADDR_BROADCAST);
            HOST_CHECK(Ioctl(Context, NULL, NULL, SIO_GET_BROADCAST_ADDRESS, NULL, 0, &Address, 15) == WSAEFAULT);
        }
        Close(Context);
    }
}

static void CheckRoute(void)
{
    const DWORD Code = SIO_ROUTING_INTERFACE_QUERY;
    PVOID Context = OpenKind(1), Six = OpenKind(4);
    SOCKADDR_IN To = { AF_INET }, From;
    SOCKADDR_IN6 To6 = { AF_INET6 }, From6;

    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &To, sizeof(To), &From, sizeof(From)) == WSAEINVAL);
    To.sin_addr.s_addr = NET4(198u, 51, 100, 7);
    To.sin_port = htons(80);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, NULL, sizeof(To), &From, sizeof(From)) == WSAEINVAL);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &To, sizeof(To) - 1, &From, sizeof(From)) == WSAEINVAL);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &To, sizeof(To), &From, sizeof(From) - 1) == WSAEFAULT && Returned == sizeof(From));
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &To, sizeof(To), &From, sizeof(From)) == NO_ERROR && Returned == sizeof(From));
    HOST_CHECK(From.sin_family == AF_INET && !From.sin_port && From.sin_addr.s_addr == NET4(192u, 0, 2, 1));
    To.sin_addr.s_addr = NET4(203u, 0, 113, 5);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &To, sizeof(To), &From, sizeof(From)) == WSAENETUNREACH);
    To.sin_family = AF_INET6;
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &To, sizeof(To), &From, sizeof(From)) == WSAEAFNOSUPPORT);

    HOST_CHECK(Ioctl(Six, NULL, NULL, Code, &To6, sizeof(To6), &From6, sizeof(From6)) == WSAEINVAL);
    To6.sin6_addr.u.Byte[0] = 0x20;
    HOST_CHECK(Ioctl(Six, NULL, NULL, Code, &To6, sizeof(To6) - 1, &From6, sizeof(From6)) == WSAEINVAL);
    HOST_CHECK(Ioctl(Six, NULL, NULL, Code, &To6, sizeof(To6), &From6, sizeof(From6)) == NO_ERROR && Returned == sizeof(From6));
    HOST_CHECK(From6.sin6_family == AF_INET6 && !From6.sin6_port && From6.sin6_addr.u.Byte[15] == 1);
    Close(Context);
    Close(Six);
}

typedef struct
{
    SOCKET_ADDRESS_LIST List;
    SOCKET_ADDRESS More[2];
} ADDRESS_LIST;

static void Fill(ADDRESS_LIST *List, SOCKADDR_IN6 *Addresses, INT Count)
{
    INT i;

    List->List.iAddressCount = Count;
    for (i = 0; i < Count; i++)
    {
        (&List->List.Address[0])[i].lpSockaddr = (PSOCKADDR)&Addresses[i];
        (&List->List.Address[0])[i].iSockaddrLength = sizeof(Addresses[i]);
    }
}

/* The answer points to the addresses of the caller, wherever these are */
static void CheckSort(void)
{
    const DWORD Code = SIO_ADDRESS_LIST_SORT, Two = FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address[2]);
    PVOID Context = OpenKind(4), Four = OpenKind(1);
    SOCKADDR_IN6 Addresses[3] = { { AF_INET6 }, { AF_INET6 }, { AF_INET6 } };
    ADDRESS_LIST List, Answer;
    SOCKET_ADDRESS *Sorted = Answer.List.Address;

    /* An address without a meaning and a group stay in the list */
    Addresses[0].sin6_addr.u.Byte[0] = 0xff;
    Addresses[0].sin6_addr.u.Byte[1] = 2;
    Addresses[0].sin6_addr.u.Byte[15] = 1;
    Addresses[2].sin6_addr.u.Byte[15] = 1;
    Fill(&List, Addresses, 3);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, sizeof(Answer)) == NO_ERROR);
    HOST_CHECK(Returned == sizeof(Answer) && Answer.List.iAddressCount == 3);
    HOST_CHECK(Sorted[0].lpSockaddr == (PSOCKADDR)&Addresses[2] && Sorted[1].lpSockaddr == (PSOCKADDR)&Addresses[0] &&
               (&Sorted[0])[2].lpSockaddr == (PSOCKADDR)&Addresses[1]);
    HOST_CHECK(Sorted[0].iSockaddrLength == sizeof(Addresses[0]) && !Addresses[0].sin6_scope_id && !Addresses[2].sin6_scope_id);

    /* In place, and without one whose interface nobody knows */
    Addresses[0].sin6_addr.u.Byte[0] = 0xfe;
    Addresses[0].sin6_addr.u.Byte[1] = 0x80;
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &List, sizeof(List)) == NO_ERROR);
    HOST_CHECK(Returned == Two && List.List.iAddressCount == 2 && List.List.Address[0].lpSockaddr == (PSOCKADDR)&Addresses[2]);
    Fill(&List, Addresses, 0);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, sizeof(Answer)) == NO_ERROR);
    HOST_CHECK(Returned == FIELD_OFFSET(SOCKET_ADDRESS_LIST, Address) && Answer.List.iAddressCount == 0);

    /* Whatever is wrong with the list, it is an invalid argument without an answer */
    Fill(&List, Addresses + 1, 2);
    HOST_CHECK(Ioctl(Four, NULL, NULL, Code, &List, sizeof(List), &Answer, sizeof(Answer)) == WSAEINVAL);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, NULL, sizeof(List), &Answer, sizeof(Answer)) == WSAEFAULT);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, 2, &Answer, sizeof(Answer)) == WSAEINVAL && !Returned);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, Two - 1, &Answer, sizeof(Answer)) == WSAEINVAL && !Returned);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, Two - 1) == WSAEINVAL && !Returned);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), NULL, 0) == WSAEINVAL && !Returned);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, Two) == NO_ERROR && Returned == Two);
    List.List.iAddressCount = -1;
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, sizeof(Answer)) == WSAEINVAL);
    List.List.iAddressCount = 2;
    List.List.Address[0].iSockaddrLength = sizeof(SOCKADDR_IN);
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, sizeof(Answer)) == WSAEINVAL && !Returned);
    List.List.Address[0].iSockaddrLength = sizeof(SOCKADDR_IN6);
    List.List.Address[0].lpSockaddr = UNREADABLE;
    HOST_CHECK(Ioctl(Context, NULL, NULL, Code, &List, sizeof(List), &Answer, sizeof(Answer)) == WSAEFAULT && !Returned);
    HOST_CHECK(OpenHandles == 0);
    Close(Context);
    Close(Four);
}

int main(void)
{
    CheckCodes();
    CheckKeepAlive();
    CheckInitialRto();
    CheckUdpReports();
    CheckMulticast();
    CheckBroadcast();
    CheckRoute();
    CheckSort();
    return HOST_CHECK_DONE();
}
