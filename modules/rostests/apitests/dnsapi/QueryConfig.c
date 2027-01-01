/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DnsQueryConfig buffer, length and allocation contract
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <windns.h>

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x5a5a5a5a)

static BOOL IsFilled(const BYTE *Buffer, SIZE_T Size)
{
    SIZE_T i;

    for (i = 0; i < Size; i++)
    {
        if (Buffer[i] != 0x5a)
            return FALSE;
    }
    return TRUE;
}

static void TestNoData(DNS_CONFIG_TYPE Type, DNS_STATUS Expected, DWORD ExpectedLength)
{
    BYTE Buffer[64];
    PVOID Allocated = UNTOUCHED;
    DWORD Length;

    memset(Buffer, 0x5a, sizeof(Buffer));
    Length = sizeof(Buffer);
    ok_long(DnsQueryConfig(Type, 0, NULL, NULL, Buffer, &Length), Expected);
    ok(IsFilled(Buffer, sizeof(Buffer)), "The buffer was changed\n");
    if (Expected == DNS_ERROR_NO_DNS_SERVERS)
        ok_long(Length, ExpectedLength);

    Length = sizeof(Allocated);
    ok_long(DnsQueryConfig(Type, DNS_CONFIG_FLAG_ALLOC, NULL, NULL, &Allocated, &Length), Expected);
    ok_ptr(Allocated, UNTOUCHED);
    if (Expected == DNS_ERROR_NO_DNS_SERVERS)
        ok_long(Length, ExpectedLength);
}

static void TestType(DNS_CONFIG_TYPE Type)
{
    static const DWORD Extra[] = { 0, 1, 4096 };
    DWORD Needed = 0, Length, i;
    PVOID Allocated;
    DNS_STATUS Status;
    PBYTE Buffer;

    Status = DnsQueryConfig(Type, 0, NULL, NULL, NULL, &Needed);
    trace("status %ld, %lu bytes\n", Status, Needed);
    if (Status != ERROR_SUCCESS)
    {
        TestNoData(Type, Status, 0);
        return;
    }

    Buffer = HeapAlloc(GetProcessHeap(), 0, Needed);
    ok(Buffer != NULL, "No memory\n");
    if (!Buffer)
        return;

    memset(Buffer, 0x5a, Needed);
    Length = Needed - 1;
    ok_long(DnsQueryConfig(Type, 0, NULL, NULL, Buffer, &Length), ERROR_MORE_DATA);
    ok_long(Length, Needed);
    ok(IsFilled(Buffer, Needed), "The short buffer was changed\n");
    ok_long(DnsQueryConfig(Type, 0, NULL, NULL, Buffer, &Length), ERROR_SUCCESS);
    ok_long(Length, Needed);

    for (i = 0; i < sizeof(PVOID); i++)
    {
        Allocated = UNTOUCHED;
        Length = i;
        ok_long(DnsQueryConfig(Type, DNS_CONFIG_FLAG_ALLOC, NULL, NULL, &Allocated, &Length), ERROR_MORE_DATA);
        ok_long(Length, sizeof(PVOID));
        ok_ptr(Allocated, UNTOUCHED);
    }

    for (i = 0; i < ARRAYSIZE(Extra); i++)
    {
        struct
        {
            PVOID Pointer;
            BYTE Guard[4096];
        } Output;

        Output.Pointer = UNTOUCHED;
        memset(Output.Guard, 0x5a, sizeof(Output.Guard));
        Length = sizeof(PVOID) + Extra[i];
        Status = DnsQueryConfig(Type, DNS_CONFIG_FLAG_ALLOC, NULL, NULL, &Output.Pointer, &Length);
        ok_long(Status, ERROR_SUCCESS);
        ok_long(Length, Needed);
        ok(IsFilled(Output.Guard, sizeof(Output.Guard)), "Data was written behind the pointer\n");
        ok(Output.Pointer != UNTOUCHED && Output.Pointer != NULL, "Got %p\n", Output.Pointer);
        if (Status != ERROR_SUCCESS || !IsFilled(Output.Guard, sizeof(Output.Guard)) || Output.Pointer == UNTOUCHED)
            continue;
        ok(LocalSize(Output.Pointer) == Needed, "Got %lu bytes\n", (ULONG)LocalSize(Output.Pointer));
        ok(!memcmp(Output.Pointer, Buffer, Needed), "The data differs\n");
        ok(LocalFree(Output.Pointer) == NULL, "LocalFree failed\n");
    }

    Length = sizeof(PVOID);
    ok_long(DnsQueryConfig(Type, DNS_CONFIG_FLAG_ALLOC, NULL, NULL, NULL, &Length), ERROR_SUCCESS);
    ok_long(Length, Needed);

    HeapFree(GetProcessHeap(), 0, Buffer);
}

START_TEST(QueryConfig)
{
    static const DNS_CONFIG_TYPE Types[] =
    {
        DnsConfigDnsServerList,
        DnsConfigSearchList,
        DnsConfigDnsServersUnspec,
        DnsConfigDnsServersIpv4,
        DnsConfigDnsServersIpv6
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        winetest_push_context("Type %d", Types[i]);
        TestType(Types[i]);
        winetest_pop_context();
    }
}
