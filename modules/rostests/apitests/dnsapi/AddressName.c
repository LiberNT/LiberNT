/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DnsQuery_W with an address instead of a host name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windns.h>
#include <apitest.h>

static PDNS_RECORDW
QueryAddress(PCWSTR Name, WORD Type, WORD Length)
{
    PDNS_RECORDW Record = NULL;
    DNS_STATUS Status;

    Status = DnsQuery_W(Name, Type, DNS_QUERY_STANDARD, NULL, (PDNS_RECORD *)&Record, NULL);
    ok(Status == ERROR_SUCCESS, "%ls: DnsQuery_W returned %ld\n", Name, Status);
    ok(Record != NULL, "%ls: no record\n", Name);
    if (Status != ERROR_SUCCESS || !Record)
        return NULL;

    ok(Record->pName && Record->pName != Name, "%ls: the record has no name of its own\n", Name);
    ok(Record->pName && !wcscmp(Record->pName, Name), "%ls: the record is for %ls\n", Name, Record->pName);
    ok(Record->wType == Type, "%ls: the type is %u\n", Name, Record->wType);
    ok(Record->wDataLength == Length, "%ls: the data has %u bytes\n", Name, Record->wDataLength);
    ok(Record->pNext == NULL, "%ls: more than one record\n", Name);
    return Record;
}

START_TEST(AddressName)
{
    static const BYTE Address4[] = {192, 0, 2, 7};
    static const BYTE Address6[] = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7};
    static const PCWSTR Literals[] =
    {
        L"2001-db8--7.ipv6-literal.net", L"2001-db8--7.ipv6-literal.net.", L"2001-DB8--7.ipv6-literal.net",
        L"2001-db8--7s3.ipv6-literal.net", L"2001:db8::7.ipv6-literal.net",
        L"[2001-db8--7].ipv6-literal.net",
    };
    PDNS_RECORDW Record;
    ULONG i;

    Record = QueryAddress(L"192.0.2.7", DNS_TYPE_A, sizeof(DNS_A_DATA));
    if (Record)
    {
        ok(!memcmp(&Record->Data.A.IpAddress, Address4, sizeof(Address4)), "Another address: 0x%08lx\n",
           Record->Data.A.IpAddress);
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }

    Record = QueryAddress(L"2001:db8::7", DNS_TYPE_AAAA, sizeof(DNS_AAAA_DATA));
    if (Record)
    {
        ok(!memcmp(&Record->Data.AAAA.Ip6Address, Address6, sizeof(Address6)), "Another address\n");
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }

    for (i = 0; i < _countof(Literals); i++)
    {
        Record = QueryAddress(Literals[i], DNS_TYPE_AAAA, sizeof(DNS_AAAA_DATA));
        if (!Record)
            continue;
        ok(!memcmp(&Record->Data.AAAA.Ip6Address, Address6, sizeof(Address6)), "%ls: another address\n", Literals[i]);
        ok(Record->dwTtl == 604800 && Record->Flags.S.Section == DnsSectionQuestion, "%ls: %lu seconds, section %lu\n",
           Literals[i], Record->dwTtl, (ULONG)Record->Flags.S.Section);
        DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
    }
}
