/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for gethostbyaddr on the IPv4 loopback address
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ws2_32.h"

START_TEST(gethostbyaddr)
{
    WSADATA WsaData;
    CHAR HostName[256];
    ULONG Address = htonl(INADDR_LOOPBACK);
    struct hostent *Host;

    ok(WSAStartup(MAKEWORD(2, 2), &WsaData) == 0, "WSAStartup failed\n");
    ok(gethostname(HostName, sizeof(HostName)) == 0, "gethostname failed: %d\n", WSAGetLastError());

    Host = gethostbyaddr((const char *)&Address, sizeof(Address), AF_INET);
    ok(Host != NULL, "gethostbyaddr failed: %d\n", WSAGetLastError());
    if (Host == NULL)
    {
        WSACleanup();
        return;
    }

    ok(Host->h_name != NULL, "no host name\n");
    if (Host->h_name != NULL)
        ok(!strcmp(Host->h_name, HostName), "host name '%s', expected '%s'\n", Host->h_name, HostName);
    ok(Host->h_aliases != NULL, "no alias list\n");
    if (Host->h_aliases != NULL)
        ok(Host->h_aliases[0] == NULL, "unexpected alias '%s'\n", Host->h_aliases[0]);
    ok(Host->h_addrtype == AF_INET, "address type %d\n", Host->h_addrtype);
    ok(Host->h_length == sizeof(Address), "address length %d\n", Host->h_length);
    ok(Host->h_addr_list != NULL, "no address list\n");
    if (Host->h_addr_list != NULL)
    {
        ok(Host->h_addr_list[0] != NULL, "empty address list\n");
        if (Host->h_addr_list[0] != NULL)
        {
            ok(!memcmp(Host->h_addr_list[0], &Address, sizeof(Address)), "address %08lx\n",
               *(ULONG *)Host->h_addr_list[0]);
            ok(Host->h_addr_list[1] == NULL, "more than one address\n");
        }
    }

    WSACleanup();
}
