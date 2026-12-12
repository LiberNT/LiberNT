/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     A single-label server name before the resolver: LLMNR
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine's CONNECT asks the known-servers cache first (creds.c: SmbcCredTarget) and the
 * system resolver after; between the two this file puts one LLMNR query (RFC 4795: an A query
 * for the name, three attempts 300 ms apart) whose answer enters the cache with Learned = llmnr,
 * so the logon aims at the address and `smbc --servers` lists the name afterwards. Only a
 * single-label name the cache has no address for is asked; a name with a dot, an address, or a
 * cached name goes on as before. Normally the query goes to 224.0.0.252:5355 on every IPv4
 * interface (hops 1); the destination can be one responder instead
 * (HKLM\SOFTWARE\LiberNT\SmbClient\Discovery\LLMNRResponder, REG_SZ IPv4): a network that
 * carries no multicast away from this host (QEMU's user-mode networking), a VM proof. When no
 * answer comes the connect path continues with the resolver, which asks LLMNR its own way.
 * The packet is llmnr_core.h, the matcher of the responder in dnsrslvr.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smbc.h"
#include "servers.h"
#include "llmnr_core.h"

#define SMBC_LLMNR_ATTEMPTS     3
#define SMBC_LLMNR_ATTEMPT_MS   300
#define SMBC_LLMNR_INTERFACES   16
#define SMBC_LLMNR_HOST_SIZE    64

static BOOL
SmbcResolveSingleLabel(PCWSTR Name)
{
    ULONG Length = (ULONG)wcslen(Name), i;

    if (Length == 0 || Length > LLMNR_LABEL_MAX)
        return FALSE;
    for (i = 0; i < Length; i++)
    {
        WCHAR Ch = Name[i];

        if (Ch <= 0x20 || Ch >= 0x7f || Ch == L'.' || Ch == L'\\' || Ch == L'/' || Ch == L':')
            return FALSE;
    }
    return TRUE;
}

/* "a.b.c.d" as a DWORD in host order; FALSE for anything else */
static BOOL
SmbcResolveIpv4(const WCHAR *Text, ULONG *Address)
{
    ULONG Parts[4], Part = 0, i;

    for (i = 0; i < 4; i++)
    {
        ULONG Digits = 0;

        Part = 0;
        while (*Text >= L'0' && *Text <= L'9' && Digits < 3)
        {
            Part = Part * 10 + (ULONG)(*Text - L'0');
            Text++;
            Digits++;
        }
        if (Digits == 0 || Part > 255)
            return FALSE;
        Parts[i] = Part;
        if (i < 3)
        {
            if (*Text != L'.')
                return FALSE;
            Text++;
        }
    }
    if (*Text != 0)
        return FALSE;
    *Address = (Parts[0] << 24) | (Parts[1] << 16) | (Parts[2] << 8) | Parts[3];
    return TRUE;
}

/* the configured unicast responder, when the key names one: FALSE without it */
static BOOL
SmbcResolveResponder(struct sockaddr_in *To)
{
    HKEY Key;
    WCHAR Text[SMBC_LLMNR_HOST_SIZE];
    DWORD Size = sizeof(Text), Type = 0;
    ULONG Address;

    To->sin_family = AF_INET;
    To->sin_port = htons(LLMNR_PORT);
    To->sin_addr.s_addr = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_DISCOVERY_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(Key, L"LLMNRResponder", NULL, &Type, (LPBYTE)Text, &Size) == ERROR_SUCCESS &&
        (Type == REG_SZ || Type == REG_EXPAND_SZ) && Size >= sizeof(WCHAR) && Size <= sizeof(Text))
        Text[Size / sizeof(WCHAR) - 1] = 0;
    else
        Text[0] = 0;
    RegCloseKey(Key);
    if (!SmbcResolveIpv4(Text, &Address))
        return FALSE;
    To->sin_addr.s_addr = htonl(Address);
    return TRUE;
}

/* the IPv4 address of every interface that is up, for IP_MULTICAST_IF; the count */
static ULONG
SmbcResolveInterfaces(struct in_addr *Addresses, ULONG Max)
{
    ULONG Size = 16384, Count = 0;
    PIP_ADAPTER_ADDRESSES List, Adapter;
    DWORD Error;

    for (;;)
    {
        List = malloc(Size);
        if (List == NULL)
            return 0;
        Error = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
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
    for (Adapter = List; Adapter != NULL && Count < Max; Adapter = Adapter->Next)
    {
        PIP_ADAPTER_UNICAST_ADDRESS Unicast;

        if (Adapter->OperStatus != IfOperStatusUp || Adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        for (Unicast = Adapter->FirstUnicastAddress; Unicast != NULL; Unicast = Unicast->Next)
        {
            const SOCKADDR *Address = Unicast->Address.lpSockaddr;

            if (Address != NULL && Address->sa_family == AF_INET && Count < Max)
                Addresses[Count++] = ((const struct sockaddr_in *)Address)->sin_addr;
        }
    }
    free(List);
    return Count;
}

/* TRUE when the name has an address the logon can aim at (the cache knew one, or LLMNR gave
 * one); FALSE when the name is not single-label or nobody answered: the resolver is asked then */
BOOL
SmbcResolveServer(PCWSTR Name)
{
    char Host[LLMNR_LABEL_MAX + 1];
    WCHAR Address[16];
    struct sockaddr_in To;
    struct in_addr Interfaces[SMBC_LLMNR_INTERFACES];
    ULONG IfCount = 0, i, Attempt;
    unsigned char Query[LLMNR_QUERY_MAX], Packet[LLMNR_PACKET_MAX], Octets[4];
    size_t QueryLength;
    unsigned short Id;
    DWORD Start, Hops = 1;
    SOCKET Sock;
    BOOL Unicast;

    if (!SmbcResolveSingleLabel(Name))
        return FALSE;
    if (SmbcServersAddress(Name, Address, ARRAYSIZE(Address)))
        return TRUE;
    for (i = 0; Name[i] != 0; i++)
        Host[i] = (char)Name[i];
    Host[i] = 0;

    Unicast = SmbcResolveResponder(&To);
    if (!Unicast)
    {
        IfCount = SmbcResolveInterfaces(Interfaces, ARRAYSIZE(Interfaces));
        if (IfCount == 0)
        {
            SmbcLog("smbc: resolve %S: no IPv4 interface is up\n", Name);
            return FALSE;
        }
        To.sin_family = AF_INET;
        To.sin_port = htons(LLMNR_PORT);
        To.sin_addr.s_addr = htonl(LLMNR_GROUP4);
    }
    Sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Sock == INVALID_SOCKET)
        return FALSE;
    Id = (unsigned short)(GetTickCount() ^ (GetCurrentThreadId() << 7));
    QueryLength = LlmnrBuildQuery(Query, sizeof(Query), Host, LLMNR_TYPE_A, Id);
    if (QueryLength == 0)
    {
        closesocket(Sock);
        return FALSE;
    }
    if (!Unicast)
        setsockopt(Sock, IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&Hops, sizeof(Hops));

    Start = GetTickCount();
    for (Attempt = 0; Attempt < SMBC_LLMNR_ATTEMPTS; Attempt++)
    {
        DWORD Deadline = Start + (Attempt + 1) * SMBC_LLMNR_ATTEMPT_MS;

        if (Unicast)
        {
            SmbcLog("smbc: resolve %S: LLMNR A query to %lu.%lu.%lu.%lu:%u (attempt %lu of %lu)\n", Name,
                    To.sin_addr.s_addr & 0xff, (To.sin_addr.s_addr >> 8) & 0xff,
                    (To.sin_addr.s_addr >> 16) & 0xff, (To.sin_addr.s_addr >> 24) & 0xff, LLMNR_PORT,
                    Attempt + 1, SMBC_LLMNR_ATTEMPTS);
            sendto(Sock, (const char *)Query, (int)QueryLength, 0, (const struct sockaddr *)&To, sizeof(To));
        }
        else
        {
            SmbcLog("smbc: resolve %S: LLMNR A query to 224.0.0.252:%u on %lu interface(s) (attempt %lu of %lu)\n",
                    Name, LLMNR_PORT, IfCount, Attempt + 1, SMBC_LLMNR_ATTEMPTS);
            for (i = 0; i < IfCount; i++)
            {
                setsockopt(Sock, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&Interfaces[i], sizeof(Interfaces[i]));
                sendto(Sock, (const char *)Query, (int)QueryLength, 0, (const struct sockaddr *)&To, sizeof(To));
            }
        }
        for (;;)
        {
            LONG Remaining = (LONG)(Deadline - GetTickCount());
            struct timeval Wait;
            fd_set Read;
            int Received;

            if (Remaining <= 0)
                break;
            FD_ZERO(&Read);
            FD_SET(Sock, &Read);
            Wait.tv_sec = Remaining / 1000;
            Wait.tv_usec = (Remaining % 1000) * 1000;
            if (select(0, &Read, NULL, NULL, &Wait) <= 0)
                break;
            Received = recvfrom(Sock, (char *)Packet, sizeof(Packet), 0, NULL, NULL);
            if (Received <= 0 || LlmnrParseAddress(Packet, (size_t)Received, Id, Host, Octets) != 0)
                continue;
            _snwprintf(Address, ARRAYSIZE(Address), L"%u.%u.%u.%u", Octets[0], Octets[1], Octets[2], Octets[3]);
            Address[ARRAYSIZE(Address) - 1] = 0;
            SmbcServersRemember(Name, Address, L"llmnr", NULL);
            SmbcLog("smbc: resolve %S: LLMNR answered %S after %lu ms (%s)\n", Name, Address,
                    GetTickCount() - Start, Unicast ? "unicast" : "multicast");
            closesocket(Sock);
            return TRUE;
        }
    }
    SmbcLog("smbc: resolve %S: no LLMNR answer in %lu ms (%lu x %lu ms, %s)\n", Name, GetTickCount() - Start,
            SMBC_LLMNR_ATTEMPTS, SMBC_LLMNR_ATTEMPT_MS, Unicast ? "unicast" : "multicast");
    closesocket(Sock);
    return FALSE;
}

/* ---- the query on a thread of its own: the prompt runs while it is out --------------------------- */

static DWORD WINAPI
SmbcResolveThread(PVOID Context)
{
    SmbcResolveServer((PCWSTR)Context);
    free(Context);
    return 0;
}

VOID
SmbcResolveServerBegin(PCWSTR Name, PSMBC_RESOLVE Resolve)
{
    WCHAR Address[SMBC_SERVER_NAME_MAX];
    PWSTR Copy;

    Resolve->Thread = NULL;
    Resolve->Started = GetTickCount();
    Resolve->Way = SMBC_RESOLVE_NOTHING;
    if (!SmbcResolveSingleLabel(Name))
        return;
    if (SmbcServersAddress(Name, Address, ARRAYSIZE(Address)))
    {
        Resolve->Way = SMBC_RESOLVE_CACHED;
        return;
    }
    Copy = malloc((wcslen(Name) + 1) * sizeof(WCHAR));
    if (Copy == NULL)
        return;
    wcscpy(Copy, Name);
    Resolve->Thread = CreateThread(NULL, 0, SmbcResolveThread, Copy, 0, NULL);
    if (Resolve->Thread == NULL)
        free(Copy);
    else
        Resolve->Way = SMBC_RESOLVE_ASKING;
}

BOOL
SmbcResolveServerEnd(PSMBC_RESOLVE Resolve, DWORD WaitMs, PCWSTR Name)
{
    BOOL Done = TRUE;

    if (Resolve->Thread == NULL)
        return TRUE;
    Done = WaitForSingleObject(Resolve->Thread, WaitMs) == WAIT_OBJECT_0;
    CloseHandle(Resolve->Thread);
    Resolve->Thread = NULL;
    /* a zero wait releases the handle without logging: the query runs out and fills the cache */
    if (WaitMs != 0)
        SmbcLog("smbc: resolve %S: %s after %lu ms\n", Name, Done ? "the LLMNR query is over" :
                "the LLMNR query is still out, the resolver is asked at the logon", GetTickCount() - Resolve->Started);
    return Done;
}
