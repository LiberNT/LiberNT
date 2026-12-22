/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the TCP/IP settings replace the default route
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <arpa/inet.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t DWORD;
typedef struct { DWORD dwForwardDest, dwForwardNextHop, dwForwardIfIndex, dwForwardMetric1; } MIB_IPFORWARDROW;
typedef struct { DWORD dwNumEntries; MIB_IPFORWARDROW table[4]; } MIB_IPFORWARDTABLE;
typedef struct { DWORD Family, InterfaceIndex, Metric; } MIB_IPINTERFACE_ROW;
typedef struct { DWORD IpAddress; } IP_ADDR;
typedef struct { DWORD Index; IP_ADDR *NewGw; } AdapterSettings;
enum { NO_ERROR, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INSUFFICIENT_BUFFER = 122, ERROR_NOT_FOUND = 1168 };
enum { FALSE, ADAPTER = 7, OTHER_ADAPTER = 8, INTERFACE_METRIC = 25 };
#define CoTaskMemAlloc malloc
#define CoTaskMemFree free

static MIB_IPFORWARDTABLE Routes;
static DWORD InterfaceError;

static DWORD GetIpForwardTable(MIB_IPFORWARDTABLE *Table, DWORD *Size, int Order)
{
    (void)Order;
    if (*Size < sizeof(Routes))
    {
        *Size = sizeof(Routes);
        return ERROR_INSUFFICIENT_BUFFER;
    }
    *Table = Routes;
    return NO_ERROR;
}

static DWORD DeleteIpForwardEntry(const MIB_IPFORWARDROW *Row)
{
    for (DWORD Index = 0; Index < Routes.dwNumEntries; Index++)
    {
        if (!memcmp(&Routes.table[Index], Row, sizeof(*Row)))
        {
            Routes.table[Index] = Routes.table[--Routes.dwNumEntries];
            return NO_ERROR;
        }
    }
    return ERROR_NOT_FOUND;
}

static DWORD CreateIpForwardEntry(const MIB_IPFORWARDROW *Row)
{
    assert(Routes.dwNumEntries < 4);
    Routes.table[Routes.dwNumEntries++] = *Row;
    return NO_ERROR;
}

static void InitializeIpInterfaceEntry(MIB_IPINTERFACE_ROW *Row)
{
    memset(Row, 0, sizeof(*Row));
}

static DWORD GetIpInterfaceEntry(MIB_IPINTERFACE_ROW *Row)
{
    assert(Row->Family == AF_INET && Row->InterfaceIndex == ADAPTER);
    if (InterfaceError == NO_ERROR)
        Row->Metric = INTERFACE_METRIC;
    return InterfaceError;
}

#include "replace-default-route.h"

static const MIB_IPFORWARDROW *FindDefault(DWORD Adapter)
{
    for (DWORD Index = 0; Index < Routes.dwNumEntries; Index++)
    {
        if (Routes.table[Index].dwForwardIfIndex == Adapter && !Routes.table[Index].dwForwardDest)
            return &Routes.table[Index];
    }
    return NULL;
}

int main(void)
{
    const MIB_IPFORWARDTABLE Before = { 3, { { 0, 1, ADAPTER, 26 }, { 0, 2, OTHER_ADAPTER, 26 }, { 9, 0, ADAPTER, 25 } } };
    IP_ADDR Gateway = { 0xC0000201 };
    AdapterSettings Adapter = { ADAPTER, &Gateway };

    Routes = Before;
    InterfaceError = ERROR_NOT_FOUND;
    assert(ReplaceDefaultRoute(&Adapter) == ERROR_NOT_FOUND);
    assert(!memcmp(&Routes, &Before, sizeof(Routes)));

    InterfaceError = NO_ERROR;
    assert(ReplaceDefaultRoute(&Adapter) == NO_ERROR);
    assert(Routes.dwNumEntries == 3 && FindDefault(OTHER_ADAPTER));
    assert(FindDefault(ADAPTER)->dwForwardNextHop == htonl(Gateway.IpAddress));
    assert(FindDefault(ADAPTER)->dwForwardMetric1 == INTERFACE_METRIC + 1);

    Adapter.NewGw = NULL;
    InterfaceError = ERROR_NOT_FOUND;
    assert(ReplaceDefaultRoute(&Adapter) == NO_ERROR);
    assert(Routes.dwNumEntries == 2 && !FindDefault(ADAPTER) && FindDefault(OTHER_ADAPTER));
    return 0;
}
