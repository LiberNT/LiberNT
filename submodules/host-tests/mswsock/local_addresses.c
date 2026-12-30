/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the local host address list of the name service provider
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/mswsock/nsplookup.c"
#include <netioapi.h>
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

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

static ADDRESS_FAMILY QueriedFamily;
static int Outstanding;
static unsigned AdapterEnumerations, MetricQueries;
void *WINAPI HeapAlloc(void *heap, DWORD flags, SIZE_T size)
{
    (void)heap;
    Outstanding++;
    return (flags & HEAP_ZERO_MEMORY) ? calloc(1, size) : malloc(size);
}

BOOL HeapFree(void *heap, DWORD flags, void *p)
{
    (void)heap; (void)flags;
    if (p)
        Outstanding--;
    free(p);
    return TRUE;
}

WCHAR *StrCpyHeapAllocW(HANDLE heap, WCHAR *text)
{
    WCHAR *copy = HeapAlloc(heap, 0, (wcslen(text) + 1) * sizeof(WCHAR));

    wcscpy(copy, text);
    return copy;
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
        if (family == AF_UNSPEC || Addresses.Table[i].Address.si_family == family)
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
    if (metric4)
    {
        Metrics4.Table[Metrics4.NumEntries].InterfaceLuid.Value = luid;
        Metrics4.Table[Metrics4.NumEntries++].Metric = metric4;
    }
    if (metric6)
    {
        Metrics6.Table[Metrics6.NumEntries].InterfaceLuid.Value = luid;
        Metrics6.Table[Metrics6.NumEntries++].Metric = metric6;
    }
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

static WSHOSTINFOINTERN Lookup(DWORD families)
{
    WCHAR name[] = L"pi";
    WSHANDLEINTERN data = { .hostnameW = name, .families = families };
    WSHOSTINFOINTERN info;

    memset(&info, 0, sizeof(info));
    HOST_CHECK(NSP_GetLocalHostAddresses(&data, &info) == ERROR_SUCCESS);
    HOST_CHECK(info.hostnameW && !wcscmp(info.hostnameW, L"pi"));
    return info;
}

static void Release(WSHOSTINFOINTERN *info)
{
    HeapFree(NULL, 0, info->addresses);
    HeapFree(NULL, 0, info->hostnameW);
    HOST_CHECK(Outstanding == 0);
}

static ULONG Ipv4At(const WSHOSTINFOINTERN *info, DWORD index)
{
    const SOCKADDR_IN *address;

    HOST_CHECK(info->addresses && index < info->addressCount);
    if (!info->addresses || index >= info->addressCount)
        return 0;
    address = (const SOCKADDR_IN *)&info->addresses[index];
    HOST_CHECK(address->sin_family == AF_INET);
    return address->sin_addr.s_addr;
}

static UCHAR Ipv6At(const WSHOSTINFOINTERN *info, DWORD index)
{
    const SOCKADDR_IN6 *address;

    HOST_CHECK(info->addresses && index < info->addressCount);
    if (!info->addresses || index >= info->addressCount)
        return 0;
    address = (const SOCKADDR_IN6 *)&info->addresses[index];
    HOST_CHECK(address->sin6_family == AF_INET6);
    return address->sin6_addr.s6_addr[15];
}

int main(void)
{
    WSHOSTINFOINTERN info;

    AddInterface(1, IF_TYPE_SOFTWARE_LOOPBACK, IfOperStatusUp, 75, 75);
    AddInterface(2, 6, IfOperStatusUp, 25, 25);
    AddInterface(3, 71, IfOperStatusUp, 20, 35);
    AddInterface(4, 6, IfOperStatusDown, 5, 5);
    AddIpv4(1, 0x0100007f, IpDadStatePreferred);
    AddIpv4(2, 0x0200000a, IpDadStatePreferred);
    AddIpv6(2, 0xfe, 2, IpDadStatePreferred);
    AddIpv4(3, 0x0300000a, IpDadStatePreferred);
    AddIpv6(3, 0x20, 3, IpDadStateTentative);
    AddIpv6(3, 0x20, 4, IpDadStateDeprecated);
    AddIpv4(4, 0x0900000a, IpDadStatePreferred);

    info = Lookup(NSP_FAMILY_INET | NSP_FAMILY_INET6);
    HOST_CHECK(QueriedFamily == AF_UNSPEC);
    HOST_CHECK(MetricQueries == 2);
    HOST_CHECK(info.addressCount == 4);
    HOST_CHECK(Ipv6At(&info, 0) == 4 && Ipv4At(&info, 1) == 0x0300000a);
    HOST_CHECK(Ipv6At(&info, 2) == 2 && Ipv4At(&info, 3) == 0x0200000a);
    HOST_CHECK(info.addr4 == 0x0300000a);
    Release(&info);

    info = Lookup(NSP_FAMILY_INET);
    HOST_CHECK(QueriedFamily == AF_INET);
    HOST_CHECK(info.addressCount == 2);
    HOST_CHECK(Ipv4At(&info, 0) == 0x0300000a && Ipv4At(&info, 1) == 0x0200000a);
    Release(&info);

    Metrics6.Table[1].Metric = 25;
    Metrics4.Table[2].Metric = 25;
    info = Lookup(NSP_FAMILY_INET);
    HOST_CHECK(info.addressCount == 2);
    HOST_CHECK(Ipv4At(&info, 0) == 0x0200000a && Ipv4At(&info, 1) == 0x0300000a);
    Release(&info);

    Metrics6.NumEntries = 0;
    Metrics4.Table[1].Metric = 30;
    info = Lookup(NSP_FAMILY_INET);
    HOST_CHECK(Ipv4At(&info, 0) == 0x0200000a && Ipv4At(&info, 1) == 0x0300000a);
    Release(&info);

    Addresses.NumEntries = 1;
    info = Lookup(NSP_FAMILY_INET | NSP_FAMILY_INET6);
    HOST_CHECK(info.addressCount == 2);
    HOST_CHECK(Ipv6At(&info, 0) == 1 && Ipv4At(&info, 1) == 0x0100007f);
    Release(&info);

    AddIpv4(2, 0x0200000a, IpDadStatePreferred);
    AddIpv6(3, 0x20, 4, IpDadStatePreferred);
    MetricQueries = 0;
    info = Lookup(NSP_FAMILY_INET);
    HOST_CHECK(info.addressCount == 1 && Ipv4At(&info, 0) == 0x0200000a);
    HOST_CHECK(MetricQueries == 0);
    Release(&info);

    info = Lookup(NSP_FAMILY_INET | NSP_FAMILY_INET6);
    HOST_CHECK(info.addressCount == 2 && MetricQueries == 2);
    Release(&info);

    Addresses.NumEntries = 1;
    MetricQueries = 0;
    info = Lookup(NSP_FAMILY_INET | NSP_FAMILY_INET6);
    HOST_CHECK(MetricQueries == 0);
    Release(&info);

    HOST_CHECK(AdapterEnumerations == 0);
    return HOST_CHECK_DONE();
}
