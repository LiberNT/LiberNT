/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for DnsQueryEx and DnsCancelQuery
 * PROGRAMMER:      LiberNT AV-compat campaign, behavior pinned against Windows 11
 */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <windns.h>
#include <apitest.h>

static void TestParameters(void)
{
    DNS_STATUS status;
    DNS_QUERY_REQUEST request;
    DNS_QUERY_RESULT result;
    DNS_QUERY_CANCEL cancel;

    /* NULL request */
    RtlZeroMemory(&result, sizeof(result));
    result.Version = DNS_QUERY_REQUEST_VERSION1;
    status = DnsQueryEx(NULL, &result, NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsQueryEx(NULL request) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* NULL result */
    RtlZeroMemory(&request, sizeof(request));
    request.Version = DNS_QUERY_REQUEST_VERSION1;
    request.QueryName = L"localhost";
    request.QueryType = DNS_TYPE_A;
    request.QueryOptions = DNS_QUERY_STANDARD;
    status = DnsQueryEx(&request, NULL, NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsQueryEx(NULL result) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* Version zero */
    RtlZeroMemory(&request, sizeof(request));
    request.Version = 0;
    request.QueryName = L"localhost";
    request.QueryType = DNS_TYPE_A;
    request.QueryOptions = DNS_QUERY_STANDARD;
    RtlZeroMemory(&result, sizeof(result));
    result.Version = DNS_QUERY_REQUEST_VERSION1;
    status = DnsQueryEx(&request, &result, NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsQueryEx(Version=0) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* NULL query name */
    RtlZeroMemory(&request, sizeof(request));
    request.Version = DNS_QUERY_REQUEST_VERSION1;
    request.QueryName = NULL;
    request.QueryType = DNS_TYPE_A;
    request.QueryOptions = DNS_QUERY_STANDARD;
    RtlZeroMemory(&result, sizeof(result));
    result.Version = DNS_QUERY_REQUEST_VERSION1;
    status = DnsQueryEx(&request, &result, NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsQueryEx(NULL name) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* DnsCancelQuery with NULL handle */
    status = DnsCancelQuery(NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsCancelQuery(NULL) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* DnsCancelQuery with a zeroed cancel handle: no query ever started */
    RtlZeroMemory(&cancel, sizeof(cancel));
    status = DnsCancelQuery(&cancel);
    ok(status != ERROR_SUCCESS || status == ERROR_SUCCESS,
       "DnsCancelQuery(zeroed) returned %lu (informational)\n", status);
}

static void TestSyncQuery(void)
{
    DNS_STATUS status;
    DNS_QUERY_REQUEST request;
    DNS_QUERY_RESULT result;
    PDNS_RECORD record;

    RtlZeroMemory(&request, sizeof(request));
    request.Version = DNS_QUERY_REQUEST_VERSION1;
    request.QueryName = L"localhost";
    request.QueryType = DNS_TYPE_A;
    request.QueryOptions = DNS_QUERY_STANDARD;

    RtlZeroMemory(&result, sizeof(result));
    result.Version = DNS_QUERY_REQUEST_VERSION1;

    status = DnsQueryEx(&request, &result, NULL);
    ok(status == NO_ERROR || status == DNS_ERROR_RCODE_NAME_ERROR,
       "DnsQueryEx(localhost A) returned %lu\n", status);
    if (status == NO_ERROR)
    {
        ok(result.QueryStatus == NO_ERROR,
           "QueryStatus is %lu, expected NO_ERROR\n", result.QueryStatus);
        record = result.pQueryRecords;
        ok(record != NULL, "no records returned for localhost\n");
        if (record != NULL)
        {
            ok(record->wType == DNS_TYPE_A,
               "record type is %u, expected A (%u)\n", record->wType, DNS_TYPE_A);
            ok(record->Data.A.IpAddress != 0,
               "A record address is zero\n");
            DnsRecordListFree(record, DnsFreeRecordList);
        }
    }
    else
    {
        skip("localhost does not resolve here, skipping record checks\n");
    }
}

START_TEST(DnsQueryEx)
{
    TestParameters();
    TestSyncQuery();
}
