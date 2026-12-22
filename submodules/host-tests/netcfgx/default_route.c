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
typedef struct
{
    DWORD dwForwardDest, dwForwardNextHop, dwForwardIfIndex, dwForwardMetric1;
    struct { DWORD dwForwardType; } u1;
} MIB_IPFORWARDROW;
typedef struct { DWORD dwNumEntries; MIB_IPFORWARDROW table[4]; } MIB_IPFORWARDTABLE;
typedef struct { DWORD Family, InterfaceIndex, Metric; } MIB_IPINTERFACE_ROW;
typedef struct { DWORD IpAddress; } IP_ADDR;
typedef struct { DWORD Index; IP_ADDR *NewGw; } AdapterSettings;
enum { NO_ERROR, ERROR_ACCESS_DENIED = 5, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_INSUFFICIENT_BUFFER = 122 };
enum { ERROR_NO_DATA = 232, ERROR_NOT_FOUND = 1168, ERROR_OBJECT_ALREADY_EXISTS = 5010 };
enum { FALSE, ADAPTER = 7, OTHER_ADAPTER = 8, INTERFACE_METRIC = 25, OWN_ADDRESS = 99 };
enum { MIB_IPROUTE_TYPE_DIRECT = 3 };
#define CoTaskMemAlloc malloc
#define CoTaskMemFree free

static MIB_IPFORWARDTABLE Routes;
static DWORD InterfaceError, SizeError, TableError, DeleteError, CreateError, FailedGateway;

static DWORD GetIpForwardTable(MIB_IPFORWARDTABLE *Table, DWORD *Size, int Order)
{
    (void)Order;
    if ((Table ? TableError : SizeError) != NO_ERROR)
        return Table ? TableError : SizeError;
    if (*Size < sizeof(Routes))
    {
        *Size = sizeof(Routes);
        return ERROR_INSUFFICIENT_BUFFER;
    }
    *Table = Routes;
    for (DWORD Index = 0; Index < Table->dwNumEntries; Index++)
    {
        if (Table->table[Index].u1.dwForwardType == MIB_IPROUTE_TYPE_DIRECT)
            Table->table[Index].dwForwardNextHop = OWN_ADDRESS;
    }
    return NO_ERROR;
}

static DWORD DeleteIpForwardEntry(const MIB_IPFORWARDROW *Entry)
{
    MIB_IPFORWARDROW Copy = *Entry, *Row = &Copy;

    if (Row->u1.dwForwardType == MIB_IPROUTE_TYPE_DIRECT)
        Row->dwForwardNextHop = 0;
    for (DWORD Index = 0; Index < Routes.dwNumEntries; Index++)
    {
        if (!memcmp(&Routes.table[Index], Row, sizeof(*Row)))
        {
            if (DeleteError != NO_ERROR && Row->dwForwardNextHop == FailedGateway)
                return DeleteError;
            Routes.table[Index] = Routes.table[--Routes.dwNumEntries];
            return NO_ERROR;
        }
    }
    return ERROR_NOT_FOUND;
}

static DWORD CreateIpForwardEntry(const MIB_IPFORWARDROW *Row)
{
    if (CreateError != NO_ERROR && Row->dwForwardNextHop == FailedGateway)
        return CreateError;
    for (DWORD Index = 0; Index < Routes.dwNumEntries; Index++)
    {
        if (!memcmp(&Routes.table[Index], Row, sizeof(*Row)))
            return ERROR_OBJECT_ALREADY_EXISTS;
    }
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

static int HasRoutes(const MIB_IPFORWARDTABLE *Expected)
{
    DWORD Index, Other;

    for (Index = 0; Index < Expected->dwNumEntries; Index++)
    {
        for (Other = 0; Other < Routes.dwNumEntries; Other++)
        {
            if (!memcmp(&Routes.table[Other], &Expected->table[Index], sizeof(Routes.table[Other])))
                break;
        }
        if (Other == Routes.dwNumEntries)
            return 0;
    }
    return Routes.dwNumEntries == Expected->dwNumEntries;
}

static void TestFailures(const AdapterSettings *Adapter)
{
    const MIB_IPFORWARDTABLE Two = { 3, { { 0, 1, ADAPTER, 26 }, { 0, 2, OTHER_ADAPTER, 26 }, { 0, 3, ADAPTER, 30 } } };
    const MIB_IPFORWARDTABLE Direct = { 1, { { 0, 0, ADAPTER, 25, { MIB_IPROUTE_TYPE_DIRECT } } } };

    Routes = Two;
    SizeError = ERROR_ACCESS_DENIED;
    assert(ReplaceDefaultRoute(Adapter) == ERROR_ACCESS_DENIED);
    assert(HasRoutes(&Two));
    SizeError = NO_ERROR;

    TableError = ERROR_ACCESS_DENIED;
    assert(ReplaceDefaultRoute(Adapter) == ERROR_ACCESS_DENIED);
    assert(HasRoutes(&Two));
    TableError = NO_ERROR;

    CreateError = ERROR_ACCESS_DENIED;
    FailedGateway = htonl(Adapter->NewGw->IpAddress);
    assert(ReplaceDefaultRoute(Adapter) == ERROR_ACCESS_DENIED);
    assert(HasRoutes(&Two));
    Routes = Direct;
    assert(ReplaceDefaultRoute(Adapter) == ERROR_ACCESS_DENIED);
    assert(HasRoutes(&Direct));
    Routes = Two;
    CreateError = NO_ERROR;

    DeleteError = ERROR_ACCESS_DENIED;
    FailedGateway = 3;
    assert(ReplaceDefaultRoute(Adapter) == ERROR_ACCESS_DENIED);
    assert(HasRoutes(&Two));
    DeleteError = NO_ERROR;

    Routes.dwNumEntries = 0;
    SizeError = ERROR_NO_DATA;
    assert(ReplaceDefaultRoute(Adapter) == NO_ERROR);
    assert(Routes.dwNumEntries == 1 && FindDefault(ADAPTER));
    SizeError = NO_ERROR;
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

    TestFailures(&Adapter);

    Routes = Before;
    Adapter.NewGw = NULL;
    InterfaceError = ERROR_NOT_FOUND;
    assert(ReplaceDefaultRoute(&Adapter) == NO_ERROR);
    assert(Routes.dwNumEntries == 2 && !FindDefault(ADAPTER) && FindDefault(OTHER_ADAPTER));
    return 0;
}
