/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test DnsQueryEx and DnsCancelQuery
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <windns.h>
#include <apitest.h>

typedef struct _DNS_ASYNC_TEST_CONTEXT
{
    HANDLE Event;
    volatile LONG Calls;
    DNS_STATUS Status;
} DNS_ASYNC_TEST_CONTEXT;

static VOID WINAPI DnsQueryExTestCompletion(PVOID Context, PDNS_QUERY_RESULT QueryResults)
{
    DNS_ASYNC_TEST_CONTEXT *Async = Context;

    InterlockedIncrement(&Async->Calls);
    Async->Status = QueryResults->QueryStatus;
    if (QueryResults->pQueryRecords)
        DnsRecordListFree(QueryResults->pQueryRecords, DnsFreeRecordList);
    SetEvent(Async->Event);
}

static VOID MakeUniqueQueryName(PWCHAR Name)
{
    static const WCHAR Prefix[] = L"dnsapi-cancel-";
    static const WCHAR Hex[] = L"0123456789abcdef";
    DWORD Value = GetCurrentProcessId() ^ GetTickCount();
    ULONG Index;

    RtlCopyMemory(Name, Prefix, sizeof(Prefix) - sizeof(WCHAR));
    Name += ARRAYSIZE(Prefix) - 1;
    for (Index = 0; Index < 8; Index++)
        Name[Index] = Hex[(Value >> ((7 - Index) * 4)) & 0xf];
    Name[8] = UNICODE_NULL;
}

static void TestParameters(void)
{
    DNS_STATUS status;
    DNS_QUERY_REQUEST request;
    DNS_QUERY_RESULT result;
    DNS_QUERY_CANCEL cancel;

    /* NULL request */
    RtlZeroMemory(&result, sizeof(result));
    result.Version = DNS_QUERY_RESULTS_VERSION1;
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
    result.Version = DNS_QUERY_RESULTS_VERSION1;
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
    result.Version = DNS_QUERY_RESULTS_VERSION1;
    status = DnsQueryEx(&request, &result, NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsQueryEx(NULL name) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    RtlZeroMemory(&request, sizeof(request));
    request.Version = DNS_QUERY_REQUEST_VERSION1;
    request.QueryName = L"localhost";
    request.QueryType = DNS_TYPE_A;
    request.QueryOptions = DNS_QUERY_STANDARD;
    RtlZeroMemory(&result, sizeof(result));
    result.Version = 0;
    status = DnsQueryEx(&request, &result, NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsQueryEx(result Version=0) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* DnsCancelQuery with NULL handle */
    status = DnsCancelQuery(NULL);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsCancelQuery(NULL) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);

    /* DnsCancelQuery with a zeroed cancel handle: no query ever started */
    RtlZeroMemory(&cancel, sizeof(cancel));
    status = DnsCancelQuery(&cancel);
    ok(status == ERROR_INVALID_PARAMETER,
       "DnsCancelQuery(zeroed) returned %lu, expected ERROR_INVALID_PARAMETER\n", status);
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
    result.Version = DNS_QUERY_RESULTS_VERSION1;

    status = DnsQueryEx(&request, &result, NULL);
    ok(status == NO_ERROR,
       "DnsQueryEx(localhost A) returned %lu, expected NO_ERROR\n", status);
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
            ok(record->Data.A.IpAddress == htonl(INADDR_LOOPBACK),
               "A record address is 0x%lx, expected 127.0.0.1\n", record->Data.A.IpAddress);
            DnsRecordListFree(record, DnsFreeRecordList);
        }
    }
}

static void TestAsyncCancel(void)
{
    WCHAR Name[64];
    DNS_ASYNC_TEST_CONTEXT Async;
    DNS_QUERY_REQUEST Request;
    DNS_QUERY_RESULT Result;
    DNS_QUERY_CANCEL Cancel;
    DNS_STATUS Status, CancelStatus;
    DWORD Wait;

    RtlZeroMemory(&Async, sizeof(Async));
    Async.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Async.Event != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (Async.Event == NULL)
        return;

    MakeUniqueQueryName(Name);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Version = DNS_QUERY_REQUEST_VERSION1;
    Request.QueryName = Name;
    Request.QueryType = DNS_TYPE_A;
    Request.QueryOptions = DNS_QUERY_STANDARD;
    Request.pQueryCompletionCallback = DnsQueryExTestCompletion;
    Request.pQueryContext = &Async;
    RtlZeroMemory(&Result, sizeof(Result));
    Result.Version = DNS_QUERY_RESULTS_VERSION1;
    RtlZeroMemory(&Cancel, sizeof(Cancel));

    Status = DnsQueryEx(&Request, &Result, &Cancel);
    ok(Status == DNS_REQUEST_PENDING,
       "DnsQueryEx(async cancel target) returned %lu, expected DNS_REQUEST_PENDING\n", Status);
    if (Status != DNS_REQUEST_PENDING)
    {
        CloseHandle(Async.Event);
        return;
    }

    CancelStatus = DnsCancelQuery(&Cancel);
    ok(CancelStatus == ERROR_SUCCESS,
       "DnsCancelQuery(pending query) returned %lu, expected ERROR_SUCCESS\n", CancelStatus);

    Wait = WaitForSingleObject(Async.Event, 10000);
    ok(Wait == WAIT_OBJECT_0, "async cancellation completion wait returned %lu\n", Wait);
    ok(Async.Calls == 1, "completion was called %ld times, expected exactly once\n", Async.Calls);
    ok(Async.Status == ERROR_CANCELLED,
       "cancelled query completion status is %lu, expected ERROR_CANCELLED\n", Async.Status);
    CloseHandle(Async.Event);
}

START_TEST(DnsQueryEx)
{
    TestParameters();
    TestSyncQuery();
    TestAsyncCancel();
}
