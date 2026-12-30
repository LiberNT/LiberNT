/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the global IPv6 check that decides AAAA queries in the name service provider
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/mswsock/nsplookup.c"
#include <netioapi.h>
#include <hostcheck.h>
#include <string.h>

static struct { ULONG NumEntries; MIB_UNICASTIPADDRESS_ROW Table[8]; } Rows;
static IF_OPER_STATUS Oper[4];
static unsigned AdapterEnumerations, TableQueries, TableFrees, InterfaceQueries;

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

void *WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    return flags & HEAP_ZERO_MEMORY ? calloc(1, size) : malloc(size);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, void *p)
{
    free(p);
    return TRUE;
}

DWORD GetAdaptersAddresses(ULONG family, ULONG flags, void *reserved, PIP_ADAPTER_ADDRESSES list, ULONG *size)
{
    (void)family; (void)flags; (void)reserved; (void)list; (void)size;
    AdapterEnumerations++;
    return ERROR_NOT_SUPPORTED;
}

DWORD GetUnicastIpAddressTable(unsigned short family, PMIB_UNICASTIPADDRESS_TABLE *table)
{
    SIZE_T size = FIELD_OFFSET(MIB_UNICASTIPADDRESS_TABLE, Table) + Rows.NumEntries * sizeof(Rows.Table[0]);

    HOST_CHECK(family == AF_INET6);
    TableQueries++;
    *table = malloc(size);
    if (!*table)
        return ERROR_NOT_ENOUGH_MEMORY;
    memcpy(*table, &Rows, size);
    return NO_ERROR;
}

void FreeMibTable(void *table)
{
    TableFrees++;
    free(table);
}

DWORD GetIfEntry2(MIB_IF_ROW2 *row)
{
    InterfaceQueries++;
    HOST_CHECK(row->InterfaceLuid.Value < 4);
    if (row->InterfaceLuid.Value >= 4)
        return ERROR_FILE_NOT_FOUND;
    row->OperStatus = Oper[row->InterfaceLuid.Value];
    return NO_ERROR;
}

static void AddRow(UCHAR first, UCHAR second, UCHAR last, ULONG64 luid, NL_DAD_STATE state)
{
    MIB_UNICASTIPADDRESS_ROW *row = &Rows.Table[Rows.NumEntries++];

    memset(row, 0, sizeof(*row));
    row->Address.Ipv6.sin6_family = AF_INET6;
    row->Address.Ipv6.sin6_addr.s6_addr[0] = first;
    row->Address.Ipv6.sin6_addr.s6_addr[1] = second;
    row->Address.Ipv6.sin6_addr.s6_addr[15] = last;
    row->InterfaceLuid.Value = luid;
    row->DadState = state;
}

static BOOL Check(void)
{
    BOOL found;

    TableQueries = TableFrees = InterfaceQueries = 0;
    found = NSP_HasGlobalIpv6();
    HOST_CHECK(TableQueries == 1 && TableFrees == 1);
    return found;
}

int main(void)
{
    Oper[1] = IfOperStatusUp;
    Oper[2] = IfOperStatusUp;
    Oper[3] = IfOperStatusDown;

    Rows.NumEntries = 0;
    AddRow(0, 0, 1, 0, IpDadStatePreferred);
    AddRow(0xfe, 0x80, 2, 1, IpDadStatePreferred);
    AddRow(0x20, 0x01, 3, 2, IpDadStateTentative);
    AddRow(0x20, 0x01, 4, 2, IpDadStateDuplicate);
    AddRow(0x20, 0x01, 5, 3, IpDadStatePreferred);
    HOST_CHECK(!Check());
    HOST_CHECK(InterfaceQueries == 1);

    AddRow(0x20, 0x01, 6, 2, IpDadStateDeprecated);
    HOST_CHECK(Check());
    HOST_CHECK(InterfaceQueries == 2);

    Rows.NumEntries = 0;
    AddRow(0x20, 0x01, 7, 1, IpDadStatePreferred);
    AddRow(0x20, 0x01, 8, 2, IpDadStatePreferred);
    HOST_CHECK(Check());
    HOST_CHECK(InterfaceQueries == 1);

    Rows.NumEntries = 0;
    HOST_CHECK(!Check());
    HOST_CHECK(InterfaceQueries == 0);

    HOST_CHECK(AdapterEnumerations == 0);
    return HOST_CHECK_DONE();
}
