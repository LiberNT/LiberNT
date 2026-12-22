/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WS-Discovery client: the Probe, the matches, the metadata exchange, the cache feed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * One probe cycle (discovery_core.h has the messages and the record): the Probe goes out on
 * UDP 3702 to 239.255.255.250 and [ff02::c] on every interface that is up, and to the
 * configured unicast ProbeHost (a network without multicast, a VM with user-mode networking);
 * ProbeMatches are collected for the window; then each match's XAddr gets the Get over HTTP
 * (host:5357) and the GetResponse's names go to the known-servers cache. A thread repeats the
 * cycle at the service's start and every interval. The host test compiles the cycle itself
 * (SMBC_DISCOVERY_HOST) against a responder on the loopback.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SMBC_DISCOVERY_HOST
/* the host test: POSIX sockets, no Windows */
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/select.h>
#include <sys/time.h>
typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR   (-1)
#define closesocket close
#define SMBC_WSD_LOG(...)  fprintf(stderr, __VA_ARGS__)
#include "discovery_core.h"
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include "smbc.h"
#include "discovery_core.h"
#include "servers.h"
#define SMBC_WSD_LOG SmbcLog
#endif

#define SMBC_WSD_PORT_WIRE      3702
#define SMBC_WSD_HOPS           1        /* the link only, as the protocol's multicast goes */
#define SMBC_WSD_WINDOW_MS      2000     /* the collection window (a responder may delay up to 250 ms) */
#define SMBC_WSD_INTERVAL_MS    120000   /* the thread's period */
#define SMBC_WSD_CONNECT_MS     3000
#define SMBC_WSD_HTTP_MS        4000
#define SMBC_WSD_TARGETS_MAX    32
#define SMBC_WSD_PACKET_SIZE    8192     /* a SOAP-over-UDP datagram is at most 64 KB; a ProbeMatches is far smaller */

/* where the Probe goes: the multicast groups per interface, and the unicast host */
typedef struct _SMBC_WSD_TARGET {
    struct sockaddr_storage Address;
    socklen_t Length;
    struct in_addr IfAddress4;   /* IP_MULTICAST_IF of an IPv4 multicast target */
    unsigned int IfIndex6;       /* IPV6_MULTICAST_IF and the scope of an IPv6 multicast target */
} SMBC_WSD_TARGET;

/* ---- the clock, the UUID, the sockets ----------------------------------------------------------- */

static unsigned long
SmbcWsdNow(void)
{
#ifdef SMBC_DISCOVERY_HOST
    struct timespec Ts;

    clock_gettime(CLOCK_MONOTONIC, &Ts);
    return (unsigned long)(Ts.tv_sec * 1000 + Ts.tv_nsec / 1000000);
#else
    return (unsigned long)GetTickCount();
#endif
}

/* text into a bounded buffer, always terminated */
static void
SmbcWsdCopyText(char *Dst, size_t Cap, const char *Src)
{
    size_t Length = strlen(Src);

    if (Length >= Cap)
        Length = Cap - 1;
    memcpy(Dst, Src, Length);
    Dst[Length] = 0;
}

static void
SmbcWsdUuid(unsigned char Uuid[16])
{
#ifdef SMBC_DISCOVERY_HOST
    static unsigned long Seed;
    int i;

    if (Seed == 0)
        Seed = (unsigned long)time(NULL) ^ ((unsigned long)getpid() << 16);
    for (i = 0; i < 16; i++)
    {
        Seed = Seed * 1103515245 + 12345;
        Uuid[i] = (unsigned char)(Seed >> 16);
    }
    Uuid[6] = (unsigned char)((Uuid[6] & 0x0F) | 0x40);   /* version 4 */
    Uuid[8] = (unsigned char)((Uuid[8] & 0x3F) | 0x80);   /* the variant */
#else
    UUID Value;

    if (UuidCreate(&Value) != RPC_S_OK)
    {
        memset(Uuid, 0, 16);
        return;
    }
    memcpy(Uuid, &Value, 16);
#endif
}

static void
SmbcWsdClose(SOCKET Socket)
{
    if (Socket != INVALID_SOCKET)
        closesocket(Socket);
}

static void
SmbcWsdTimeout(struct timeval *Timeout, unsigned long Ms)
{
    Timeout->tv_sec = (long)(Ms / 1000);
    Timeout->tv_usec = (long)((Ms % 1000) * 1000);
}

/* a TCP connection to Host:Port within the timeout, INVALID_SOCKET when it failed */
static SOCKET
SmbcWsdConnect(const char *Host, unsigned short Port, unsigned long TimeoutMs)
{
    struct addrinfo Hints, *Res, *Ai;
    SOCKET Sock = INVALID_SOCKET;
    char PortText[8];
    int Error;

    memset(&Hints, 0, sizeof(Hints));
    Hints.ai_family = AF_UNSPEC;
    Hints.ai_socktype = SOCK_STREAM;
    sprintf(PortText, "%u", (unsigned)Port);
    if (getaddrinfo(Host, PortText, &Hints, &Res) != 0)
        return INVALID_SOCKET;
    for (Ai = Res; Ai != NULL; Ai = Ai->ai_next)
    {
        fd_set WriteFds;
        struct timeval Timeout;
        socklen_t OptionLength = sizeof(Error);

        Sock = socket(Ai->ai_family, Ai->ai_socktype, Ai->ai_protocol);
        if (Sock == INVALID_SOCKET)
            continue;
#ifdef SMBC_DISCOVERY_HOST
        fcntl(Sock, F_SETFL, fcntl(Sock, F_GETFL, 0) | O_NONBLOCK);
#else
        {
            u_long NonBlocking = 1;

            ioctlsocket(Sock, FIONBIO, &NonBlocking);
        }
#endif
        if (connect(Sock, Ai->ai_addr, Ai->ai_addrlen) == 0)
            break;
#ifdef SMBC_DISCOVERY_HOST
        if (errno != EINPROGRESS)
#else
        if (WSAGetLastError() != WSAEWOULDBLOCK)
#endif
        {
            SmbcWsdClose(Sock);
            Sock = INVALID_SOCKET;
            continue;
        }
        /* the connection in flight: wait for it to be writable, then read its result */
        FD_ZERO(&WriteFds);
        FD_SET(Sock, &WriteFds);
        SmbcWsdTimeout(&Timeout, TimeoutMs);
        if (select((int)Sock + 1, NULL, &WriteFds, NULL, &Timeout) <= 0)
        {
            SmbcWsdClose(Sock);
            Sock = INVALID_SOCKET;
            continue;
        }
        Error = 0;
        if (getsockopt(Sock, SOL_SOCKET, SO_ERROR, (void *)&Error, &OptionLength) != 0 || Error != 0)
        {
            SmbcWsdClose(Sock);
            Sock = INVALID_SOCKET;
            continue;
        }
        break;
    }
    freeaddrinfo(Res);
    if (Sock != INVALID_SOCKET)
    {
#ifdef SMBC_DISCOVERY_HOST
        fcntl(Sock, F_SETFL, fcntl(Sock, F_GETFL, 0) & ~O_NONBLOCK);
#else
        u_long Blocking = 0;

        ioctlsocket(Sock, FIONBIO, &Blocking);
#endif
    }
    return Sock;
}

/* the whole buffer out on a connected socket before the deadline; 0 on success */
static int
SmbcWsdSendAll(SOCKET Sock, const char *Buffer, size_t Length, unsigned long Deadline)
{
    while (Length != 0)
    {
        fd_set WriteFds;
        struct timeval Timeout;
        unsigned long Now = SmbcWsdNow();
        int Sent;

        if (Now >= Deadline)
            return -1;
        FD_ZERO(&WriteFds);
        FD_SET(Sock, &WriteFds);
        SmbcWsdTimeout(&Timeout, Deadline - Now);
        if (select((int)Sock + 1, NULL, &WriteFds, NULL, &Timeout) <= 0)
            return -1;
        Sent = (int)send(Sock, Buffer, Length, 0);
        if (Sent <= 0)
            return -1;
        Buffer += Sent;
        Length -= (size_t)Sent;
    }
    return 0;
}

/* ---- the Get over HTTP -------------------------------------------------------------------------- */

/* the GetResponse of the device at XAddr into Device; 0 on success */
static void SmbcWsdLogNamespaces(const char *Packet, size_t Len);

static int
SmbcWsdGet(const char *XAddr, PSMBC_WSD_DEVICE Device)
{
    char Host[SMBC_WSD_HOST_SIZE], Path[SMBC_WSD_HOST_SIZE], HostHeader[SMBC_WSD_HOST_SIZE + 8];
    char Envelope[SMBC_WSD_ENVELOPE_SIZE], Request[SMBC_WSD_ENVELOPE_SIZE + 256];
    char Reply[SMBC_WSD_HTTP_SIZE];
    char MessageId[SMBC_WSD_MESSAGE_ID_SIZE];
    unsigned char Uuid[16];
    unsigned short Port;
    SOCKET Sock;
    size_t Used = 0, BodyStart = 0, BodyLength = 0, Needed = 0;
    unsigned long Deadline;
    int Status, Length, Complete = 0, Result = -1;

    if (SmbcWsdSplitXAddr(XAddr, Host, sizeof(Host), &Port, Path, sizeof(Path)))
    {
        SMBC_WSD_LOG("smbc: wsd: not an http transport address: %s\n", XAddr);
        return -1;
    }
    SmbcWsdUuid(Uuid);
    SmbcWsdMessageId(Uuid, MessageId);
    Length = SmbcWsdBuildGet(Envelope, sizeof(Envelope), MessageId, XAddr);
    if (Length < 0)
        return -1;
    if (strchr(Host, ':') != NULL)
        Length = sprintf(HostHeader, "[%s]:%u", Host, (unsigned)Port);
    else
        Length = sprintf(HostHeader, "%s:%u", Host, (unsigned)Port);
    if (Length < 0)
        return -1;
    Length = SmbcWsdBuildHttpPost(Request, sizeof(Request), HostHeader, Path, Envelope);
    if (Length < 0)
        return -1;
    Sock = SmbcWsdConnect(Host, Port, SMBC_WSD_CONNECT_MS);
    if (Sock == INVALID_SOCKET)
    {
        SMBC_WSD_LOG("smbc: wsd: cannot connect to %s\n", HostHeader);
        return -1;
    }
    Deadline = SmbcWsdNow() + SMBC_WSD_HTTP_MS;
    if (SmbcWsdSendAll(Sock, Request, (size_t)Length, Deadline))
        goto out;
    /* the reply: the headers, then the body by its Content-Length, until the deadline or the close */
    while (!Complete && Used < sizeof(Reply) - 1)
    {
        fd_set ReadFds;
        struct timeval Timeout;
        unsigned long Now = SmbcWsdNow();
        int Received;

        if (Now >= Deadline)
            break;
        FD_ZERO(&ReadFds);
        FD_SET(Sock, &ReadFds);
        SmbcWsdTimeout(&Timeout, Deadline - Now);
        if (select((int)Sock + 1, &ReadFds, NULL, NULL, &Timeout) <= 0)
            break;
        Received = (int)recv(Sock, Reply + Used, sizeof(Reply) - Used - 1, 0);
        if (Received < 0)
            break;
        if (Received == 0)
        {
            Complete = 1;   /* the server closed: what came is the reply */
            break;
        }
        Used += (size_t)Received;
        Reply[Used] = 0;
        Status = SmbcWsdParseHttpReply(Reply, Used, &BodyStart, &BodyLength, &Needed);
        if (Status < 0)
            break;
        if (Status > 0)
        {
            Complete = 1;
            break;
        }
    }
    if (!Complete)
        goto out;
    Status = SmbcWsdParseHttpReply(Reply, Used, &BodyStart, &BodyLength, &Needed);
    if (Status != 200)
    {
        if (Status > 0)
            SMBC_WSD_LOG("smbc: wsd: %s answered %d to the Get\n", HostHeader, Status);
        goto out;
    }
    if (SmbcWsdParseGetResponse(Reply + BodyStart, BodyLength, MessageId, Device) != 0)
        goto out;
    SmbcWsdLogNamespaces(Reply + BodyStart, BodyLength);
    SmbcWsdCopyText(Device->Address, sizeof(Device->Address), HostHeader);
    Result = 0;
out:
    SmbcWsdClose(Sock);
    return Result;
}

/* ---- one cycle ---------------------------------------------------------------------------------- */

/* the namespace declarations a document carries, for the log: what the devices really send */
static void
SmbcWsdLogNamespaces(const char *Packet, size_t Len)
{
    char Line[512];
    size_t Used = 0, Pos = 0, i;
    int Count = 0;

    while (Count < 8)
    {
        const char *End = Packet + Len, *Decl, *Quote, *Close = NULL;

        for (i = Pos; i + 5 <= Len; i++)
            if (memcmp(Packet + i, "xmlns", 5) == 0)
                break;
        if (i + 5 > Len)
            break;
        Decl = Packet + i;
        for (Quote = Decl + 5; Quote < End && Quote < Decl + 200; Quote++)
        {
            if (*Quote != '"')
                continue;
            for (Close = Quote + 1; Close < End && Close < Quote + 200; Close++)
                if (*Close == '"')
                    break;
            break;
        }
        if (Close == NULL || Close >= End)
            break;
        Pos = (size_t)(Close - Packet) + 1;
        if (Used == 0 && SmbcWsdAppendStr(Line, sizeof(Line), &Used, "smbc: wsd: namespaces:"))
            break;
        if (SmbcWsdAppend(Line, sizeof(Line), &Used, " ", 1) ||
            SmbcWsdAppend(Line, sizeof(Line), &Used, Decl, (size_t)(Close - Decl) + 1))
            break;
        Count++;
    }
    if (Count > 0)
    {
        SmbcWsdAppend(Line, sizeof(Line), &Used, "\n", 1);
        SMBC_WSD_LOG("%s", Line);
    }
}

/* one datagram read from a ready socket into the probe */
static void
SmbcWsdReceive(SOCKET Sock, PSMBC_WSD_PROBE Probe, char *Packet, size_t PacketSize)
{
    int Length = (int)recvfrom(Sock, Packet, PacketSize, 0, NULL, NULL);
    int Fed;

    if (Length <= 0)
        return;
    Fed = SmbcWsdProbeFeed(Probe, Packet, (size_t)Length);
    if (Fed < 0)
        SMBC_WSD_LOG("smbc: wsd: a malformed ProbeMatches was ignored\n");
    else if (Fed > 0)
        SmbcWsdLogNamespaces(Packet, (size_t)Length);
}

/* the Probe to every target, ProbeMatches collected for the window, then the Get of each
 * match; the devices whose names were read are handed to Found; returns them, -1 when no
 * target could be probed */
static int
SmbcDiscoveryCycle(const SMBC_WSD_TARGET *Targets, size_t Count, unsigned long WindowMs,
                   void (*Found)(const SMBC_WSD_DEVICE *Device, void *Context), void *Context)
{
    SMBC_WSD_PROBE Probe;
    char Envelope[SMBC_WSD_ENVELOPE_SIZE];
    char Packet[SMBC_WSD_PACKET_SIZE];
    unsigned char Uuid[16];
    int Hops = SMBC_WSD_HOPS;
    unsigned long Start, Sent = 0;
    SOCKET Sock4 = INVALID_SOCKET, Sock6 = INVALID_SOCKET;
    int Length, FoundCount = 0;
    const SMBC_WSD_MATCH *Match;
    size_t i;

    if (Count == 0)
        return 0;
    SmbcWsdUuid(Uuid);
    SmbcWsdMessageId(Uuid, Probe.MessageId);
    SmbcWsdProbeStart(&Probe, Probe.MessageId);
    Length = SmbcWsdBuildProbe(Envelope, sizeof(Envelope), Probe.MessageId);
    if (Length < 0)
        return -1;
    /* one socket per family: an answer comes back to the port the Probe left from */
    for (i = 0; i < Count; i++)
    {
        if (Targets[i].Address.ss_family == AF_INET && Sock4 == INVALID_SOCKET)
            Sock4 = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        else if (Targets[i].Address.ss_family == AF_INET6 && Sock6 == INVALID_SOCKET)
            Sock6 = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    }
    if (Sock4 != INVALID_SOCKET)
        setsockopt(Sock4, IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&Hops, sizeof(Hops));
    if (Sock6 != INVALID_SOCKET)
        setsockopt(Sock6, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, (const char *)&Hops, sizeof(Hops));
    for (i = 0; i < Count; i++)
    {
        SOCKET Sock = Targets[i].Address.ss_family == AF_INET ? Sock4 : Sock6;

        if (Sock == INVALID_SOCKET)
            continue;
        if (Targets[i].Address.ss_family == AF_INET && Targets[i].IfAddress4.s_addr != 0)
            setsockopt(Sock, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&Targets[i].IfAddress4,
                       sizeof(Targets[i].IfAddress4));
        if (Targets[i].Address.ss_family == AF_INET6 && Targets[i].IfIndex6 != 0)
            setsockopt(Sock, IPPROTO_IPV6, IPV6_MULTICAST_IF, (const char *)&Targets[i].IfIndex6,
                       sizeof(Targets[i].IfIndex6));
        if (sendto(Sock, Envelope, Length, 0, (const struct sockaddr *)&Targets[i].Address, Targets[i].Length) > 0)
            Sent++;
        else
            SMBC_WSD_LOG("smbc: wsd: the Probe to a target did not go out\n");
    }
    if (Sent == 0)
    {
        SmbcWsdClose(Sock4);
        SmbcWsdClose(Sock6);
        return -1;
    }
    /* the window */
    Start = SmbcWsdNow();
    while (SmbcWsdNow() - Start < WindowMs)
    {
        fd_set ReadFds;
        struct timeval Timeout;
        unsigned long Now = SmbcWsdNow();
        int N = 0, Ready;

        FD_ZERO(&ReadFds);
        if (Sock4 != INVALID_SOCKET)
        {
            FD_SET(Sock4, &ReadFds);
            N = (int)Sock4 + 1;
        }
        if (Sock6 != INVALID_SOCKET)
        {
            FD_SET(Sock6, &ReadFds);
            if ((int)Sock6 + 1 > N)
                N = (int)Sock6 + 1;
        }
        SmbcWsdTimeout(&Timeout, WindowMs - (Now - Start));
        Ready = select(N, &ReadFds, NULL, NULL, &Timeout);
        if (Ready <= 0)
            break;
        if (Sock4 != INVALID_SOCKET && FD_ISSET(Sock4, &ReadFds))
            SmbcWsdReceive(Sock4, &Probe, Packet, sizeof(Packet));
        if (Sock6 != INVALID_SOCKET && FD_ISSET(Sock6, &ReadFds))
            SmbcWsdReceive(Sock6, &Probe, Packet, sizeof(Packet));
    }
    SmbcWsdClose(Sock4);
    SmbcWsdClose(Sock6);
    SmbcWsdProbeEnd(&Probe);
    /* the Get of each match: the device's names */
    while (SmbcWsdProbeNext(&Probe, &Match))
    {
        SMBC_WSD_DEVICE Device;

        if (SmbcWsdGet(Match->XAddrs, &Device) == 0)
        {
            FoundCount++;
            if (Found != NULL)
                Found(&Device, Context);
        }
    }
    return FoundCount;
}

#ifndef SMBC_DISCOVERY_HOST
/* ---- the service side: the interfaces, the configuration, the thread, the cache -------------------- */

/* the configuration of the probe thread, as SmbcWsdReadSettings reads it */
typedef struct _SMBC_DISCOVERY_SETTINGS {
    BOOL Enabled;
    WCHAR ProbeHost[SMBC_WSD_HOST_SIZE];   /* "host[:port]", empty when none */
    ULONG IntervalMs;
    ULONG WindowMs;
} SMBC_DISCOVERY_SETTINGS;

static HANDLE g_WsdStop;
static HANDLE g_WsdThread;
static SMBC_DISCOVERY_SETTINGS g_WsdSettings;

/* UTF-8 (libsmb2's and the wire's text) into a terminated UTF-16 buffer */
static BOOL
SmbcWsdUtf8ToWide(const char *Text, PWSTR Out, ULONG Chars)
{
    int Length = MultiByteToWideChar(CP_UTF8, 0, Text, -1, Out, Chars);

    return Length > 0 && Length <= (int)Chars;
}

/* the name a UNC can name the device by: pub:Computer's name, or the friendly name when it
 * reads like a computer name (a description, with spaces, does not) */
static BOOL
SmbcWsdServerName(const SMBC_WSD_DEVICE *Device, PWSTR Name, ULONG Chars)
{
    const char *Source = Device->Computer[0] ? Device->Computer : Device->FriendlyName;
    ULONG i, Length = (ULONG)strlen(Source);

    if (Length == 0 || Length >= Chars || Length > 63)
        return FALSE;
    for (i = 0; i < Length; i++)
    {
        char Ch = Source[i];

        if ((unsigned char)Ch <= ' ' || strchr("\\/:*?\"<>|", Ch) != NULL)
            return FALSE;
    }
    return SmbcWsdUtf8ToWide(Source, Name, Chars);
}

/* the GetResponse of one device: its name, its transport address and its friendly name as the
 * comment go to the cache (the friendly name is the comment only when it is not the name) */
static void
SmbcWsdFeed(const SMBC_WSD_DEVICE *Device, void *Context)
{
    WCHAR Name[SMBC_WSD_NAME_SIZE], Address[SMBC_WSD_HOST_SIZE], Comment[SMBC_WSD_NAME_SIZE];
    char Host[SMBC_WSD_HOST_SIZE], Path[SMBC_WSD_HOST_SIZE];
    const char *Source = Device->Computer[0] ? Device->Computer : Device->FriendlyName;
    unsigned short Port;
    PWSTR Where = NULL, Remark = NULL;

    UNREFERENCED_PARAMETER(Context);
    if (!SmbcWsdServerName(Device, Name, ARRAYSIZE(Name)))
    {
        SmbcLog("smbc: wsd: a device without a computer name (friendly %s)\n", Device->FriendlyName);
        return;
    }
    if (SmbcWsdSplitXAddr(Device->XAddrs, Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0 &&
        SmbcWsdUtf8ToWide(Host, Address, ARRAYSIZE(Address)))
        Where = Address;
    if (Device->FriendlyName[0] != 0 && _stricmp(Device->FriendlyName, Source) != 0 &&
        SmbcWsdUtf8ToWide(Device->FriendlyName, Comment, ARRAYSIZE(Comment)))
        Remark = Comment;
    if (!SmbcServersRemember(Name, Where, L"wsd", Remark))
        SmbcLog("smbc: wsd: %S could not be written to the known servers\n", Name);
}

/* the Probe's targets: the multicast group on every interface that is up, as the resolver
 * enumerates them, then the configured unicast host */
static size_t
SmbcWsdTargets(SMBC_WSD_TARGET *Targets, size_t Max)
{
    ULONG Size = 16384;
    PIP_ADAPTER_ADDRESSES List, Adapter;
    DWORD Error;
    size_t Count = 0;

    for (;;)
    {
        List = malloc(Size);
        if (List == NULL)
            return 0;
        Error = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                     GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME, NULL, List, &Size);
        if (Error != ERROR_BUFFER_OVERFLOW)
            break;
        free(List);
    }
    if (Error != ERROR_SUCCESS)
    {
        free(List);
        return 0;
    }
    for (Adapter = List; Adapter != NULL; Adapter = Adapter->Next)
    {
        PIP_ADAPTER_UNICAST_ADDRESS Unicast;
        BOOL Have4 = FALSE, Have6 = FALSE;

        if (Adapter->OperStatus != IfOperStatusUp || Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        for (Unicast = Adapter->FirstUnicastAddress; Unicast != NULL; Unicast = Unicast->Next)
        {
            const SOCKADDR *Address = Unicast->Address.lpSockaddr;

            if (Address == NULL || Count + 2 >= Max)
                continue;
            if (Address->sa_family == AF_INET && !Have4)
            {
                struct sockaddr_in *In = (struct sockaddr_in *)&Targets[Count].Address;

                memset(&Targets[Count], 0, sizeof(Targets[Count]));
                In->sin_family = AF_INET;
                In->sin_port = htons(SMBC_WSD_PORT_WIRE);
                In->sin_addr.s_addr = htonl(0xEFFFFFFA);   /* 239.255.255.250 */
                Targets[Count].IfAddress4 = ((const struct sockaddr_in *)Address)->sin_addr;
                Targets[Count].Length = sizeof(struct sockaddr_in);
                Count++;
                Have4 = TRUE;
            }
            else if (Address->sa_family == AF_INET6 && !Have6 && Adapter->Ipv6IfIndex)
            {
                struct sockaddr_in6 *In6 = (struct sockaddr_in6 *)&Targets[Count].Address;

                memset(&Targets[Count], 0, sizeof(Targets[Count]));
                In6->sin6_family = AF_INET6;
                In6->sin6_port = htons(SMBC_WSD_PORT_WIRE);
                In6->sin6_addr.s6_addr[0] = 0xFF;
                In6->sin6_addr.s6_addr[1] = 0x02;
                In6->sin6_addr.s6_addr[13] = 0x0C;   /* ff02::c */
                In6->sin6_scope_id = Adapter->Ipv6IfIndex;
                Targets[Count].IfIndex6 = Adapter->Ipv6IfIndex;
                Targets[Count].Length = sizeof(struct sockaddr_in6);
                Count++;
                Have6 = TRUE;
            }
        }
    }
    free(List);
    /* the configured unicast host, "host" or "host:port": a network without multicast */
    if (g_WsdSettings.ProbeHost[0] != 0)
    {
        struct addrinfo Hints, *Res, *Ai;
        char Host[SMBC_WSD_HOST_SIZE];
        ULONG Port = SMBC_WSD_PORT_WIRE, i;
        char *Colon;

        for (i = 0; g_WsdSettings.ProbeHost[i] != 0 && i < sizeof(Host) - 1; i++)
            Host[i] = (char)g_WsdSettings.ProbeHost[i];
        Host[i] = 0;
        Colon = strchr(Host, ':');
        if (Colon != NULL && strrchr(Host, ':') == Colon)   /* one colon: a port, not IPv6 */
        {
            *Colon = 0;
            Port = (ULONG)atoi(Colon + 1);
            if (Port == 0 || Port > 65535)
                Port = SMBC_WSD_PORT_WIRE;
        }
        memset(&Hints, 0, sizeof(Hints));
        Hints.ai_family = AF_UNSPEC;
        Hints.ai_socktype = SOCK_DGRAM;
        if (getaddrinfo(Host, NULL, &Hints, &Res) == 0)
        {
            for (Ai = Res; Ai != NULL && Count < Max; Ai = Ai->ai_next)
            {
                if (Ai->ai_family != AF_INET && Ai->ai_family != AF_INET6)
                    continue;
                memset(&Targets[Count], 0, sizeof(Targets[Count]));
                memcpy(&Targets[Count].Address, Ai->ai_addr, Ai->ai_addrlen);
                Targets[Count].Length = Ai->ai_addrlen;
                if (Ai->ai_family == AF_INET)
                    ((struct sockaddr_in *)&Targets[Count].Address)->sin_port = htons((u_short)Port);
                else
                    ((struct sockaddr_in6 *)&Targets[Count].Address)->sin6_port = htons((u_short)Port);
                Count++;
            }
            freeaddrinfo(Res);
        }
        else
            SmbcLog("smbc: wsd: the probe host does not resolve\n");
    }
    return Count;
}

/* the configuration: HKLM\SOFTWARE\LiberNT\SmbClient\Discovery (Enabled, ProbeHost,
 * IntervalSeconds, WindowMs); the defaults when the key is absent */
static void
SmbcWsdReadSettings(VOID)
{
    HKEY Key;
    DWORD Size, Value;
    WCHAR Text[SMBC_WSD_HOST_SIZE];

    g_WsdSettings.Enabled = TRUE;
    g_WsdSettings.ProbeHost[0] = 0;
    g_WsdSettings.IntervalMs = SMBC_WSD_INTERVAL_MS;
    g_WsdSettings.WindowMs = SMBC_WSD_WINDOW_MS;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_DISCOVERY_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return;
    Size = sizeof(Value);
    if (RegQueryValueExW(Key, L"Enabled", NULL, NULL, (LPBYTE)&Value, &Size) == ERROR_SUCCESS && Size == sizeof(Value))
        g_WsdSettings.Enabled = Value != 0;
    Size = sizeof(Text);
    if (RegQueryValueExW(Key, L"ProbeHost", NULL, NULL, (LPBYTE)Text, &Size) == ERROR_SUCCESS && Size >= sizeof(WCHAR))
    {
        ULONG Chars = Size / sizeof(WCHAR);

        if (Chars >= ARRAYSIZE(g_WsdSettings.ProbeHost))
            Chars = ARRAYSIZE(g_WsdSettings.ProbeHost) - 1;
        memcpy(g_WsdSettings.ProbeHost, Text, Chars * sizeof(WCHAR));
        g_WsdSettings.ProbeHost[Chars] = 0;
    }
    Size = sizeof(Value);
    if (RegQueryValueExW(Key, L"IntervalSeconds", NULL, NULL, (LPBYTE)&Value, &Size) == ERROR_SUCCESS &&
        Size == sizeof(Value) && Value >= 5 && Value <= 86400)
        g_WsdSettings.IntervalMs = Value * 1000;
    Size = sizeof(Value);
    if (RegQueryValueExW(Key, L"WindowMs", NULL, NULL, (LPBYTE)&Value, &Size) == ERROR_SUCCESS &&
        Size == sizeof(Value) && Value >= 100 && Value <= 60000)
        g_WsdSettings.WindowMs = Value;
    RegCloseKey(Key);
}

/* one cycle now, to the configured targets: the thread and `smbc --probe` */
ULONG
SmbcDiscoveryProbe(VOID)
{
    SMBC_WSD_TARGET Targets[SMBC_WSD_TARGETS_MAX];
    size_t Count;
    int Found;

    if (g_WsdSettings.WindowMs == 0)
        SmbcWsdReadSettings();   /* `smbc --probe`: no thread has read them yet */
    Count = SmbcWsdTargets(Targets, SMBC_WSD_TARGETS_MAX);

    if (Count == 0)
    {
        SmbcLog("smbc: wsd: no interface to probe on\n");
        return 0;
    }
    Found = SmbcDiscoveryCycle(Targets, Count, g_WsdSettings.WindowMs, SmbcWsdFeed, NULL);
    if (Found < 0)
        SmbcLog("smbc: wsd: the Probe went to no target\n");
    else
        SmbcLog("smbc: wsd: %lu targets probed, %d devices\n", (ULONG)Count, Found);
    return Found > 0 ? (ULONG)Found : 0;
}

static DWORD WINAPI
SmbcWsdThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    for (;;)
    {
        SmbcDiscoveryProbe();
        if (WaitForSingleObject(g_WsdStop, g_WsdSettings.IntervalMs) != WAIT_TIMEOUT)
            break;
    }
    return 0;
}

/* the thread of the cycles: one at the start, then every interval (nothing when disabled) */
BOOL
SmbcDiscoveryStart(VOID)
{
    SmbcWsdReadSettings();
    g_WsdStop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_WsdStop == NULL)
        return FALSE;
    if (!g_WsdSettings.Enabled)
    {
        SmbcLog("smbc: wsd: discovery is disabled\n");
        return TRUE;
    }
    g_WsdThread = CreateThread(NULL, 0, SmbcWsdThread, NULL, 0, NULL);
    if (g_WsdThread == NULL)
        SmbcLog("smbc: wsd: no discovery thread, error %lu\n", GetLastError());
    return g_WsdThread != NULL;
}

VOID
SmbcDiscoveryStop(VOID)
{
    if (g_WsdThread != NULL)
    {
        SetEvent(g_WsdStop);
        if (WaitForSingleObject(g_WsdThread, SMBC_WSD_HTTP_MS + SMBC_WSD_WINDOW_MS + 1000) != WAIT_OBJECT_0)
            SmbcLog("smbc: wsd: the discovery thread did not stop\n");
        CloseHandle(g_WsdThread);
        g_WsdThread = NULL;
    }
    if (g_WsdStop != NULL)
    {
        CloseHandle(g_WsdStop);
        g_WsdStop = NULL;
    }
}
#endif /* !SMBC_DISCOVERY_HOST */
