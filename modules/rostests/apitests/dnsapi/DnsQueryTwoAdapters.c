/*
 * PROJECT:     LiberNT DNS API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DNS resolution across two independently answering adapters
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <windns.h>
#include <stdio.h>

START_TEST(DnsQueryTwoAdapters)
{
    static const char *const Prefixes[] = {"ok", "missing", "first", "second"};
    DWORD Fastest[ARRAYSIZE(Prefixes)] = {MAXDWORD, MAXDWORD, MAXDWORD, MAXDWORD};
    char Zone[128], Name[160];
    DWORD Length, i, Trial;

    Length = GetEnvironmentVariableA("LIBERNT_TEST_DUAL_DNS_ZONE", Zone, sizeof(Zone));
    if (!Length || Length >= sizeof(Zone))
    {
        skip("Set LIBERNT_TEST_DUAL_DNS_ZONE for a two-adapter DNS test zone\n");
        return;
    }
    for (Trial = 0; Trial < 3; ++Trial)
    {
        for (i = 0; i < ARRAYSIZE(Prefixes); ++i)
        {
            PDNS_RECORD Records = NULL;
            DNS_STATUS Status;
            DWORD Start, Elapsed;

            sprintf(Name, "%s-%lu.%s.", Prefixes[i], Trial, Zone);
            Start = GetTickCount();
            Status = DnsQuery_A(Name, DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, NULL, &Records, NULL);
            Elapsed = GetTickCount() - Start;
            if (Elapsed < Fastest[i]) Fastest[i] = Elapsed;
            ok(Status == (i == 1 ? DNS_ERROR_RCODE_NAME_ERROR : ERROR_SUCCESS),
               "%s returned %ld after %lu ms\n", Name, Status, Elapsed);
            if (Status == ERROR_SUCCESS)
                ok(Records && Records->wType == DNS_TYPE_A &&
                   Records->Data.A.IpAddress == inet_addr("198.18.0.7"),
                   "%s returned an unexpected address\n", Name);
            if (Records) DnsRecordListFree(Records, DnsFreeRecordList);
        }
    }

    for (i = 0; i < ARRAYSIZE(Prefixes); ++i)
        ok(Fastest[i] < 1000, "%s took at least %lu ms on two responding local servers\n",
           Prefixes[i], Fastest[i]);
}
