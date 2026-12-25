/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the status of a cache-only DnsQuery_W for a name that is not cached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windns.h>

START_TEST(CacheMiss)
{
    static const WORD Types[] =
    {
        DNS_TYPE_A, DNS_TYPE_AAAA, DNS_TYPE_CNAME, DNS_TYPE_MX, DNS_TYPE_PTR, DNS_TYPE_SRV, DNS_TYPE_TEXT
    };
    PDNS_RECORD Records;
    DNS_STATUS Status;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        Records = (PDNS_RECORD)(ULONG_PTR)0x5555;
        Status = DnsQuery_W(L"cache-miss.invalid", Types[i], DNS_QUERY_NO_WIRE_QUERY, NULL, &Records, NULL);
        ok(Status == DNS_ERROR_RECORD_DOES_NOT_EXIST, "type %u: got %ld\n", Types[i], Status);
        ok(Records == NULL, "type %u: records %p\n", Types[i], Records);
        if (Status == ERROR_SUCCESS)
            DnsRecordListFree(Records, DnsFreeRecordList);
    }
}
