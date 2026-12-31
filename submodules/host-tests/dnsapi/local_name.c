/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the local host name answer of the DNS API
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/dnsapi/precomp.h"
#undef RtlGetProcessHeap
#define RtlGetProcessHeap() NULL
#include "dll/win32/dnsapi/query.c"
#include <hostcheck.h>
#include <string.h>

typedef struct { ULONG NumEntries; MIB_UNICASTIPADDRESS_ROW Table[16]; } ADDRESS_ROWS;
static struct { ULONG NumEntries; MIB_IF_ROW2 Table[8]; } Interfaces;
static ADDRESS_ROWS Addresses;
static struct { ULONG NumEntries; MIB_IPINTERFACE_ROW Table[8]; } Metrics4, Metrics6;

ULONG WINAPI htonl(ULONG value)
{
    return __builtin_bswap32(value);
}

static ADDRESS_FAMILY QueriedFamily;
static int Outstanding;
static unsigned AdapterEnumerations, TableQueries, MetricQueries;
void *NTAPI RtlAllocateHeap(void *heap, DWORD flags, SIZE_T size)
{
    (void)heap;
    Outstanding++;
    return (flags & HEAP_ZERO_MEMORY) ? calloc(1, size) : malloc(size);
}

LOGICAL NTAPI RtlFreeHeap(void *heap, DWORD flags, void *p)
{
    (void)heap; (void)flags;
    if (p)
        Outstanding--;
    free(p);
    return TRUE;
}

BOOL WINAPI GetComputerNameExW(COMPUTER_NAME_FORMAT format, WCHAR *name, DWORD *length)
{
    (void)format;
    wcscpy(name, L"pi");
    *length = 2;
    return TRUE;
}

DWORD GetAdaptersAddresses(ULONG family, ULONG flags, void *reserved, PIP_ADAPTER_ADDRESSES list, ULONG *size)
{
    (void)family; (void)flags; (void)reserved; (void)list; (void)size;
    AdapterEnumerations++;
    return ERROR_NOT_SUPPORTED;
}

static void *Copy(const void *table, size_t size)
{
    void *copy = malloc(size);

    Outstanding++;
    TableQueries++;
    memcpy(copy, table, size);
    return copy;
}

DWORD GetIfTable2(PMIB_IF_TABLE2 *table)
{
    *table = Copy(&Interfaces, sizeof(Interfaces));
    return NO_ERROR;
}

DWORD GetUnicastIpAddressTable(ADDRESS_FAMILY family, PMIB_UNICASTIPADDRESS_TABLE *table)
{
    ADDRESS_ROWS filtered = {0};
    ULONG i;

    QueriedFamily = family;
    for (i = 0; i < Addresses.NumEntries; i++)
    {
        if (Addresses.Table[i].Address.si_family == family)
            filtered.Table[filtered.NumEntries++] = Addresses.Table[i];
    }
    *table = Copy(&filtered, sizeof(filtered));
    return NO_ERROR;
}

DWORD GetIpInterfaceTable(ADDRESS_FAMILY family, PMIB_IPINTERFACE_TABLE *table)
{
    MetricQueries++;
    *table = Copy(family == AF_INET ? &Metrics4 : &Metrics6, sizeof(Metrics4));
    return NO_ERROR;
}

void FreeMibTable(void *table)
{
    Outstanding--;
    free(table);
}

static void AddInterface(ULONG64 luid, ULONG type, IF_OPER_STATUS status, ULONG metric4, ULONG metric6)
{
    MIB_IF_ROW2 *row = &Interfaces.Table[Interfaces.NumEntries++];

    row->InterfaceLuid.Value = luid;
    row->Type = type;
    row->OperStatus = status;
    Metrics4.Table[Metrics4.NumEntries].InterfaceLuid.Value = luid;
    Metrics4.Table[Metrics4.NumEntries++].Metric = metric4;
    Metrics6.Table[Metrics6.NumEntries].InterfaceLuid.Value = luid;
    Metrics6.Table[Metrics6.NumEntries++].Metric = metric6;
}

static void AddIpv4(ULONG64 luid, ULONG address, NL_DAD_STATE state)
{
    MIB_UNICASTIPADDRESS_ROW *row = &Addresses.Table[Addresses.NumEntries++];

    memset(row, 0, sizeof(*row));
    row->Address.Ipv4.sin_family = AF_INET;
    row->Address.Ipv4.sin_addr.s_addr = address;
    row->InterfaceLuid.Value = luid;
    row->DadState = state;
}

static void AddIpv6(ULONG64 luid, UCHAR first, UCHAR last, NL_DAD_STATE state)
{
    MIB_UNICASTIPADDRESS_ROW *row = &Addresses.Table[Addresses.NumEntries++];

    memset(row, 0, sizeof(*row));
    row->Address.Ipv6.sin6_family = AF_INET6;
    row->Address.Ipv6.sin6_addr.s6_addr[0] = first;
    row->Address.Ipv6.sin6_addr.s6_addr[15] = last;
    row->InterfaceLuid.Value = luid;
    row->DadState = state;
}

static PDNS_RECORD Query(WORD type, ULONG count)
{
    PDNS_RECORD records = NULL, record;
    ULONG found = 0;

    HOST_CHECK(QueryLocalName(L"pi", type, &records) == ERROR_SUCCESS);
    HOST_CHECK(QueriedFamily == (type == DNS_TYPE_A ? AF_INET : AF_INET6));
    for (record = records; record; record = record->pNext)
    {
        HOST_CHECK(record->wType == type && record->dwTtl == 0 && record->Flags.S.Section == DnsSectionAnswer);
        HOST_CHECK(record->pName && !wcscmp((const WCHAR *)record->pName, L"pi"));
        found++;
    }
    HOST_CHECK(found == count);
    if (found != count)
        exit(HOST_CHECK_DONE());
    return records;
}

static void Release(PDNS_RECORD records)
{
    while (records)
    {
        PDNS_RECORD next = records->pNext;

        RtlFreeHeap(NULL, 0, records->pName);
        RtlFreeHeap(NULL, 0, records);
        records = next;
    }
    HOST_CHECK(Outstanding == 0);
}

int main(void)
{
    PDNS_RECORD records = NULL;

    AddInterface(1, IF_TYPE_SOFTWARE_LOOPBACK, IfOperStatusUp, 75, 75);
    AddInterface(2, 6, IfOperStatusUp, 25, 25);
    AddInterface(3, 71, IfOperStatusUp, 20, 35);
    AddInterface(4, 6, IfOperStatusDown, 5, 5);
    AddIpv4(1, 0x0100007f, IpDadStatePreferred);
    AddIpv4(2, 0x0200000a, IpDadStatePreferred);
    AddIpv6(2, 0xfe, 2, IpDadStatePreferred);
    AddIpv4(3, 0x0300000a, IpDadStateDeprecated);
    AddIpv4(3, 0x0400000a, IpDadStateTentative);
    AddIpv6(3, 0x20, 3, IpDadStateDuplicate);
    AddIpv6(3, 0x20, 4, IpDadStatePreferred);
    AddIpv4(4, 0x0900000a, IpDadStatePreferred);

    records = Query(DNS_TYPE_A, 2);
    HOST_CHECK(MetricQueries == 2);
    HOST_CHECK(records->Data.A.IpAddress == 0x0300000a && records->pNext->Data.A.IpAddress == 0x0200000a);
    Release(records);

    records = Query(DNS_TYPE_AAAA, 2);
    HOST_CHECK(((const BYTE *)&records->Data.AAAA.Ip6Address)[15] == 4 && ((const BYTE *)&records->pNext->Data.AAAA.Ip6Address)[15] == 2);
    Release(records);

    Metrics4.Table[2].Metric = 25;
    records = Query(DNS_TYPE_A, 2);
    HOST_CHECK(records->Data.A.IpAddress == 0x0200000a && records->pNext->Data.A.IpAddress == 0x0300000a);
    Release(records);

    Metrics6.NumEntries = 0;
    Metrics4.Table[1].Metric = 30;
    records = Query(DNS_TYPE_A, 2);
    HOST_CHECK(records->Data.A.IpAddress == 0x0200000a && records->pNext->Data.A.IpAddress == 0x0300000a);
    Release(records);

    Addresses.NumEntries = 1;
    records = Query(DNS_TYPE_A, 1);
    HOST_CHECK(records->Data.A.IpAddress == 0x0100007f);
    Release(records);
    records = Query(DNS_TYPE_AAAA, 1);
    HOST_CHECK(((const BYTE *)&records->Data.AAAA.Ip6Address)[15] == 1 && records->Data.AAAA.Ip6Address.IP6Dword[0] == 0);
    Release(records);

    AddIpv4(2, 0x0200000a, IpDadStatePreferred);
    AddIpv6(3, 0x20, 4, IpDadStatePreferred);
    MetricQueries = 0;
    records = Query(DNS_TYPE_A, 1);
    HOST_CHECK(records->Data.A.IpAddress == 0x0200000a && MetricQueries == 0);
    Release(records);
    records = Query(DNS_TYPE_AAAA, 1);
    HOST_CHECK(((const BYTE *)&records->Data.AAAA.Ip6Address)[15] == 4 && MetricQueries == 0);
    Release(records);

    Addresses.NumEntries = 1;
    records = Query(DNS_TYPE_A, 1);
    HOST_CHECK(MetricQueries == 0);
    Release(records);

    TableQueries = 0;
    records = NULL;
    HOST_CHECK(QueryLocalName(L"other", DNS_TYPE_A, &records) == ERROR_FILE_NOT_FOUND);
    HOST_CHECK(!records && TableQueries == 0);

    HOST_CHECK(AdapterEnumerations == 0);
    return HOST_CHECK_DONE();
}
