/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which names DnsQuery_W accepts, without sending a query
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windns.h>

#define LABEL_63 L"aaaaaaaaaabbbbbbbbbbccccccccccddddddddddeeeeeeeeeeffffffffffggg"
#define LABEL_61 L"aaaaaaaaaabbbbbbbbbbccccccccccddddddddddeeeeeeeeeeffffffffffg"

static const struct
{
    PCWSTR Name;
    DNS_STATUS Status;
} Names[] =
{
    { L"_ldap._tcp.dc._msdcs.nosuch.invalid", ERROR_SUCCESS },
    { L"_ldap.nosuch.invalid", ERROR_SUCCESS },
    { L"-a.nosuch.invalid", ERROR_SUCCESS },
    { L"a-.nosuch.invalid", ERROR_SUCCESS },
    { L"nosuch.invalid-", ERROR_SUCCESS },
    { L"nosuch.invalid_", ERROR_SUCCESS },
    { L"nosuch.invalid.", ERROR_SUCCESS },
    { L".", ERROR_SUCCESS },
    { LABEL_63 L".invalid", ERROR_SUCCESS },
    { LABEL_63 L"." LABEL_63 L"." LABEL_63 L"." LABEL_61, ERROR_SUCCESS },
    { LABEL_63 L"." LABEL_63 L"." LABEL_63 L"." LABEL_61 L"h", ERROR_INVALID_NAME },
    { LABEL_63 L"h.invalid", ERROR_INVALID_NAME },
    { L"_", ERROR_INVALID_NAME },
    { L"-", ERROR_INVALID_NAME },
    { L"..", ERROR_INVALID_NAME },
    { L"a..nosuch.invalid", ERROR_INVALID_NAME },
    { L".nosuch.invalid", ERROR_INVALID_NAME },
    { L"nosuch.invalid..", ERROR_INVALID_NAME },
    { L"a b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"a,b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"a!b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"*.nosuch.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"a/b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"a\\b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"a:b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
    { L"a@b.invalid", DNS_ERROR_INVALID_NAME_CHAR },
};

START_TEST(QueryName)
{
    static const WORD Types[] = { DNS_TYPE_SRV, DNS_TYPE_A, DNS_TYPE_TEXT };
    PDNS_RECORD Records;
    DNS_STATUS Status;
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        for (j = 0; j < ARRAYSIZE(Types); j++)
        {
            Records = (PDNS_RECORD)(ULONG_PTR)0x5555;
            Status = DnsQuery_W(Names[i].Name, Types[j], DNS_QUERY_NO_WIRE_QUERY, NULL, &Records, NULL);
            if (Names[i].Status == ERROR_SUCCESS)
            {
                ok(Status != ERROR_INVALID_NAME && Status != DNS_ERROR_INVALID_NAME_CHAR,
                   "%ls type %u: the name was rejected with %ld\n", Names[i].Name, Types[j], Status);
            }
            else
            {
                ok(Status == Names[i].Status, "%ls type %u: got %ld, expected %ld\n",
                   Names[i].Name, Types[j], Status, Names[i].Status);
            }
            ok(Status == ERROR_SUCCESS || Records == NULL, "%ls type %u: status %ld, records %p\n",
               Names[i].Name, Types[j], Status, Records);
            if (Status == ERROR_SUCCESS)
                DnsRecordListFree(Records, DnsFreeRecordList);
        }
    }
}
