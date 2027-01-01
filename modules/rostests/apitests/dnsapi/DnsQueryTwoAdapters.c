/*
 * PROJECT:     LiberNT DNS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DNS resolution across two independently answering adapters
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#define _CRT_NO_POSIX_ERROR_CODES
#define ADNS_JGAA_WIN32

#include <apitest.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>
#include <stdio.h>

#define FIXTURE_SERVER_COUNT 2
#define FIXTURE_EVENT_LIMIT 32
#define FIXTURE_RESPONSE_LIMIT 8
#define FIXTURE_SCRIPT_LIMIT 8
#define FIXTURE_QUERY_LIMIT 512
#define FIXTURE_NO_SERVER 0xffffffffUL
#define FIXTURE_FIRST_SCOPE 11
#define FIXTURE_RCODE_NOERROR 0
#define FIXTURE_RCODE_SERVFAIL 2
#define FIXTURE_RCODE_NXDOMAIN 3

typedef enum _FIXTURE_EVENT_TYPE
{
    FixtureEventSend,
    FixtureEventWait,
    FixtureEventReceive
} FIXTURE_EVENT_TYPE;

typedef struct _FIXTURE_EVENT
{
    FIXTURE_EVENT_TYPE Type;
    ULONG Server;
    ULONG Value;
    DWORD Time;
} FIXTURE_EVENT;

typedef struct _FIXTURE_RESPONSE_SCRIPT
{
    ULONG Server;
    ULONG SendNumber;
    ULONG Delay;
    ULONG Rcode;
    BOOL Armed;
} FIXTURE_RESPONSE_SCRIPT;

typedef struct _FIXTURE_PENDING_RESPONSE
{
    ULONG Server;
    DWORD Due;
    ULONG Rcode;
    BOOL Used;
} FIXTURE_PENDING_RESPONSE;

static FIXTURE_EVENT FixtureEvents[FIXTURE_EVENT_LIMIT];
static ULONG FixtureEventCount;
static BOOL FixtureEventOverflow;
static FIXTURE_RESPONSE_SCRIPT FixtureScripts[FIXTURE_SCRIPT_LIMIT];
static ULONG FixtureScriptCount;
static FIXTURE_PENDING_RESPONSE FixturePending[FIXTURE_RESPONSE_LIMIT];
static ULONG FixturePendingCount;
static ULONG FixtureSendCounts[FIXTURE_SERVER_COUNT];
static DWORD FixtureNow;
static UCHAR FixtureQuery[FIXTURE_QUERY_LIMIT];
static INT FixtureQueryLength;
static BOOL FixtureLinkLocal;

static
VOID
FixtureRecordEvent(FIXTURE_EVENT_TYPE Type, ULONG Server, ULONG Value)
{
    if (FixtureEventCount >= FIXTURE_EVENT_LIMIT)
    {
        FixtureEventOverflow = TRUE;
        return;
    }
    FixtureEvents[FixtureEventCount].Type = Type;
    FixtureEvents[FixtureEventCount].Server = Server;
    FixtureEvents[FixtureEventCount].Value = Value;
    FixtureEvents[FixtureEventCount].Time = FixtureNow;
    FixtureEventCount++;
}

static
ULONG
FixtureServerAddress(ULONG Server)
{
    return htonl(0xC0000200 + Server + 1);
}

static
VOID
FixtureLinkLocalAddress(PSOCKADDR_IN6 Address, ULONG Server)
{
    memset(Address, 0, sizeof(*Address));
    Address->sin6_family = AF_INET6;
    Address->sin6_port = htons(53);
    Address->sin6_addr.s6_addr[0] = 0xfe;
    Address->sin6_addr.s6_addr[1] = 0x80;
    Address->sin6_addr.s6_addr[15] = 1;
    Address->sin6_scope_id = FIXTURE_FIRST_SCOPE + Server;
}

static
LONG
FixtureServerFromAddress(const struct sockaddr FAR *Address)
{
    const struct sockaddr_in *IPv4 = (const struct sockaddr_in *)Address;
    ULONG i;

    if (FixtureLinkLocal)
    {
        for (i = 0; Address && i < FIXTURE_SERVER_COUNT; i++)
        {
            SOCKADDR_IN6 IPv6;

            FixtureLinkLocalAddress(&IPv6, i);
            if (!memcmp(Address, &IPv6, sizeof(IPv6)))
                return (LONG)i;
        }
        return -1;
    }
    if (!Address || Address->sa_family != AF_INET || IPv4->sin_port != htons(53))
        return -1;
    for (i = 0; i < FIXTURE_SERVER_COUNT; i++)
    {
        if (IPv4->sin_addr.s_addr == FixtureServerAddress(i))
            return (LONG)i;
    }
    return -1;
}

static
DWORD
FixtureGetTickCount(VOID)
{
    return FixtureNow;
}

static
ULONGLONG
FixtureGetTickCount64(VOID)
{
    return FixtureNow;
}

static
SOCKET WSAAPI
FixtureSocket(int af, int type, int protocol)
{
    if (type != SOCK_DGRAM || protocol != IPPROTO_UDP)
        return INVALID_SOCKET;
    if (af == AF_INET)
        return (SOCKET)1;
    if (af == AF_INET6)
        return (SOCKET)2;
    return INVALID_SOCKET;
}

static
int WSAAPI
FixtureCloseSocket(SOCKET s)
{
    return 0;
}

static
int WSAAPI
FixtureSetSockOpt(SOCKET s, int level, int optname, const char FAR *optval, int optlen)
{
    return 0;
}

static
int WSAAPI
FixtureConnect(SOCKET s, const struct sockaddr FAR *name, int namelen)
{
    return -1;
}

static
int WSAAPI
FixtureSend(SOCKET s, const char FAR *buf, int len, int flags)
{
    return -1;
}

static
int WSAAPI
FixtureRecv(SOCKET s, char FAR *buf, int len, int flags)
{
    return -1;
}

static
int WSAAPI
FixtureSendTo(SOCKET s, const char FAR *buf, int len, int flags, const struct sockaddr FAR *to, int tolen)
{
    LONG Server = FixtureServerFromAddress(to);
    ULONG i;

    if (Server < 0 || len <= 0 || len > FIXTURE_QUERY_LIMIT)
        return -1;

    FixtureRecordEvent(FixtureEventSend, (ULONG)Server, 0);
    FixtureSendCounts[Server]++;
    memcpy(FixtureQuery, buf, len);
    FixtureQueryLength = len;

    for (i = 0; i < FixtureScriptCount; i++)
    {
        FIXTURE_RESPONSE_SCRIPT *Script = &FixtureScripts[i];

        if (!Script->Armed || Script->Server != (ULONG)Server || Script->SendNumber != FixtureSendCounts[Server])
            continue;
        if (FixturePendingCount < FIXTURE_RESPONSE_LIMIT)
        {
            FixturePending[FixturePendingCount].Server = (ULONG)Server;
            FixturePending[FixturePendingCount].Due = FixtureNow + Script->Delay;
            FixturePending[FixturePendingCount].Rcode = Script->Rcode;
            FixturePending[FixturePendingCount].Used = FALSE;
            FixturePendingCount++;
        }
        Script->Armed = FALSE;
        break;
    }
    return len;
}

static
int WSAAPI
FixtureSelect(int nfds, fd_set FAR *readfds, fd_set FAR *writefds, fd_set FAR *exceptfds,
              const struct timeval FAR *timeout)
{
    DWORD Timeout = timeout ? timeout->tv_sec * 1000 + timeout->tv_usec / 1000 : 0;
    DWORD Due = 0;
    BOOL HaveDue = FALSE;
    ULONG i;

    FixtureRecordEvent(FixtureEventWait, FIXTURE_NO_SERVER, Timeout);
    for (i = 0; i < FixturePendingCount; i++)
    {
        if (!FixturePending[i].Used && (!HaveDue || FixturePending[i].Due < Due))
        {
            Due = FixturePending[i].Due;
            HaveDue = TRUE;
        }
    }

    if (HaveDue && Due - FixtureNow <= Timeout)
    {
        FixtureNow = Due;
        if (readfds)
        {
            FD_ZERO(readfds);
            FD_SET((SOCKET)(FixtureLinkLocal ? 2 : 1), readfds);
        }
        return 1;
    }

    FixtureNow += Timeout;
    return 0;
}

static
INT
FixtureBuildResponse(ULONG Rcode, PUCHAR Buffer, INT Capacity)
{
    static const UCHAR Answer[] =
    {
        0xc0, 0x0c, 0x00, 0x01, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x3c, 0x00, 0x04,
        198, 18, 0, 7
    };
    INT Length = FixtureQueryLength + (Rcode ? 0 : (INT)sizeof(Answer));

    if (!FixtureQueryLength || Length > Capacity)
        return -1;
    memcpy(Buffer, FixtureQuery, FixtureQueryLength);
    Buffer[2] = 0x81;
    Buffer[3] = (UCHAR)(0x80 | Rcode);
    Buffer[6] = 0;
    Buffer[7] = Rcode ? 0 : 1;
    if (!Rcode)
        memcpy(Buffer + FixtureQueryLength, Answer, sizeof(Answer));
    return Length;
}

static
int WSAAPI
FixtureRecvFrom(SOCKET s, char FAR *buf, int len, int flags, struct sockaddr FAR *from, int FAR *fromlen)
{
    ULONG i, Best = FIXTURE_RESPONSE_LIMIT;
    DWORD Due = 0;
    INT Length;
    struct sockaddr_in *IPv4 = (struct sockaddr_in *)from;
    FIXTURE_PENDING_RESPONSE *Response;

    for (i = 0; i < FixturePendingCount; i++)
    {
        if (!FixturePending[i].Used && FixturePending[i].Due <= FixtureNow &&
            (Best == FIXTURE_RESPONSE_LIMIT || FixturePending[i].Due < Due))
        {
            Best = i;
            Due = FixturePending[i].Due;
        }
    }
    if (Best == FIXTURE_RESPONSE_LIMIT)
        return -1;

    Response = &FixturePending[Best];
    Response->Used = TRUE;
    if (FixtureLinkLocal && from && fromlen && *fromlen >= (int)sizeof(SOCKADDR_IN6))
    {
        FixtureLinkLocalAddress((PSOCKADDR_IN6)from, Response->Server);
        *fromlen = sizeof(SOCKADDR_IN6);
    }
    else if (from && fromlen && *fromlen >= (int)sizeof(*IPv4))
    {
        memset(IPv4, 0, sizeof(*IPv4));
        IPv4->sin_family = AF_INET;
        IPv4->sin_port = htons(53);
        IPv4->sin_addr.s_addr = FixtureServerAddress(Response->Server);
        *fromlen = sizeof(*IPv4);
    }

    Length = FixtureBuildResponse(Response->Rcode, (PUCHAR)buf, len);
    if (Length < 0)
        return -1;
    FixtureRecordEvent(FixtureEventReceive, Response->Server, Response->Rcode);
    return Length;
}

#define socket FixtureSocket
#define closesocket FixtureCloseSocket
#define setsockopt FixtureSetSockOpt
#define connect FixtureConnect
#define send FixtureSend
#define recv FixtureRecv
#define sendto FixtureSendTo
#define recvfrom FixtureRecvFrom
#define select FixtureSelect
#define GetTickCount FixtureGetTickCount
#define GetTickCount64 FixtureGetTickCount64

#include "../../../../dll/win32/dnsapi/resolver.c"

#undef socket
#undef closesocket
#undef setsockopt
#undef connect
#undef send
#undef recv
#undef sendto
#undef recvfrom
#undef select
#undef GetTickCount
#undef GetTickCount64

void
DnsIntFreeRecordList(PDNS_RECORD ToDelete)
{
    PDNS_RECORD Next;

    while (ToDelete)
    {
        Next = ToDelete->pNext;
        if (ToDelete->pName)
            RtlFreeHeap(RtlGetProcessHeap(), 0, ToDelete->pName);
        RtlFreeHeap(RtlGetProcessHeap(), 0, ToDelete);
        ToDelete = Next;
    }
}

static
VOID
FixtureAddResponse(ULONG Server, ULONG SendNumber, ULONG Delay, ULONG Rcode)
{
    if (FixtureScriptCount >= FIXTURE_SCRIPT_LIMIT)
    {
        FixtureEventOverflow = TRUE;
        return;
    }
    FixtureScripts[FixtureScriptCount].Server = Server;
    FixtureScripts[FixtureScriptCount].SendNumber = SendNumber;
    FixtureScripts[FixtureScriptCount].Delay = Delay;
    FixtureScripts[FixtureScriptCount].Rcode = Rcode;
    FixtureScripts[FixtureScriptCount].Armed = TRUE;
    FixtureScriptCount++;
}

static
VOID
FixtureReset(VOID)
{
    memset(FixtureEvents, 0, sizeof(FixtureEvents));
    FixtureEventCount = 0;
    FixtureEventOverflow = FALSE;
    memset(FixtureScripts, 0, sizeof(FixtureScripts));
    FixtureScriptCount = 0;
    memset(FixturePending, 0, sizeof(FixturePending));
    FixturePendingCount = 0;
    memset(FixtureSendCounts, 0, sizeof(FixtureSendCounts));
    FixtureNow = 0;
    memset(FixtureQuery, 0, sizeof(FixtureQuery));
    FixtureQueryLength = 0;
    FixtureLinkLocal = FALSE;

    RtlAcquireSRWLockExclusive(&ResolverPriorityLock);
    ResolverPriorityCount = 0;
    ResolverPriorityReset = 0;
    RtlReleaseSRWLockExclusive(&ResolverPriorityLock);
}

static
VOID
FixtureServerAddressOut(PSOCKADDR_IN Address, ULONG Server)
{
    memset(Address, 0, sizeof(*Address));
    Address->sin_family = AF_INET;
    Address->sin_port = htons(53);
    Address->sin_addr.s_addr = FixtureServerAddress(Server);
}

static
VOID
FixtureConfig(PRESOLVER_CONFIG Config)
{
    memset(Config, 0, sizeof(*Config));
    Config->AdapterCount = 2;
    Config->ServerCount = 2;

    Config->Adapters[0].Metric = 10;
    Config->Adapters[0].FirstServer = 0;
    Config->Adapters[0].ServerCount = 1;
    Config->Adapters[1].Metric = 20;
    Config->Adapters[1].FirstServer = 1;
    Config->Adapters[1].ServerCount = 1;

    FixtureServerAddressOut(&Config->Servers[0].Address.Ipv4, 0);
    Config->Servers[0].Adapter = 0;
    FixtureServerAddressOut(&Config->Servers[1].Address.Ipv4, 1);
    Config->Servers[1].Adapter = 1;
}

static
DNS_STATUS
FixtureRunQuery(PCWSTR Name, PDNS_RECORDW *Records)
{
    RESOLVER_CONFIG Config;

    FixtureConfig(&Config);
    *Records = NULL;
    return ResolverQueryName(&Config, Name, DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, Records);
}

static
VOID
FixtureCheckEvent(ULONG Index, FIXTURE_EVENT_TYPE Type, ULONG Server, ULONG Value, PCSTR Scenario)
{
    if (Index >= FixtureEventCount)
    {
        ok(FALSE, "%s: event %lu missing, %lu events\n", Scenario, Index, FixtureEventCount);
        return;
    }
    ok(FixtureEvents[Index].Type == Type && FixtureEvents[Index].Server == Server &&
       FixtureEvents[Index].Value == Value,
       "%s: event %lu is type %u server %lu value %lu at %lu ms, expected type %u server %lu value %lu\n",
       Scenario, Index, FixtureEvents[Index].Type, FixtureEvents[Index].Server, FixtureEvents[Index].Value,
       FixtureEvents[Index].Time, Type, Server, Value);
}

static
VOID
TestNegativeStartsNextRoundBeforeWaiting(VOID)
{
    PDNS_RECORDW Records;
    DNS_STATUS Status;

    FixtureReset();
    FixtureAddResponse(0, 1, 10, FIXTURE_RCODE_NXDOMAIN);
    FixtureAddResponse(1, 1, 10, FIXTURE_RCODE_NOERROR);
    Status = FixtureRunQuery(L"controlled.invalid", &Records);

    ok(Status == ERROR_SUCCESS, "controlled negative failover returned %ld\n", Status);
    ok(Records && Records->wType == DNS_TYPE_A && Records->Data.A.IpAddress == inet_addr("198.18.0.7"),
       "controlled negative failover returned an unexpected address\n");
    if (Records)
        DnsIntFreeRecordList((PDNS_RECORD)Records);

    ok(!FixtureEventOverflow, "negative failover overflowed the controlled event log\n");
    ok(FixtureEventCount == 6, "negative failover has %lu controlled events, expected 6\n", FixtureEventCount);
    FixtureCheckEvent(0, FixtureEventSend, 0, 0, "negative failover");
    FixtureCheckEvent(1, FixtureEventWait, FIXTURE_NO_SERVER, 1000, "negative failover");
    FixtureCheckEvent(2, FixtureEventReceive, 0, FIXTURE_RCODE_NXDOMAIN, "negative failover");
    FixtureCheckEvent(3, FixtureEventSend, 1, 0, "negative failover next ranked send before waiting");
    FixtureCheckEvent(4, FixtureEventWait, FIXTURE_NO_SERVER, 1000, "negative failover");
    FixtureCheckEvent(5, FixtureEventReceive, 1, FIXTURE_RCODE_NOERROR, "negative failover");
}

static
VOID
TestOutstandingAdapterKeepsWait(VOID)
{
    PDNS_RECORDW Records;
    DNS_STATUS Status;

    FixtureReset();
    FixtureAddResponse(0, 2, 10, FIXTURE_RCODE_NXDOMAIN);
    FixtureAddResponse(1, 1, 20, FIXTURE_RCODE_NOERROR);
    Status = FixtureRunQuery(L"outstanding.invalid", &Records);

    ok(Status == ERROR_SUCCESS, "outstanding-adapter failover returned %ld\n", Status);
    ok(Records && Records->wType == DNS_TYPE_A && Records->Data.A.IpAddress == inet_addr("198.18.0.7"),
       "outstanding-adapter failover returned an unexpected address\n");
    if (Records)
        DnsIntFreeRecordList((PDNS_RECORD)Records);

    ok(!FixtureEventOverflow, "outstanding-adapter failover overflowed the controlled event log\n");
    ok(FixtureEventCount == 8, "outstanding-adapter failover has %lu controlled events, expected 8\n", FixtureEventCount);
    FixtureCheckEvent(0, FixtureEventSend, 0, 0, "outstanding adapter");
    FixtureCheckEvent(1, FixtureEventWait, FIXTURE_NO_SERVER, 1000, "outstanding adapter");
    FixtureCheckEvent(2, FixtureEventSend, 0, 0, "outstanding adapter");
    FixtureCheckEvent(3, FixtureEventSend, 1, 0, "outstanding adapter");
    FixtureCheckEvent(4, FixtureEventWait, FIXTURE_NO_SERVER, 1000, "outstanding adapter");
    FixtureCheckEvent(5, FixtureEventReceive, 0, FIXTURE_RCODE_NXDOMAIN, "outstanding adapter negative reply");
    FixtureCheckEvent(6, FixtureEventWait, FIXTURE_NO_SERVER, 990, "outstanding adapter keeps the current wait active");
    FixtureCheckEvent(7, FixtureEventReceive, 1, FIXTURE_RCODE_NOERROR, "outstanding adapter");
}

static
VOID
TestSharedServerReplyCountsForBothAdapters(VOID)
{
    static const struct
    {
        ULONG Rcode;
        DNS_STATUS Status;
    } Tests[] =
    {
        { FIXTURE_RCODE_NXDOMAIN, DNS_ERROR_RCODE_NAME_ERROR },
        { FIXTURE_RCODE_SERVFAIL, DNS_ERROR_RCODE_SERVER_FAILURE },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        RESOLVER_CONFIG Config;
        PDNS_RECORDW Records = NULL;
        DNS_STATUS Status;

        FixtureReset();
        FixtureConfig(&Config);
        Config.Servers[1].Address = Config.Servers[0].Address;
        FixtureAddResponse(0, 1, 10, Tests[i].Rcode);
        Status = ResolverQueryName(&Config, L"shared.invalid", DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, &Records);

        ok(Status == Tests[i].Status, "shared server, rcode %lu: returned %ld, expected %ld\n",
           Tests[i].Rcode, Status, Tests[i].Status);
        ok(Records == NULL, "shared server, rcode %lu: returned records\n", Tests[i].Rcode);
        ok(FixtureNow == 10, "shared server, rcode %lu: took %lu ms, expected 10\n", Tests[i].Rcode, FixtureNow);
        ok(FixtureSendCounts[0] == 1, "shared server, rcode %lu: %lu queries, expected 1\n",
           Tests[i].Rcode, FixtureSendCounts[0]);
    }
}

static
VOID
TestSharedServerKeepsPriority(VOID)
{
    RESOLVER_CONFIG Config;
    PDNS_RECORDW Records = NULL;
    DNS_STATUS Status;

    FixtureReset();
    FixtureConfig(&Config);
    Config.AdapterCount = 3;
    Config.ServerCount = 3;
    Config.Adapters[2].Metric = 30;
    Config.Adapters[2].FirstServer = 2;
    Config.Adapters[2].ServerCount = 1;
    Config.Servers[2] = Config.Servers[1];
    Config.Servers[2].Adapter = 2;
    Config.Servers[1].Address = Config.Servers[0].Address;
    FixtureAddResponse(0, 2, 10, FIXTURE_RCODE_NXDOMAIN);
    Status = ResolverQueryName(&Config, L"shared.invalid", DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, &Records);

    ok(Status == DNS_ERROR_RCODE_NAME_ERROR, "shared and silent servers: returned %ld\n", Status);
    ok(ResolverFindPriority(&Config.Servers[0].Address) < 0, "the server that replied lost its priority\n");
    ok(ResolverFindPriority(&Config.Servers[2].Address) >= 0, "the silent server kept its priority\n");
}

static
VOID
FixtureLinkLocalConfig(PRESOLVER_CONFIG Config)
{
    FixtureReset();
    FixtureLinkLocal = TRUE;
    FixtureConfig(Config);
    FixtureLinkLocalAddress(&Config->Servers[0].Address.Ipv6, 0);
    FixtureLinkLocalAddress(&Config->Servers[1].Address.Ipv6, 1);
}

static
VOID
TestSameLinkLocalAddressOnTwoLinks(VOID)
{
    static const ULONG Rcodes[] = { FIXTURE_RCODE_NXDOMAIN, FIXTURE_RCODE_SERVFAIL };
    RESOLVER_CONFIG Config;
    PDNS_RECORDW Records;
    DNS_STATUS Status;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Rcodes); i++)
    {
        FixtureLinkLocalConfig(&Config);
        FixtureAddResponse(0, 1, 10, Rcodes[i]);
        FixtureAddResponse(1, 1, 10, FIXTURE_RCODE_NOERROR);
        Records = NULL;
        Status = ResolverQueryName(&Config, L"links.invalid", DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, &Records);

        ok(Status == ERROR_SUCCESS, "two links, rcode %lu: returned %ld\n", Rcodes[i], Status);
        ok(Records && Records->wType == DNS_TYPE_A && Records->Data.A.IpAddress == inet_addr("198.18.0.7"),
           "two links, rcode %lu: unexpected address\n", Rcodes[i]);
        if (Records)
            DnsIntFreeRecordList((PDNS_RECORD)Records);
        ok(FixtureSendCounts[0] == 1 && FixtureSendCounts[1] == 1, "two links, rcode %lu: %lu and %lu queries, expected 1 and 1\n",
           Rcodes[i], FixtureSendCounts[0], FixtureSendCounts[1]);
    }

    FixtureLinkLocalConfig(&Config);
    FixtureAddResponse(0, 1, 10, FIXTURE_RCODE_NXDOMAIN);
    Records = NULL;
    Status = ResolverQueryName(&Config, L"links.invalid", DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, &Records);

    ok(Status == DNS_ERROR_RCODE_NAME_ERROR, "two links, one silent: returned %ld\n", Status);
    ok(FixtureSendCounts[1] != 0, "two links, one silent: the silent server was not asked\n");
    ok(ResolverFindPriority(&Config.Servers[0].Address) < 0, "two links: the server that replied lost its priority\n");
    ok(ResolverFindPriority(&Config.Servers[1].Address) >= 0, "two links: the silent server kept its priority\n");
}

static
VOID
TestLiveDualAdapterZone(VOID)
{
    static const char *const Prefixes[] = {"ok", "missing", "first", "second"};
    char Zone[128], Name[160];
    DWORD Length, i;

    Length = GetEnvironmentVariableA("LIBERNT_TEST_DUAL_DNS_ZONE", Zone, sizeof(Zone));
    if (!Length || Length >= sizeof(Zone))
    {
        skip("Set LIBERNT_TEST_DUAL_DNS_ZONE for a two-adapter DNS test zone\n");
        return;
    }

    for (i = 0; i < ARRAYSIZE(Prefixes); ++i)
    {
        PDNS_RECORD Records = NULL;
        DNS_STATUS Status;

        sprintf(Name, "%s-0.%s.", Prefixes[i], Zone);
        Status = DnsQuery_A(Name, DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, NULL, &Records, NULL);
        ok(Status == (i == 1 ? DNS_ERROR_RCODE_NAME_ERROR : ERROR_SUCCESS),
           "%s returned %ld\n", Name, Status);
        if (Status == ERROR_SUCCESS)
            ok(Records && Records->wType == DNS_TYPE_A &&
               Records->Data.A.IpAddress == inet_addr("198.18.0.7"),
               "%s returned an unexpected address\n", Name);
        if (Records)
            DnsRecordListFree(Records, DnsFreeRecordList);
    }
}

START_TEST(DnsQueryTwoAdapters)
{
    TestNegativeStartsNextRoundBeforeWaiting();
    TestOutstandingAdapterKeepsWait();
    TestSharedServerReplyCountsForBothAdapters();
    TestSharedServerKeepsPriority();
    TestSameLinkLocalAddressOnTwoLinks();
    TestLiveDualAdapterZone();
}
