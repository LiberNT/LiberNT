/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the reverse lookup of the loopback addresses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windns.h>

#define REVERSE6 L"1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.ip6.arpa"

static
VOID
CheckReverse(PCWSTR Name, PCWSTR Host)
{
    PDNS_RECORDW Record = NULL;
    DNS_STATUS Status;

    Status = DnsQuery_W(Name, DNS_TYPE_PTR, DNS_QUERY_STANDARD, NULL, (PDNS_RECORD *)&Record, NULL);
    ok(Status == ERROR_SUCCESS, "%ls: status %ld\n", Name, Status);
    ok(Record != NULL, "%ls: no record\n", Name);
    if (Status != ERROR_SUCCESS || !Record)
        return;
    ok(!wcscmp(Record->pName, REVERSE6 L"."), "%ls: name '%ls'\n", Name, Record->pName);
    ok(Record->wType == DNS_TYPE_PTR, "%ls: type %u\n", Name, Record->wType);
    ok(Record->wDataLength == sizeof(DNS_PTR_DATAW), "%ls: length %u\n", Name, Record->wDataLength);
    ok(Record->dwTtl == 1200, "%ls: ttl %lu\n", Name, Record->dwTtl);
    ok(Record->Flags.S.Section == DnsSectionQuestion, "%ls: section %lu\n", Name, (ULONG)Record->Flags.S.Section);
    ok(Record->Flags.S.CharSet == DnsCharSetUnicode, "%ls: charset %lu\n", Name, (ULONG)Record->Flags.S.CharSet);
    if (Record->wType == DNS_TYPE_PTR)
        ok(!wcscmp(Record->Data.PTR.pNameHost, Host), "%ls: host '%ls', expected '%ls'\n", Name, Record->Data.PTR.pNameHost, Host);
    ok(Record->pNext == NULL, "%ls: more than one record\n", Name);
    DnsRecordListFree((PDNS_RECORD)Record, DnsFreeRecordList);
}

START_TEST(ReverseLoopback)
{
    WCHAR Host[256];
    DWORD Length = ARRAYSIZE(Host);
    BOOL Success;

    Success = GetComputerNameExW(ComputerNameDnsHostname, Host, &Length);
    ok(Success, "GetComputerNameExW failed with %lu\n", GetLastError());
    if (!Success)
        return;
    CheckReverse(REVERSE6, Host);
    CheckReverse(REVERSE6 L".", Host);
}
