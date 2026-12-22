/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetAddrInfoW with addresses in the place of a name, and with names below ipv6-literal.net
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "ws2_32.h"

/* the address as GetNameInfoW writes it, or NULL for a name that is not found */
static const struct { PCWSTR Name, Address, Canonical; ULONG Scope; } Names[] =
{
    { L"fd77--10.ipv6-literal.net", L"fd77::10", L"[fd77::10]:445" },
    { L"fd77--10.ipv6-literal.net.", L"fd77::10", L"[fd77::10]:445" },
    { L"--1.ipv6-literal.net", L"::1", L"[::1]:445" },
    { L"0--1.ipv6-literal.net", L"::1", L"[::1]:445" },
    { L"2001-db8-0-0-0-0-0-1.ipv6-literal.net", L"2001:db8::1", L"[2001:db8::1]:445" },
    { L"--ffff-192.0.2.7.ipv6-literal.net", L"::ffff:192.0.2.7", L"[::ffff:192.0.2.7]:445" },
    { L"fe80--1s4.ipv6-literal.net", L"fe80::1%4", L"[fe80::1%4]:445", 4 },
    { L"fe80--1s0.ipv6-literal.net", L"fe80::1", L"[fe80::1]:445" },
    { L"fd77::10.ipv6-literal.net", L"fd77::10", L"[fd77::10]:445" },
    { L"[fd77--10].ipv6-literal.net", L"fd77::10", L"[fd77::10]:445" },
    { L"[fd77--10]-80.ipv6-literal.net", L"fd77::10", L"[fd77::10]:445" },
    { L"[fe80--1s4].ipv6-literal.net", L"fe80::1%4", L"[fe80::1%4]:445", 4 },
    { L"FD77--AB.ipv6-literal.net", L"fd77::ab", L"[fd77::ab]:445" },
    { L"fd77--10", NULL },
    { L"FD77--10.IPv6-Literal.NET", NULL },
    { L"fd77--10.ipv6-literal.NET", NULL },
    { L"fe80--1S4.ipv6-literal.net", NULL },
    { L"fe80--1sx.ipv6-literal.net", NULL },
    { L"fe80--1s.ipv6-literal.net", NULL },
    { L"fd77--10--1.ipv6-literal.net", NULL },
    { L"fd77-10.ipv6-literal.net", NULL },
    { L"a.fd77--10.ipv6-literal.net", NULL },
    { L"fd77--10.ipv6-literal.net..", NULL },
    { L".ipv6-literal.net", NULL },
    { L"fd77::10", L"fd77::10", L"[fd77::10]:445" },
    { L"192.0.2.7", L"192.0.2.7", L"192.0.2.7:445" },
};

static void
Look(ULONG i, int Family, int Flags)
{
    ADDRINFOW Hints = { 0 }, *Result = (ADDRINFOW *)(ULONG_PTR)0xDEAD;
    BOOL Is4 = Names[i].Address && !wcschr(Names[i].Address, L':');
    PCWSTR Expected = Family != AF_UNSPEC && Family != (Is4 ? AF_INET : AF_INET6) ? NULL : Names[i].Address;
    WCHAR Text[80] = L"";
    int Error;

    Hints.ai_family = Family;
    Hints.ai_socktype = SOCK_STREAM;
    Hints.ai_flags = Flags;
    Error = GetAddrInfoW(Names[i].Name, L"445", &Hints, &Result);
    if (!Expected)
    {
        ok(Error == WSAHOST_NOT_FOUND && Result == NULL, "%ls, family %d, flags %x: %d, %p\n", Names[i].Name, Family, Flags,
           Error, Result);
        if (!Error)
            FreeAddrInfoW(Result);
        return;
    }
    ok(Error == 0, "%ls, family %d, flags %x: %d\n", Names[i].Name, Family, Flags, Error);
    if (Error)
        return;
    ok(Result->ai_next == NULL, "%ls has more than one address\n", Names[i].Name);
    ok(Result->ai_family == (Is4 ? AF_INET : AF_INET6) && Result->ai_socktype == SOCK_STREAM,
       "%ls: family %d, type %d\n", Names[i].Name, Result->ai_family, Result->ai_socktype);
    ok(Result->ai_addrlen == (Is4 ? sizeof(SOCKADDR_IN) : sizeof(SOCKADDR_IN6)), "%ls: %Iu bytes\n", Names[i].Name,
       Result->ai_addrlen);
    ok(Result->ai_flags == AI_NUMERICHOST, "%ls: flags %x\n", Names[i].Name, Result->ai_flags);
    ok(SS_PORT(Result->ai_addr) == htons(445), "%ls: port %u\n", Names[i].Name, ntohs(SS_PORT(Result->ai_addr)));
    if (!Is4)
        ok(((SOCKADDR_IN6 *)Result->ai_addr)->sin6_scope_id == Names[i].Scope, "%ls: scope %lu\n", Names[i].Name,
           ((SOCKADDR_IN6 *)Result->ai_addr)->sin6_scope_id);
    Error = GetNameInfoW(Result->ai_addr, (socklen_t)Result->ai_addrlen, Text, _countof(Text), NULL, 0, NI_NUMERICHOST);
    ok(Error == 0 && !wcscmp(Text, Expected), "%ls: %d, \"%ls\"\n", Names[i].Name, Error, Text);
    if (Flags & AI_CANONNAME)
        ok(Result->ai_canonname && !wcscmp(Result->ai_canonname, Names[i].Canonical), "%ls: the name is \"%ls\"\n",
           Names[i].Name, Result->ai_canonname ? Result->ai_canonname : L"(none)");
    else
        ok(Result->ai_canonname == NULL, "%ls: the name is \"%ls\"\n", Names[i].Name, Result->ai_canonname);
    FreeAddrInfoW(Result);
}

START_TEST(Ipv6Literal)
{
    WSADATA Data;
    ULONG i;

    ok(WSAStartup(MAKEWORD(2, 2), &Data) == 0, "WSAStartup failed\n");
    for (i = 0; i < _countof(Names); i++)
    {
        Look(i, AF_UNSPEC, AI_NUMERICHOST);
        Look(i, AF_INET6, AI_NUMERICHOST);
        Look(i, AF_INET, AI_NUMERICHOST);
        if (Names[i].Address)
        {
            Look(i, AF_UNSPEC, 0);
            Look(i, AF_UNSPEC, AI_CANONNAME);
        }
    }
    WSACleanup();
}
