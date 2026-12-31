/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WS-Discovery client: the Probe, the matches, the metadata exchange, the cache feed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * One probe cycle (discovery_core.h has the messages and the record): the Probe goes out on
 * UDP 3702 to 239.255.255.250 and [ff02::c] on every interface that is up, and to the
 * configured unicast ProbeHost (a network without multicast, a VM with user-mode networking);
 * ProbeMatches are collected for the window, and a device that does not say in them where it is
 * gets a Resolve the same way at once; then each match's XAddr gets the Get over HTTP
 * (host:5357) and the GetResponse's names go to the known-servers cache. Only somebody who wants
 * the list, or a name that nothing else knows, starts a cycle.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include "smbc.h"
#include "discovery_core.h"
#include "servers.h"

#define SMBC_WSD_PORT_WIRE      3702
#define SMBC_WSD_HOPS           1        /* the link only, as the protocol's multicast goes */
#define SMBC_WSD_WINDOW_MS      3000     /* the collection window: Windows delays its answer by up to 2500 ms */
#define SMBC_WSD_FRESH_MS       30000    /* who asks again within it gets what the last search found */
#define SMBC_WSD_DEVICES_MS     5000     /* all the devices together have it after the window */
#define SMBC_WSD_FIND_MS        4000     /* the whole search for one name */
#define SMBC_WSD_FIND_WINDOW_MS 1000     /* and its window: somebody waits, and Windows does not search for a name at all */
#define SMBC_WSD_SLICE_MS       100      /* a search that nobody wants any more ends within it */
#define SMBC_WSD_CONNECT_MS     3000
#define SMBC_WSD_HTTP_MS        4000
#define SMBC_WSD_NEXT_MS        1000     /* for the first try of an address, when the device may have another one */
#define SMBC_WSD_REPEATS        2        /* SOAP-over-UDP 1.1, appendix A: how often a multicast goes out again, */
#define SMBC_WSD_HOST_REPEATS   1        /* and what goes to one host, */
#define SMBC_WSD_REPEAT_MIN_MS  50       /* the first time after a while between these two, */
#define SMBC_WSD_REPEAT_MAX_MS  250
#define SMBC_WSD_REPEAT_TOP_MS  500      /* and then after twice as long, but no longer than this */
#define SMBC_WSD_TARGETS_MAX    32
#define SMBC_WSD_LINKS_MAX      64
#define SMBC_WSD_PACKET_SIZE    8192     /* a SOAP-over-UDP datagram is at most 64 KB; a ProbeMatches is far smaller */

/* where the Probe goes: the multicast groups per interface, and the unicast host */
typedef struct _SMBC_WSD_TARGET {
    struct sockaddr_storage Address;
    socklen_t Length;
    struct in_addr IfAddress4;   /* IP_MULTICAST_IF of an IPv4 multicast target */
    unsigned int IfIndex6;       /* IPV6_MULTICAST_IF and the scope of an IPv6 multicast target */
    BOOL Configured;             /* the unicast host */
} SMBC_WSD_TARGET;

/* an address of this computer, with the network that it reaches without a router */
typedef struct _SMBC_WSD_LINK {
    SOCKADDR_STORAGE Own;        /* sin6_scope_id is the interface of an IPv6 one */
    ULONG Prefix;
} SMBC_WSD_LINK;

typedef struct _SMBC_WSD_NETWORK {
    SMBC_WSD_TARGET Targets[SMBC_WSD_TARGETS_MAX];
    size_t Count;
    SMBC_WSD_LINK Links[SMBC_WSD_LINKS_MAX];
    size_t LinkCount;
} SMBC_WSD_NETWORK, *PSMBC_WSD_NETWORK;

C_ASSERT(SMBC_WSD_TARGETS_MAX <= FD_SETSIZE);

/* ---- the clock, the UUID, the sockets ----------------------------------------------------------- */

static LONG g_WsdStopped;   /* the service ends: a search that runs ends early */
static SMBC_DISCOVERY_REPORT g_WsdReport;   /* of the search that runs, or of the last one */
static BOOL g_WsdAsked4, g_WsdAsked6;       /* it asked every network over that protocol, and heard every answer */

static ULONGLONG
SmbcWsdNow(void)
{
    return GetTickCount64();
}

static BOOL
SmbcWsdWanted(ULONGLONG End)
{
    return !ReadAcquire(&g_WsdStopped) && !SmbcCallOver() && SmbcWsdNow() < End;
}

/* the time left until End, in pieces */
static ULONG
SmbcWsdSlice(ULONGLONG End)
{
    ULONGLONG Now = SmbcWsdNow();

    if (Now >= End)
        return 0;
    return End - Now < SMBC_WSD_SLICE_MS ? (ULONG)(End - Now) : SMBC_WSD_SLICE_MS;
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
    UUID Value;

    if (UuidCreate(&Value) != RPC_S_OK)
    {
        memset(Uuid, 0, 16);
        return;
    }
    memcpy(Uuid, &Value, 16);
}

static void
SmbcWsdClose(SOCKET Socket)
{
    if (Socket != INVALID_SOCKET)
        closesocket(Socket);
}

static void
SmbcWsdTimeout(struct timeval *Timeout, ULONG Ms)
{
    Timeout->tv_sec = (long)(Ms / 1000);
    Timeout->tv_usec = (long)((Ms % 1000) * 1000);
}

/* a TCP connection to Host:Port before End, INVALID_SOCKET when it failed */
static SOCKET
SmbcWsdConnect(const char *Host, unsigned short Port, ULONGLONG End)
{
    struct addrinfo Hints, *Res, *Ai;
    SOCKET Sock = INVALID_SOCKET;
    char PortText[8];
    int Error, Ready;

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
        {
            u_long NonBlocking = 1;

            ioctlsocket(Sock, FIONBIO, &NonBlocking);
        }
        if (connect(Sock, Ai->ai_addr, Ai->ai_addrlen) == 0)
            break;
        if (WSAGetLastError() != WSAEWOULDBLOCK)
        {
            SmbcWsdClose(Sock);
            Sock = INVALID_SOCKET;
            continue;
        }
        /* the connection in flight: wait for it to be writable, then read its result */
        do
        {
            FD_ZERO(&WriteFds);
            FD_SET(Sock, &WriteFds);
            SmbcWsdTimeout(&Timeout, SmbcWsdSlice(End));
            Ready = select((int)Sock + 1, NULL, &WriteFds, NULL, &Timeout);
        } while (Ready == 0 && SmbcWsdWanted(End));
        if (Ready <= 0)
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
        u_long Blocking = 0;

        ioctlsocket(Sock, FIONBIO, &Blocking);
    }
    return Sock;
}

/* the whole buffer out on a connected socket before the deadline; 0 on success */
static int
SmbcWsdSendAll(SOCKET Sock, const char *Buffer, size_t Length, ULONGLONG Deadline)
{
    while (Length != 0)
    {
        fd_set WriteFds;
        struct timeval Timeout;
        ULONGLONG Now = SmbcWsdNow();
        int Sent;

        if (Now >= Deadline)
            return -1;
        FD_ZERO(&WriteFds);
        FD_SET(Sock, &WriteFds);
        SmbcWsdTimeout(&Timeout, (ULONG)(Deadline - Now));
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
SmbcWsdGet(const char *XAddr, const char *Sender, const char *Endpoint, ULONGLONG End, PSMBC_WSD_DEVICE Device)
{
    char Host[SMBC_WSD_HOST_SIZE], Path[SMBC_WSD_HOST_SIZE], HostHeader[SMBC_WSD_HOST_SIZE + 8];
    char Envelope[SMBC_WSD_ENVELOPE_SIZE], Request[SMBC_WSD_ENVELOPE_SIZE + 256];
    char Reply[SMBC_WSD_HTTP_SIZE];
    char MessageId[SMBC_WSD_MESSAGE_ID_SIZE];
    unsigned char Uuid[16];
    unsigned short Port;
    SOCKET Sock;
    size_t Used = 0, BodyStart = 0, BodyLength = 0, Needed = 0;
    ULONGLONG Deadline;
    int Status = 0, Length, Result = -1;

    if (SmbcWsdSplitXAddr(XAddr, Host, sizeof(Host), &Port, Path, sizeof(Path)))
    {
        SmbcLog("smbc: wsd: not an http transport address: %s\n", XAddr);
        return -1;
    }
    /* the device says where it is, but it is asked at the address that its answer came from, and SmbcWsdReceive took
     * that only from a neighbour: no answer sends this service to itself or out of the network */
    SmbcWsdCopyText(Host, sizeof(Host), Sender);
    SmbcWsdUuid(Uuid);
    SmbcWsdMessageId(Uuid, MessageId);
    Length = SmbcWsdBuildGet(Envelope, sizeof(Envelope), MessageId, Endpoint);
    if (Length < 0)
        return -1;
    if (strchr(Host, ':') != NULL)
        Length = sprintf(HostHeader, "[%.*s]:%u", (int)strcspn(Host, "%"), Host, (unsigned)Port);
    else
        Length = sprintf(HostHeader, "%s:%u", Host, (unsigned)Port);
    if (Length < 0)
        return -1;
    Length = SmbcWsdBuildHttpPost(Request, sizeof(Request), HostHeader, Path, Envelope);
    if (Length < 0)
        return -1;
    Sock = SmbcWsdConnect(Host, Port, min(End, SmbcWsdNow() + SMBC_WSD_CONNECT_MS));
    if (Sock == INVALID_SOCKET)
    {
        SmbcLog("smbc: wsd: cannot connect to %s\n", HostHeader);
        return -1;
    }
    Deadline = min(End, SmbcWsdNow() + SMBC_WSD_HTTP_MS);
    if (SmbcWsdSendAll(Sock, Request, (size_t)Length, Deadline))
    {
        SmbcLog("smbc: wsd: %s did not take the Get\n", HostHeader);
        goto out;
    }
    /* the reply: the headers, then the body by its Content-Length, until the deadline or the close */
    while (Used < sizeof(Reply) - 1)
    {
        fd_set ReadFds;
        struct timeval Timeout;
        int Received, Ready;

        if (!SmbcWsdWanted(Deadline))
            break;
        FD_ZERO(&ReadFds);
        FD_SET(Sock, &ReadFds);
        SmbcWsdTimeout(&Timeout, SmbcWsdSlice(Deadline));
        Ready = select((int)Sock + 1, &ReadFds, NULL, NULL, &Timeout);
        if (Ready == 0)
            continue;
        if (Ready < 0)
            break;
        Received = (int)recv(Sock, Reply + Used, sizeof(Reply) - Used - 1, 0);
        if (Received < 0)
            break;
        Used += (size_t)Received;
        Reply[Used] = 0;
        Status = SmbcWsdParseHttpReply(Reply, Used, Received == 0, &BodyStart, &BodyLength, &Needed);
        if (Status != 0 || Received == 0)
            break;
    }
    if (Status != 200)
    {
        if (Status > 0)
            SmbcLog("smbc: wsd: %s answered %d to the Get\n", HostHeader, Status);
        else
            SmbcLog("smbc: wsd: %s gave no whole reply to the Get, %lu bytes\n", HostHeader, (ULONG)Used);
        goto out;
    }
    if (SmbcWsdParseGetResponse(Reply + BodyStart, BodyLength, MessageId, Device) != 0)
    {
        SmbcLog("smbc: wsd: %s gave a reply that names no computer, %lu bytes\n", HostHeader, (ULONG)BodyLength);
        goto out;
    }
    SmbcWsdLogNamespaces(Reply + BodyStart, BodyLength);
    /* the interface of a link-local address is for this computer alone, and the header went without it */
    if (strchr(Host, '%') != NULL)
        snprintf(Device->Address, sizeof(Device->Address), "[%s]:%u", Host, (unsigned)Port);
    else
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
        SmbcLog("%s", Line);
    }
}

/* A socket for each target: an answer comes back to the address and the port that the question left from. A card with two
 * IPv4 addresses is on two networks, and a device on the second one may know no way to the first. */
static void
SmbcWsdOpenTargets(const SMBC_WSD_TARGET *Targets, size_t Count, SOCKET *Sockets)
{
    int Hops = SMBC_WSD_HOPS;
    struct sockaddr_in Own;
    size_t i;

    for (i = 0; i < Count; i++)
    {
        const SMBC_WSD_TARGET *Target = &Targets[i];

        Sockets[i] = socket(Target->Address.ss_family, SOCK_DGRAM, IPPROTO_UDP);
        if (Sockets[i] == INVALID_SOCKET)
            continue;
        if (Target->Address.ss_family == AF_INET6)
        {
            setsockopt(Sockets[i], IPPROTO_IPV6, IPV6_MULTICAST_HOPS, (const char *)&Hops, sizeof(Hops));
            if (Target->IfIndex6 != 0)
                setsockopt(Sockets[i], IPPROTO_IPV6, IPV6_MULTICAST_IF, (const char *)&Target->IfIndex6,
                           sizeof(Target->IfIndex6));
            continue;
        }
        setsockopt(Sockets[i], IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&Hops, sizeof(Hops));
        if (Target->IfAddress4.s_addr == 0)
            continue;
        setsockopt(Sockets[i], IPPROTO_IP, IP_MULTICAST_IF, (const char *)&Target->IfAddress4,
                   sizeof(Target->IfAddress4));
        memset(&Own, 0, sizeof(Own));
        Own.sin_family = AF_INET;
        Own.sin_addr = Target->IfAddress4;
        if (bind(Sockets[i], (const struct sockaddr *)&Own, sizeof(Own)) != 0)
            SmbcLog("smbc: wsd: an address of this computer is not usable: %d\n", WSAGetLastError());
    }
}

/* a question that goes out more than once, because nobody says that it was lost */
typedef struct _SMBC_WSD_REPEAT {
    ULONG Round;                 /* how often it was sent again */
    ULONG DelayMs;
    ULONGLONG At;
} SMBC_WSD_REPEAT, *PSMBC_WSD_REPEAT;

static void
SmbcWsdRepeatStart(PSMBC_WSD_REPEAT Repeat, const unsigned char Random[16])
{
    Repeat->Round = 0;
    Repeat->DelayMs = SMBC_WSD_REPEAT_MIN_MS +
                      (Random[0] | Random[1] << 8) % (SMBC_WSD_REPEAT_MAX_MS - SMBC_WSD_REPEAT_MIN_MS + 1);
    Repeat->At = SmbcWsdNow() + Repeat->DelayMs;
}

static BOOL
SmbcWsdRepeatDue(PSMBC_WSD_REPEAT Repeat)
{
    if (Repeat->Round == SMBC_WSD_REPEATS || SmbcWsdNow() < Repeat->At)
        return FALSE;
    Repeat->Round++;
    Repeat->DelayMs = min(Repeat->DelayMs * 2, SMBC_WSD_REPEAT_TOP_MS);
    Repeat->At = SmbcWsdNow() + Repeat->DelayMs;
    return TRUE;
}

/* a Resolve for Endpoint, or a Probe without one, to the targets of the protocol, for the first time or in a later Round
 * with the same IDs. Errors has 0 for each target that it went out to in any round */
static void
SmbcWsdSendTargets(const SOCKET *Sockets, int Family, const SMBC_WSD_TARGET *Targets, size_t Count,
                   const char *MessageId, const char *Endpoint, ULONG Round, int *Errors)
{
    char Envelope[SMBC_WSD_ENVELOPE_SIZE], Own[SMBC_WSD_MESSAGE_ID_SIZE];
    int Length;
    size_t i;

    for (i = 0; i < Count; i++)
    {
        if (Targets[i].Address.ss_family != Family || Sockets[i] == INVALID_SOCKET ||
            (Targets[i].Configured && Round > SMBC_WSD_HOST_REPEATS))
            continue;
        SmbcWsdQuestionId(MessageId, (unsigned int)i, Own);
        Length = Endpoint != NULL ? SmbcWsdBuildResolve(Envelope, sizeof(Envelope), Own, Endpoint)
                                  : SmbcWsdBuildProbe(Envelope, sizeof(Envelope), Own);
        assert(Length > 0);
        if (sendto(Sockets[i], Envelope, Length, 0, (const struct sockaddr *)&Targets[i].Address, Targets[i].Length) > 0)
            Errors[i] = 0;
        else if (Errors[i] != 0)
            Errors[i] = WSAGetLastError();
    }
}

static int
SmbcWsdMatchFamily(const SMBC_WSD_MATCH *Match)
{
    return strchr(Match->Sender, ':') != NULL ? AF_INET6 : AF_INET;
}

/* a Resolve for every match that came without its address, over the protocol that it answered on, and the ones that went
 * out before once more when it is time. Repeats has one entry for each match */
static void
SmbcWsdAskAddresses(const SOCKET *Sockets, const SMBC_WSD_TARGET *Targets, size_t Count, PSMBC_WSD_PROBE Probe,
                    PSMBC_WSD_REPEAT Repeats)
{
    int Errors[SMBC_WSD_TARGETS_MAX] = { 0 };
    PSMBC_WSD_MATCH Match;
    unsigned char Uuid[16];
    size_t i;

    while ((Match = SmbcWsdProbeUnresolved(Probe)) != NULL)
    {
        SmbcWsdUuid(Uuid);
        SmbcWsdMessageId(Uuid, Match->ResolveId);
        SmbcWsdRepeatStart(&Repeats[Match - Probe->Matches], Uuid);
        SmbcWsdSendTargets(Sockets, SmbcWsdMatchFamily(Match), Targets, Count, Match->ResolveId, Match->Endpoint, 0, Errors);
    }
    for (i = 0; i < Probe->Count; i++)
    {
        Match = &Probe->Matches[i];
        if (Match->ResolveId[0] && !Match->XAddrs[0] && SmbcWsdRepeatDue(&Repeats[i]))
            SmbcWsdSendTargets(Sockets, SmbcWsdMatchFamily(Match), Targets, Count, Match->ResolveId, Match->Endpoint,
                               Repeats[i].Round, Errors);
    }
}

static BOOL
SmbcWsdSamePrefix(const void *First, const void *Second, ULONG Bits)
{
    const UCHAR *A = First, *B = Second;

    return memcmp(A, B, Bits / 8) == 0 && (Bits % 8 == 0 || (A[Bits / 8] ^ B[Bits / 8]) >> (8 - Bits % 8) == 0);
}

static BOOL
SmbcWsdNeighbour4(const struct sockaddr_in *From, const SMBC_WSD_NETWORK *Network)
{
    ULONG Address = ntohl(From->sin_addr.s_addr), Host;
    BOOL OnLink = FALSE;
    size_t i;

    /* 0.0.0.0/8, the loopback, and what is no single computer */
    if (Address >> 24 == 0 || Address >> 24 == 127 || Address >> 28 >= 14)
        return FALSE;
    for (i = 0; i < Network->Count; i++)
    {
        const struct sockaddr_in *Target = (const struct sockaddr_in *)&Network->Targets[i].Address;

        if (Network->Targets[i].Configured && Target->sin_family == AF_INET &&
            Target->sin_addr.s_addr == From->sin_addr.s_addr)
            OnLink = TRUE;
    }
    for (i = 0; i < Network->LinkCount; i++)
    {
        const struct sockaddr_in *Own = (const struct sockaddr_in *)&Network->Links[i].Own;
        ULONG Prefix = Network->Links[i].Prefix;

        if (Own->sin_family != AF_INET)
            continue;
        if (Own->sin_addr.s_addr == From->sin_addr.s_addr)
            return FALSE;
        if (Prefix == 0 || Prefix > 32 || !SmbcWsdSamePrefix(&Own->sin_addr, &From->sin_addr, Prefix))
            continue;
        /* the first and the last address of a network are no computers */
        Host = Prefix < 31 ? Address & (0xFFFFFFFF >> Prefix) : 1;
        if (Host == 0 || (Prefix < 31 && Host == 0xFFFFFFFF >> Prefix))
            return FALSE;
        OnLink = TRUE;
    }
    return OnLink;
}

static BOOL
SmbcWsdNeighbour6(const struct sockaddr_in6 *From, const SMBC_WSD_NETWORK *Network)
{
    BOOL Local = IN6_IS_ADDR_LINKLOCAL(&From->sin6_addr), OnLink = FALSE;
    size_t i;

    if (IN6_IS_ADDR_UNSPECIFIED(&From->sin6_addr) || IN6_IS_ADDR_LOOPBACK(&From->sin6_addr) ||
        IN6_IS_ADDR_MULTICAST(&From->sin6_addr) || IN6_IS_ADDR_V4MAPPED(&From->sin6_addr))
        return FALSE;
    for (i = 0; i < Network->Count; i++)
    {
        const struct sockaddr_in6 *Target = (const struct sockaddr_in6 *)&Network->Targets[i].Address;

        if (Network->Targets[i].Configured && Target->sin6_family == AF_INET6 &&
            SmbcWsdSamePrefix(&Target->sin6_addr, &From->sin6_addr, 128))
            OnLink = TRUE;
    }
    for (i = 0; i < Network->LinkCount; i++)
    {
        const struct sockaddr_in6 *Own = (const struct sockaddr_in6 *)&Network->Links[i].Own;
        ULONG Prefix = Network->Links[i].Prefix;

        /* a link-local address is one on its interface alone */
        if (Own->sin6_family != AF_INET6 || (Local && Own->sin6_scope_id != From->sin6_scope_id))
            continue;
        if (SmbcWsdSamePrefix(&Own->sin6_addr, &From->sin6_addr, 128))
            return FALSE;
        if (Local || (Prefix != 0 && Prefix <= 128 && SmbcWsdSamePrefix(&Own->sin6_addr, &From->sin6_addr, Prefix)))
            OnLink = TRUE;
    }
    return OnLink;
}

/* the sender of a datagram can be made up: only another computer on the link of an interface, or the
 * configured host, is asked anything */
static BOOL
SmbcWsdNeighbour(const SOCKADDR_STORAGE *From, const SMBC_WSD_NETWORK *Network)
{
    if (From->ss_family == AF_INET)
        return SmbcWsdNeighbour4((const struct sockaddr_in *)From, Network);
    return From->ss_family == AF_INET6 && SmbcWsdNeighbour6((const struct sockaddr_in6 *)From, Network);
}

/* one datagram read from a ready socket into the probe */
static void
SmbcWsdReceive(SOCKET Sock, const SMBC_WSD_NETWORK *Network, PSMBC_WSD_PROBE Probe, char *Packet, size_t PacketSize)
{
    SOCKADDR_STORAGE From;
    int FromLength = sizeof(From);
    int Length = (int)recvfrom(Sock, Packet, PacketSize, 0, (struct sockaddr *)&From, &FromLength);
    char Sender[SMBC_WSD_SENDER_SIZE];
    int Fed;

    if (Length <= 0)
        return;
    if (getnameinfo((struct sockaddr *)&From, FromLength, Sender, sizeof(Sender), NULL, 0, NI_NUMERICHOST) != 0)
        strcpy(Sender, "?");
    if (Sender[0] == '?' || !SmbcWsdNeighbour(&From, Network))
    {
        SmbcLog("smbc: wsd: an answer from outside of the network was ignored: %s\n", Sender);
        g_WsdReport.Refused++;
        return;
    }
    Fed = SmbcWsdProbeFeed(Probe, Sender, Packet, (size_t)Length);
    if (Fed == 0)
        Fed = SmbcWsdResolveFeed(Probe, Sender, Packet, (size_t)Length);
    if (Fed < 0)
    {
        SmbcLog("smbc: wsd: a malformed answer was ignored: %s\n", Sender);
        g_WsdReport.Refused++;
    }
    else if (Fed > 0)
    {
        SmbcLog("smbc: wsd: an answer from %s\n", Sender);
        SmbcWsdLogNamespaces(Packet, (size_t)Length);
        g_WsdReport.Answers++;
    }
}

/* the devices that answered and whose names could not be read are there all the same: the servers that are known at their
 * addresses */
static void
SmbcWsdAnswered(const SMBC_WSD_PROBE *Probe)
{
    WCHAR Address[SMBC_WSD_SENDER_SIZE];
    size_t i;

    for (i = 0; i < Probe->Count; i++)
        if (!SmbcWsdProbeNamed(Probe, &Probe->Matches[i]) &&
            MultiByteToWideChar(CP_UTF8, 0, Probe->Matches[i].Sender, -1, Address, ARRAYSIZE(Address)) > 0)
            SmbcServersAnswered(Address);
}

/* the targets that the Probe never went out to, and whether each protocol asked all of its own */
static ULONG
SmbcWsdUnsent(const SMBC_WSD_TARGET *Targets, size_t Count, const int *Errors)
{
    ULONG Unsent = 0;
    size_t i;

    for (i = 0; i < Count; i++)
    {
        BOOL Six = Targets[i].Address.ss_family == AF_INET6;

        if (Six)
            g_WsdAsked6 = TRUE;
        else
            g_WsdAsked4 = TRUE;
        if (Errors[i] == 0)
            continue;
        SmbcLog("smbc: wsd: question %lu did not go out over %s: %d\n", (ULONG)i, Six ? "IPv6" : "IPv4", Errors[i]);
        Unsent++;
    }
    for (i = 0; i < Count; i++)
    {
        if (Errors[i] != 0 && Targets[i].Address.ss_family == AF_INET6)
            g_WsdAsked6 = FALSE;
        else if (Errors[i] != 0)
            g_WsdAsked4 = FALSE;
    }
    return Unsent;
}

/* a device whose names were read; TRUE when no other one is wanted */
typedef BOOL (*SMBC_WSD_FOUND)(const SMBC_WSD_DEVICE *Device, void *Context);

/* asks the matches that were not asked yet, a device at one address after the other until its names are read; TRUE when
 * Found has what it wants */
static BOOL
SmbcWsdResolve(PSMBC_WSD_PROBE Probe, ULONGLONG End, SMBC_WSD_FOUND Found, void *Context, int *FoundCount)
{
    PSMBC_WSD_MATCH Match;
    SMBC_WSD_DEVICE Device;
    ULONGLONG Until;

    while (SmbcWsdWanted(End) && SmbcWsdProbeNext(Probe, &Match))
    {
        assert(Match->Asked && !Match->Named);
        Until = End;
        if (!Match->Later && (Probe->State == SMBC_WSD_PROBING || SmbcWsdProbeElsewhere(Probe, Match)))
            Until = min(End, SmbcWsdNow() + SMBC_WSD_NEXT_MS);
        if (SmbcWsdGet(Match->XAddrs, Match->Sender, Match->Endpoint, Until, &Device) != 0)
        {
            if (Until < End && SmbcWsdNow() >= Until)
            {
                Match->Later = 1;
                Match->Asked = 0;
            }
            continue;
        }
        Match->Named = 1;
        ++*FoundCount;
        if (Found(&Device, Context))
            return TRUE;
    }
    return FALSE;
}

/* the Probe to every target, ProbeMatches collected for the window, then the Get of each match, and all of it before
 * End. The devices whose names were read are handed to Found, at once if Early, and the cycle is over when Found has
 * what it wants. Returns the devices, -1 when no target could be probed */
static int
SmbcDiscoveryCycle(const SMBC_WSD_NETWORK *Network, ULONG WindowMs, ULONGLONG End, BOOL Early, SMBC_WSD_FOUND Found,
                   void *Context)
{
    const SMBC_WSD_TARGET *Targets = Network->Targets;
    size_t Count = Network->Count;
    SMBC_WSD_PROBE Probe;
    char Packet[SMBC_WSD_PACKET_SIZE];
    char MessageId[SMBC_WSD_MESSAGE_ID_SIZE];
    unsigned char Uuid[16];
    ULONGLONG WindowEnd, Asked;
    SMBC_WSD_REPEAT Repeat, Repeats[SMBC_WSD_MATCHES_MAX] = { { 0 } };
    SOCKET Sockets[SMBC_WSD_TARGETS_MAX];
    int Errors[SMBC_WSD_TARGETS_MAX];
    int FoundCount = 0;
    BOOL Over = FALSE, Deaf = FALSE;
    size_t i;

    memset(&g_WsdReport, 0, sizeof(g_WsdReport));
    g_WsdAsked4 = g_WsdAsked6 = FALSE;
    if (Count == 0)
        return 0;
    SmbcWsdUuid(Uuid);
    SmbcWsdMessageId(Uuid, MessageId);
    SmbcWsdProbeStart(&Probe, MessageId);
    assert(Count <= SMBC_WSD_TARGETS_MAX);
    Probe.Questions = (unsigned int)Count;
    SmbcWsdOpenTargets(Targets, Count, Sockets);
    memset(Errors, 0xff, sizeof(Errors));
    SmbcWsdSendTargets(Sockets, AF_INET, Targets, Count, MessageId, NULL, 0, Errors);
    SmbcWsdSendTargets(Sockets, AF_INET6, Targets, Count, MessageId, NULL, 0, Errors);
    SmbcWsdRepeatStart(&Repeat, Uuid);
    /* the window */
    WindowEnd = min(End, SmbcWsdNow() + WindowMs);
    while (!Over && SmbcWsdWanted(WindowEnd))
    {
        fd_set ReadFds;
        struct timeval Timeout;
        int N = 0, Ready;

        if (SmbcWsdRepeatDue(&Repeat))
        {
            SmbcWsdSendTargets(Sockets, AF_INET, Targets, Count, MessageId, NULL, Repeat.Round, Errors);
            SmbcWsdSendTargets(Sockets, AF_INET6, Targets, Count, MessageId, NULL, Repeat.Round, Errors);
        }
        SmbcWsdAskAddresses(Sockets, Targets, Count, &Probe, Repeats);
        FD_ZERO(&ReadFds);
        for (i = 0; i < Count; i++)
        {
            if (Sockets[i] == INVALID_SOCKET)
                continue;
            FD_SET(Sockets[i], &ReadFds);
            N = max(N, (int)Sockets[i] + 1);
        }
        SmbcWsdTimeout(&Timeout, SmbcWsdSlice(WindowEnd));
        Ready = select(N, &ReadFds, NULL, NULL, &Timeout);
        if (Ready == 0)
            continue;
        if (Ready < 0)
        {
            Deaf = TRUE;
            break;
        }
        for (i = 0; i < Count; i++)
        {
            if (Sockets[i] == INVALID_SOCKET || !FD_ISSET(Sockets[i], &ReadFds))
                continue;
            SmbcWsdReceive(Sockets[i], Network, &Probe, Packet, sizeof(Packet));
            SmbcWsdAskAddresses(Sockets, Targets, Count, &Probe, Repeats);
        }
        if (Early)
        {
            /* what a device took to be asked is no time for the answers of the others */
            Asked = SmbcWsdNow();
            Over = SmbcWsdResolve(&Probe, End, Found, Context, &FoundCount);
            WindowEnd = min(End, WindowEnd + (SmbcWsdNow() - Asked));
        }
    }
    for (i = 0; i < Count; i++)
        SmbcWsdClose(Sockets[i]);
    SmbcWsdProbeEnd(&Probe);
    if (!Over)
        SmbcWsdResolve(&Probe, End, Found, Context, &FoundCount);
    g_WsdReport.Unsent = SmbcWsdUnsent(Targets, Count, Errors);
    g_WsdReport.Questions = (ULONG)Count - g_WsdReport.Unsent;
    if (g_WsdReport.Questions == 0)
        return -1;
    if (Deaf || Probe.Full)
        g_WsdAsked4 = g_WsdAsked6 = FALSE;
    SmbcWsdAnswered(&Probe);
    g_WsdReport.Devices = (ULONG)FoundCount;
    g_WsdReport.Nameless = SmbcWsdProbeNameless(&Probe);
    return FoundCount;
}

/* ---- the service side: the interfaces, the configuration, the thread, the cache -------------------- */

/* the configuration of a search, as SmbcWsdReadSettings reads it */
typedef struct _SMBC_DISCOVERY_SETTINGS {
    BOOL Enabled;
    WCHAR ProbeHost[SMBC_WSD_HOST_SIZE];   /* "host[:port]", empty when none */
    ULONG WindowMs;
} SMBC_DISCOVERY_SETTINGS;

/* what a search is for: the server Name, or every one when that is NULL */
typedef struct _SMBC_WSD_SEARCH {
    PCWSTR Name;
    BOOL Found;
} SMBC_WSD_SEARCH, *PSMBC_WSD_SEARCH;

static SMBC_DISCOVERY_SETTINGS g_WsdSettings;
static SRWLOCK g_WsdLock = SRWLOCK_INIT;   /* one search at a time, with its settings and its time */
static BOOL g_WsdSearched;
static ULONGLONG g_WsdLast;
static WCHAR g_WsdFound[SMBC_WSD_NAME_SIZE];   /* the name that a search for it found last, and when */
static ULONGLONG g_WsdFoundLast;
static BOOL g_WsdMissed;                       /* a search for one name found nothing, and when */
static ULONGLONG g_WsdMissedLast;

/* UTF-8 (libsmb2's and the wire's text) into a terminated UTF-16 buffer */
static BOOL
SmbcWsdUtf8ToWide(const char *Text, PWSTR Out, ULONG Chars)
{
    int Length = MultiByteToWideChar(CP_UTF8, 0, Text, -1, Out, Chars);

    return Length > 0 && Length <= (int)Chars;
}

/* the name a UNC can name the device by: pub:Computer's name, or the friendly name when it
 * reads like a computer name (a description, with spaces, does not). A name with a dot belongs to DNS. */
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

        if ((unsigned char)Ch <= ' ' || strchr("\\/:*?\"<>|.", Ch) != NULL)
            return FALSE;
    }
    return SmbcWsdUtf8ToWide(Source, Name, Chars);
}

/* the GetResponse of one device: its name and the address that answered go to the cache. TRUE when it is the server that
 * the search is for */
static BOOL
SmbcWsdFeed(const SMBC_WSD_DEVICE *Device, void *Context)
{
    char Host[SMBC_WSD_HOST_SIZE], Path[SMBC_WSD_HOST_SIZE], XAddr[SMBC_WSD_HOST_SIZE + 16];
    WCHAR Name[SMBC_WSD_NAME_SIZE], Address[SMBC_WSD_HOST_SIZE];
    unsigned short Port;
    PSMBC_WSD_SEARCH Search = Context;
    PWSTR Where = NULL;

    if (!SmbcWsdServerName(Device, Name, ARRAYSIZE(Name)))
    {
        SmbcLog("smbc: wsd: a device without a computer name (friendly %s)\n", Device->FriendlyName);
        return FALSE;
    }
    /* a link-local address says nothing without its interface */
    snprintf(XAddr, sizeof(XAddr), "http://%s", Device->Address);
    if (SmbcWsdSplitXAddr(XAddr, Host, sizeof(Host), &Port, Path, sizeof(Path)) == 0 &&
        (_strnicmp(Host, "fe80:", 5) != 0 || strchr(Host, '%') != NULL) &&
        SmbcWsdUtf8ToWide(Host, Address, ARRAYSIZE(Address)))
        Where = Address;
    if (!SmbcServersRemember(Name, Where, L"wsd", NULL))
    {
        SmbcLog("smbc: wsd: %S could not be written to the known servers\n", Name);
        return FALSE;
    }
    if (Search->Name != NULL && Where != NULL && _wcsicmp(Name, Search->Name) == 0)
        Search->Found = TRUE;
    return Search->Found;
}

/* the Probe's targets: the multicast group on every interface that is up, from each of its IPv4
 * addresses, then the configured unicast host; and the addresses of those interfaces */
static VOID
SmbcWsdNetwork(PSMBC_WSD_NETWORK Network)
{
    SMBC_WSD_TARGET *Targets = Network->Targets;
    const size_t Max = ARRAYSIZE(Network->Targets);
    ULONG Size = 16384;
    PIP_ADAPTER_ADDRESSES List, Adapter;
    DWORD Error;
    size_t Count = 0;

    Network->Count = Network->LinkCount = 0;
    for (;;)
    {
        List = malloc(Size);
        if (List == NULL)
            return;
        Error = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                     GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME, NULL, List, &Size);
        if (Error != ERROR_BUFFER_OVERFLOW)
            break;
        free(List);
    }
    if (Error != ERROR_SUCCESS)
    {
        free(List);
        return;
    }
    for (Adapter = List; Adapter != NULL; Adapter = Adapter->Next)
    {
        PIP_ADAPTER_UNICAST_ADDRESS Unicast;
        BOOL Have6 = FALSE;

        if (Adapter->OperStatus != IfOperStatusUp || Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        for (Unicast = Adapter->FirstUnicastAddress; Unicast != NULL; Unicast = Unicast->Next)
        {
            const SOCKADDR *Address = Unicast->Address.lpSockaddr;

            if (Address == NULL)
                continue;
            if (Network->LinkCount < ARRAYSIZE(Network->Links) &&
                (Address->sa_family == AF_INET || Address->sa_family == AF_INET6))
            {
                SMBC_WSD_LINK *Link = &Network->Links[Network->LinkCount++];

                memset(Link, 0, sizeof(*Link));
                Link->Prefix = Unicast->OnLinkPrefixLength;
                if (Address->sa_family == AF_INET)
                    memcpy(&Link->Own, Address, sizeof(struct sockaddr_in));
                else
                    memcpy(&Link->Own, Address, sizeof(struct sockaddr_in6));
                if (Address->sa_family == AF_INET6)
                    ((struct sockaddr_in6 *)&Link->Own)->sin6_scope_id = Adapter->Ipv6IfIndex;
            }
            if (Count + 2 >= Max)
                continue;
            if (Address->sa_family == AF_INET)
            {
                struct sockaddr_in *In = (struct sockaddr_in *)&Targets[Count].Address;

                memset(&Targets[Count], 0, sizeof(Targets[Count]));
                In->sin_family = AF_INET;
                In->sin_port = htons(SMBC_WSD_PORT_WIRE);
                In->sin_addr.s_addr = htonl(0xEFFFFFFA);   /* 239.255.255.250 */
                Targets[Count].IfAddress4 = ((const struct sockaddr_in *)Address)->sin_addr;
                Targets[Count].Length = sizeof(struct sockaddr_in);
                Count++;
            }
            else if (Address->sa_family == AF_INET6 && !Have6 && Adapter->Ipv6IfIndex)
            {
                struct sockaddr_in6 *In6 = (struct sockaddr_in6 *)&Targets[Count].Address;

                memset(&Targets[Count], 0, sizeof(Targets[Count]));
                In6->sin6_family = AF_INET6;
                In6->sin6_port = htons(SMBC_WSD_PORT_WIRE);
                In6->sin6_addr.s6_addr[0] = 0xFF;
                In6->sin6_addr.s6_addr[1] = 0x02;
                In6->sin6_addr.s6_addr[15] = 0x0C;   /* ff02::c */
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
                Targets[Count].Configured = TRUE;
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
    Network->Count = Count;
}

/* the configuration: HKLM\SOFTWARE\LiberNT\SmbClient\Discovery (Enabled, ProbeHost,
 * WindowMs); the defaults when the key is absent */
static void
SmbcWsdReadSettings(VOID)
{
    HKEY Key;
    DWORD Size, Value;
    WCHAR Text[SMBC_WSD_HOST_SIZE];

    g_WsdSettings.Enabled = TRUE;
    g_WsdSettings.ProbeHost[0] = 0;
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
    if (RegQueryValueExW(Key, L"WindowMs", NULL, NULL, (LPBYTE)&Value, &Size) == ERROR_SUCCESS &&
        Size == sizeof(Value) && Value >= 100 && Value <= 60000)
        g_WsdSettings.WindowMs = Value;
    RegCloseKey(Key);
}

/* one cycle now, to the configured targets: for the whole list, or for the server Name alone */
static ULONG
SmbcDiscoveryRun(PCWSTR Name)
{
    SMBC_WSD_NETWORK Network;
    ULONG WindowMs = Name != NULL ? min(g_WsdSettings.WindowMs, SMBC_WSD_FIND_WINDOW_MS) : g_WsdSettings.WindowMs;
    ULONGLONG End = SmbcWsdNow() + (Name != NULL ? SMBC_WSD_FIND_MS : WindowMs + SMBC_WSD_DEVICES_MS);
    SMBC_WSD_SEARCH Search = { Name, FALSE };
    int Found;

    if (Name == NULL)
        SmbcServersSearchBegin();
    SmbcWsdNetwork(&Network);
    if (Network.Count == 0)
    {
        SmbcLog("smbc: wsd: no interface to probe on\n");
        return 0;
    }
    Found = SmbcDiscoveryCycle(&Network, WindowMs, End, Name != NULL, SmbcWsdFeed, &Search);
    if (Found < 0)
    {
        SmbcLog("smbc: wsd: the Probe went to no target\n");
        return 0;
    }
    if (Search.Found)
    {
        assert(Name != NULL);
        assert(wcslen(Name) < ARRAYSIZE(g_WsdFound));
        wcscpy(g_WsdFound, Name);
        g_WsdFoundLast = SmbcWsdNow();
    }
    else if (ReadAcquire(&g_WsdStopped) || SmbcCallOver())
    {
        SmbcLog("smbc: wsd: nobody waits for the search any more\n");
    }
    else if (Name != NULL)
    {
        g_WsdMissed = TRUE;
        g_WsdMissedLast = SmbcWsdNow();
    }
    else
    {
        SmbcServersSearchEnd(g_WsdAsked4, g_WsdAsked6);
        g_WsdSearched = TRUE;
        g_WsdLast = SmbcWsdNow();
    }
    SmbcLog("smbc: wsd: %lu targets probed, %d devices\n", (ULONG)Network.Count, Found);
    return (ULONG)Found;
}

VOID
SmbcDiscoveryProbe(PSMBC_DISCOVERY_REPORT Report)
{
    SmbcWsdReadSettings();
    memset(&g_WsdReport, 0, sizeof(g_WsdReport));
    SmbcDiscoveryRun(NULL);
    *Report = g_WsdReport;
}

/* the caller holds g_WsdLock */
static BOOL
SmbcDiscoveryDue(VOID)
{
    SmbcWsdReadSettings();
    return !ReadAcquire(&g_WsdStopped) && !SmbcCallOver() && g_WsdSettings.Enabled &&
           (!g_WsdSearched || SmbcWsdNow() - g_WsdLast >= SMBC_WSD_FRESH_MS);
}

/* the known servers are up to date after this: whoever asks while a search runs waits for that one */
VOID
SmbcDiscoverySearch(VOID)
{
    AcquireSRWLockExclusive(&g_WsdLock);
    if (SmbcDiscoveryDue())
        SmbcDiscoveryRun(NULL);
    ReleaseSRWLockExclusive(&g_WsdLock);
}

VOID
SmbcDiscoveryFind(PCWSTR Name)
{
    /* no device is known by such a name, see SmbcWsdServerName */
    if (wcschr(Name, L'.') != NULL || wcschr(Name, L':') != NULL || wcslen(Name) > 63)
        return;
    AcquireSRWLockExclusive(&g_WsdLock);
    if (SmbcDiscoveryDue() && (!g_WsdMissed || SmbcWsdNow() - g_WsdMissedLast >= SMBC_WSD_FRESH_MS) &&
        (_wcsicmp(Name, g_WsdFound) != 0 || SmbcWsdNow() - g_WsdFoundLast >= SMBC_WSD_FRESH_MS))
        SmbcDiscoveryRun(Name);
    ReleaseSRWLockExclusive(&g_WsdLock);
}

VOID
SmbcDiscoveryStop(VOID)
{
    InterlockedExchange(&g_WsdStopped, TRUE);
}
